# FOXZERO_WIFI [Русский](./README-ru.md)
Multi-purpose Wi-Fi firmware for ESP32 WROOM: network scanner, captive portal with SD file manager, packet sniffer with live chart, beacon spam, and RSSI-based distance estimation. OLED SSD1306 + 4 buttons.

# FOXZERO_WIFI_1.0

Wi-Fi firmware for ESP32 WROOM (30-pin) with OLED display, SD card, and 4-button control.

## Features

- **SCANNER** — scan nearby Wi-Fi networks: SSID, RSSI, channel, encryption type
- **PORTAL** — access point + web server with SD file manager (download files to phone)
- **PACKETS** — packet sniffer on the selected network with live animated bar chart
- **BEACON** — 12 fake beacon frames with joke SSIDs
- **RANGE** — RSSI-based distance estimation

## Hardware

| Component | Pins |
|---|---|
| OLED SSD1306 128×64 | VCC→3V3, GND→GND, SCL→22, SDA→21 |
| Buttons | UP→27, DOWN→26, OK→33, BACK→32 |
| SD card | CS→15, MOSI→13, CLK→14, MISO→17, 3V3→3V3, GND→GND |

## Libraries

`Adafruit SSD1306`, `Adafruit GFX Library` (everything else is bundled with ESP32 core).

## Controls

Main menu: `UP/DOWN` — select, `OK` — enter.
Inside a section: `UP/DOWN` — parameter, `OK` — action, `BACK` — go back.

## Access Point

SSID: `foxzero_wifi`, password: `foxzero123`, URL: `http://192.168.4.1`

## License

MIT
