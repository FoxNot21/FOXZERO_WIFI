/*
 * foxzero_wifi v3
 * ESP32 WROOM 30 pin
 * OLED SSD1306 128x64: SCL=22 SDA=21
 * UP=27 DOWN=26 OK=33 BACK=32
 * SD: CS=15 MOSI=13 CLK=14 MISO=17
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <SD.h>
#include "esp_wifi.h"

// ===== пины =====
#define OLED_SDA 21
#define OLED_SCL 22
#define BTN_UP   27
#define BTN_DOWN 26
#define BTN_OK   33
#define BTN_BACK 32
#define SD_CS    15
#define SD_MOSI  13
#define SD_CLK   14
#define SD_MISO  17

Adafruit_SSD1306 display(128, 64, &Wire, -1);

// ===== AP =====
const char* AP_SSID = "foxzero_wifi";
const char* AP_PASS = "foxzero123";
WebServer server(80);
bool portalOn = false;

// ===== сетка экрана =====
#define HDR_H 11         // шапка 0..10
#define HDR_LINE 11      // линия
#define BODY_Y 13        // начало контента
#define BODY_H 40        // контент 13..52
#define FTR_Y 54         // подвал
#define CHARS_PER_LINE 21

// ===== кнопки =====
struct Btn { uint8_t pin; bool last; uint32_t t; };
Btn bUp{BTN_UP,HIGH,0}, bDn{BTN_DOWN,HIGH,0}, bOk{BTN_OK,HIGH,0}, bBk{BTN_BACK,HIGH,0};
bool pressed(Btn &b){
  bool c = digitalRead(b.pin);
  if (c != b.last && millis()-b.t > 35){
    b.t = millis(); b.last = c;
    return c == LOW;
  }
  return false;
}

// ===== утилиты текста =====
String fit(const String& s, uint8_t w = CHARS_PER_LINE) {
  if (s.length() <= w) return s;
  return s.substring(0, w-1) + "\x7F";  // '…' символ не в шрифте — используем как маркер
}
void printFit(int x, int y, const String& s, uint8_t w = CHARS_PER_LINE) {
  display.setCursor(x, y);
  display.print(fit(s, w));
}

// ===== меню =====
enum Page { PG_SCAN, PG_PORTAL, PG_PKT, PG_BEACON, PG_RANGE, PG_N };
const char* pgName[PG_N] = {"SCANNER","PORTAL","PACKETS","BEACON","RANGE"};
const char* pgIcon[PG_N] = {"*","@","#","!","~"};
int cur = 0;
int sel = 0;
int anim = 0;          // 0..20 плавный сдвиг выбранной строки

// ===== сканер =====
struct Net { String ssid; int rssi; int ch; String enc; };
Net nets[40];
int netCount = 0;
int scanSel = 0, scanTop = 0;
bool scanned = false;

void doScan(){
  drawMsg("SCANNING", "wait...");
  int n = WiFi.scanNetworks(false, true);
  netCount = 0;
  for (int i=0; i<n && i<40; i++){
    nets[netCount].ssid = WiFi.SSID(i);
    if (nets[netCount].ssid.length()==0) nets[netCount].ssid = "?";
    nets[netCount].rssi = WiFi.RSSI(i);
    nets[netCount].ch   = WiFi.channel(i);
    switch(WiFi.encryptionType(i)){
      case WIFI_AUTH_OPEN: nets[netCount].enc="OPN"; break;
      case WIFI_AUTH_WEP:  nets[netCount].enc="WEP"; break;
      case WIFI_AUTH_WPA_PSK: nets[netCount].enc="WPA"; break;
      case WIFI_AUTH_WPA2_PSK: nets[netCount].enc="W2"; break;
      case WIFI_AUTH_WPA_WPA2_PSK: nets[netCount].enc="W2"; break;
      case WIFI_AUTH_WPA3_PSK: nets[netCount].enc="W3"; break;
      default: nets[netCount].enc="?";
    }
    netCount++;
  }
  WiFi.scanDelete();
  scanSel = 0; scanTop = 0; scanned = true;
}

// ===== пакеты =====
#define HIST 40
uint16_t hist[HIST];
int hi = 0;
volatile uint32_t pkNow = 0, pkTot = 0;
bool sniff = false;
uint8_t sniffCh = 1;

void IRAM_ATTR sniffCb(void* buf, wifi_promiscuous_pkt_type_t t){
  if (t==WIFI_PKT_MGMT || t==WIFI_PKT_DATA){ pkNow++; pkTot++; }
}
void sniffStart(int ch){
  if (sniff) esp_wifi_set_promiscuous(false);
  sniffCh = ch;
  WiFi.disconnect(); WiFi.mode(WIFI_STA);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_promiscuous_rx_cb(&sniffCb);
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  memset(hist,0,sizeof(hist)); hi=0; pkNow=0; pkTot=0;
  sniff = true;
}
void sniffStop(){ if(!sniff) return; esp_wifi_set_promiscuous(false); sniff=false; }

// ===== beacon =====
const char* fakes[] = {
  "PASSWORD-123123123","FREE_WIFI","VIRUS_EXE","FBI_SURVEILLANCE",
  "GET_FREE_IPHONE","TROJAN_HORSE","NOT_A_HONEYPOT","MOMMY_USE_THIS",
  "WPA2_IS_SAFE","CLICK_ME_FIRST","UPDATE_URGENT","HACK_ME_IF_U_CAN"
};
const int fakeN = 12;
bool beaconOn = false;
int beaconRate = 10;
uint32_t beaconSent = 0, beaconLast = 0;
int beaconIdx = 0;

void buildBeacon(uint8_t* b, const char* s){
  memset(b,0,128);
  b[0]=0x80; memset(b+4,0xFF,6);
  for(int i=0;i<6;i++) b[10+i]=b[16+i]=esp_random()&0xFF;
  b[10]&=0xFE;
  uint32_t t=millis(); memcpy(b+24,&t,4);
  b[32]=100; b[34]=0x01;
  int p=36; uint8_t l=strlen(s);
  b[p++]=0; b[p++]=l; memcpy(b+p,s,l); p+=l;
  uint8_t r[]={1,0x82,0x84,0x8b,0x96,0x0c,0x12,0x18};
  b[p++]=1; b[p++]=sizeof(r); memcpy(b+p,r,sizeof(r)); p+=sizeof(r);
  b[p++]=3; b[p++]=1; b[p++]=6;
}
void beaconTick(){
  if(!beaconOn) return;
  if(millis()-beaconLast < (uint32_t)(1000/beaconRate)) return;
  beaconLast = millis();
  uint8_t pkt[128];
  const char* s = fakes[beaconIdx % fakeN];
  buildBeacon(pkt, s);
  esp_wifi_80211_tx(WIFI_IF_STA, pkt, 60+strlen(s), false);
  beaconIdx++; beaconSent++;
}
void beaconStart(){
  WiFi.mode(WIFI_STA); WiFi.disconnect();
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
  beaconOn = true; beaconSent = 0;
}
void beaconStop(){ if(!beaconOn) return; beaconOn=false; esp_wifi_set_promiscuous(false); }

// ===== SD =====
bool sdOk = false;

// ===== портал (веб) =====
void portalStart(){
  if (portalOn) return;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  server.on("/", [](){
    String h = F("<!doctype html><meta charset=utf-8>"
      "<meta name=viewport content='width=device-width'>"
      "<style>body{font-family:sans-serif;background:#111;color:#eee;padding:12px}"
      "a{color:#4af;text-decoration:none}.r{display:flex;justify-content:space-between;"
      "padding:8px 0;border-bottom:1px solid #333}button{background:#e33;color:#fff;"
      "border:0;padding:4px 8px;border-radius:4px}</style>"
      "<h2>foxzero</h2>");
    h += sdOk ? "<a href='/list'>SD files</a>" : "no SD";
    h += "</body>";
    server.send(200,"text/html",h);
  });
  server.on("/list", [](){
    if(!sdOk){ server.send(200,"text/plain","no sd"); return; }
    String h = "<meta charset=utf-8><meta name=viewport content='width=device-width'>"
               "<style>body{background:#111;color:#eee;font-family:sans-serif;padding:10px}"
               ".r{display:flex;justify-content:space-between;padding:8px 0;"
               "border-bottom:1px solid #333}a{color:#4af}</style>";
    File d = SD.open("/");
    if(d){
      File f = d.openNextFile();
      while(f){
        String n = f.name(); if(n.startsWith("/")) n=n.substring(1);
        h += "<div class=r><a href='/dl?f=" + n + "'>" + n + "</a>"
             "<span>" + String(f.size()/1024) + "K</span></div>";
        f = d.openNextFile();
      }
      d.close();
    }
    server.send(200,"text/html",h);
  });
  server.on("/dl", [](){
    if(!sdOk || !server.hasArg("f")){ server.send(404,"text/plain","no"); return; }
    String n = server.arg("f");
    if(n.indexOf("..")>=0){ server.send(400,"text/plain","bad"); return; }
    File f = SD.open("/"+n);
    if(!f){ server.send(404,"text/plain","no file"); return; }
    server.sendHeader("Content-Disposition","attachment; filename=\""+n+"\"");
    server.streamFile(f,"application/octet-stream");
    f.close();
  });
  server.begin();
  portalOn = true;
}
void portalStop(){
  if(!portalOn) return;
  server.stop();
  WiFi.softAPdisconnect(true);
  portalOn = false;
}

// ===== отрисовка =====
void drawMsg(const char* a, const char* b){
  display.clearDisplay();
  display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,22); display.print(a);
  display.setCursor(0,36); display.print(b);
  display.display();
}

void drawHeader(){
  display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,0);
  display.print(pgName[cur]);
  // индикатор страниц справа
  for(int i=0;i<PG_N;i++){
    int x = 128 - PG_N*5 + i*5;
    if(i==cur) display.fillRect(x,3,3,3,SSD1306_WHITE);
    else       display.drawRect(x,3,3,3,SSD1306_WHITE);
  }
  display.drawFastHLine(0,HDR_LINE,128,SSD1306_WHITE);
}

void drawFooter(const char* hint){
  display.drawFastHLine(0,FTR_Y-2,128,SSD1306_WHITE);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,FTR_Y);
  printFit(0,FTR_Y,hint,21);
}

// === главное меню ===
void drawMainMenu(){
  display.clearDisplay();
  display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,0);
  display.print("foxzero_wifi");
  display.drawFastHLine(0,10,128,SSD1306_WHITE);

  // 5 пунктов, 10px на каждый = 50px -> 11..61, влезает
  for(int i=0;i<PG_N;i++){
    int y = 13 + i*10;
    bool s = (i==sel);
    if(s) display.fillRect(0,y-1,128,10,SSD1306_WHITE);
    display.setTextColor(s?SSD1306_BLACK:SSD1306_WHITE);
    display.setCursor(2,y);
    display.print(pgIcon[i]);
    display.setCursor(12,y);
    display.print(pgName[i]);
    display.setTextColor(SSD1306_WHITE);
  }
  display.display();
}

// === SCANNER ===
void drawScanner(){
  display.clearDisplay();
  drawHeader();
  // строки: 4 шт по 10px, 14..53
  if(!scanned){
    display.setCursor(6,BODY_Y+12);
    display.print("press OK to scan");
    drawFooter("OK=scan BACK=menu");
    display.display();
    return;
  }
  if(netCount==0){
    display.setCursor(6,BODY_Y+12);
    display.print("no networks");
    drawFooter("OK=rescan BACK=menu");
    display.display();
    return;
  }
  if(scanSel < scanTop) scanTop = scanSel;
  if(scanSel > scanTop+3) scanTop = scanSel-3;

  for(int i=0;i<4;i++){
    int idx = scanTop+i;
    if(idx>=netCount) break;
    int y = 14 + i*10;
    bool s = (idx==scanSel);
    if(s) display.fillRect(0,y-1,128,10,SSD1306_WHITE);
    display.setTextColor(s?SSD1306_BLACK:SSD1306_WHITE);
    // SSID 12 симв. + RSSI 4 + CH 2 + ENC 3 = 21 -> влезает
    String s1 = fit(nets[idx].ssid, 12);
    display.setCursor(1,y); display.print(s1);
    display.setCursor(75,y); display.print(nets[idx].rssi);
    display.setCursor(104,y); display.print("C"); display.print(nets[idx].ch);
    display.setTextColor(SSD1306_WHITE);
  }
  // подвал: enc + бар выбранной
  String f = "";
  if(scanSel<netCount){
    f = String(nets[scanSel].enc) + "  " + String(nets[scanSel].rssi) + "dBm";
  }
  drawFooter(f.c_str());
  display.display();
}

// === PORTAL ===
void drawPortal(){
  display.clearDisplay();
  drawHeader();
  display.setCursor(0,16);
  display.print("SSID ");
  display.print(AP_SSID);
  display.setCursor(0,28);
  display.print("PASS ");
  display.print(AP_PASS);
  display.setCursor(0,40);
  if(portalOn){
    display.print("http://");
    display.print(WiFi.softAPIP().toString());
  } else {
    display.print("status OFF");
  }
  drawFooter(portalOn?"OK=stop":"OK=start");
  display.display();
}

// === PACKETS ===
void drawPackets(){
  display.clearDisplay();
  drawHeader();
  if(!sniff){
    display.setCursor(6,BODY_Y+8);
    display.print("idle");
    display.setCursor(6,BODY_Y+20);
    display.print("OK=start on CH1");
    drawFooter("UP=ch OK=go");
    display.display();
    return;
  }
  // диаграмма 40 столбцов * 3px = 120 px, высота 30 px
  uint16_t mx = 1;
  for(int i=0;i<HIST;i++) if(hist[i]>mx) mx=hist[i];
  int base = 48;
  for(int i=0;i<HIST;i++){
    int v = (int)hist[i] * 28 / mx;
    if(v<1 && hist[i]>0) v=1;
    int x = i*3;
    display.fillRect(x, base-v, 2, v, SSD1306_WHITE);
  }
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,13);
  display.print("CH"); display.print(sniffCh);
  display.print(" "); display.print(pkTot);
  display.print("pk");
  drawFooter("UP=ch OK=stop");
  display.display();
}

// === BEACON ===
void drawBeacon(){
  display.clearDisplay();
  drawHeader();
  display.setCursor(0,16);
  if(beaconOn){
    display.print("RUN ");
    display.print(beaconRate); display.print("/s");
    display.setCursor(0,28);
    display.print("sent "); display.print(beaconSent);
    display.setCursor(0,40);
    display.print(fit(fakes[beaconIdx%fakeN],21));
  } else {
    display.print("STOP");
    display.setCursor(0,28);
    display.print("12 fake SSIDs");
    display.setCursor(0,40);
    display.print("OK to start");
  }
  drawFooter("OK=toggle UP=rate");
  display.display();
}

// === RANGE ===
int rangeSel = 0;
float rssiToMeters(int r){
  // tx=-40 @1m, n=2.7
  return powf(10.0f, (-40.0f - r) / 27.0f);
}
void drawRange(){
  display.clearDisplay();
  drawHeader();
  if(netCount==0){
    display.setCursor(6,BODY_Y+8);
    display.print("run SCANNER first");
    drawFooter("BACK=menu");
    display.display();
    return;
  }
  if(rangeSel>=netCount) rangeSel=0;
  int rssi = nets[rangeSel].rssi;
  float d = rssiToMeters(rssi);

  display.setCursor(0,14);
  display.print(fit(nets[rangeSel].ssid,21));
  display.setCursor(0,26);
  display.print(rssi); display.print("dBm  ~");
  display.print(d,1); display.print("m");

  // шкала 1..30м лог
  int x0=6, x1=122, y=44;
  display.drawFastHLine(x0,y,x1-x0,SSD1306_WHITE);
  for(int i=0;i<=3;i++){
    int xx = x0 + (x1-x0)*i/3;
    display.drawFastVLine(xx,y-2,5,SSD1306_WHITE);
  }
  float t = log10f(d+1) / log10f(31.0f);
  if(t<0)t=0; if(t>1)t=1;
  int mx = x0 + (x1-x0)*t;
  int pulse = (millis()/200)%2;
  display.fillRect(mx-2, y-8-pulse, 5, 6, SSD1306_WHITE);

  drawFooter("UP/DN=net");
  display.display();
}

// ===== роутер страниц =====
void render(){
  switch(cur){
    case PG_SCAN:   drawScanner(); break;
    case PG_PORTAL: drawPortal();  break;
    case PG_PKT:    drawPackets(); break;
    case PG_BEACON: drawBeacon();  break;
    case PG_RANGE:  drawRange();   break;
  }
}

// ===== setup/loop =====
uint32_t lastHist=0, lastFrame=0;

void setup(){
  Serial.begin(115200);
  pinMode(BTN_UP,INPUT_PULLUP); pinMode(BTN_DOWN,INPUT_PULLUP);
  pinMode(BTN_OK,INPUT_PULLUP); pinMode(BTN_BACK,INPUT_PULLUP);

  Wire.begin(OLED_SDA, OLED_SCL);
  if(!display.begin(SSD1306_SWITCHCAPVCC,0x3C)) for(;;);
  display.clearDisplay();

  SPI.begin(SD_CLK, SD_MISO, SD_MOSI, SD_CS);
  sdOk = SD.begin(SD_CS);

  WiFi.mode(WIFI_STA); WiFi.disconnect();
  // сразу просканируем чтобы SCANNER был не пустым
  doScan();
}

void loop(){
  if(portalOn) server.handleClient();

  bool up = pressed(bUp);
  bool dn = pressed(bDn);
  bool ok = pressed(bOk);
  bool bk = pressed(bBk);

  // ---- глобальная навигация ----
  // На главном меню: UP/DN выбирают пункт, OK — вход.
  // Внутри страницы: BK — выход в меню.
  static bool inMenu = true;

  if(inMenu){
    if(up && sel>0) sel--;
    if(dn && sel<PG_N-1) sel++;
    if(ok){
      cur = sel;
      inMenu = false;
      // авто-действия при входе
      if(cur==PG_PKT && netCount>0) sniffStart(nets[scanSel].ch);
    }
  } else {
    // внутри страницы
    switch(cur){
      case PG_SCAN:
        if(up && scanSel>0) scanSel--;
        if(dn && scanSel<netCount-1) scanSel++;
        if(ok) doScan();
        break;
      case PG_PORTAL:
        if(ok){ if(portalOn) portalStop(); else portalStart(); }
        break;
      case PG_PKT:
        if(ok){ if(sniff) sniffStop(); else sniffStart(sniffCh); }
        if(up){ sniffCh = sniffCh%13+1; sniffStart(sniffCh); }
        break;
      case PG_BEACON:
        if(ok){ if(beaconOn) beaconStop(); else beaconStart(); }
        if(up){ beaconRate += 5; if(beaconRate>50) beaconRate=5; }
        break;
      case PG_RANGE:
        if(up && rangeSel>0) rangeSel--;
        if(dn && rangeSel<netCount-1) rangeSel++;
        break;
    }
    if(bk){
      // при выходе глушим радио-режимы
      if(cur==PG_PKT) sniffStop();
      if(cur==PG_BEACON) beaconStop();
      inMenu = true;
    }
  }

  // ---- пакеты: гистограмма ----
  if(sniff && millis()-lastHist>200){
    lastHist = millis();
    hist[hi] = pkNow; hi=(hi+1)%HIST; pkNow=0;
  }
  // ---- beacon ----
  beaconTick();

  // ---- отрисовка 20 fps ----
  if(millis()-lastFrame>50){
    lastFrame = millis();
    if(inMenu) drawMainMenu();
    else render();
  }
  delay(5);
}
