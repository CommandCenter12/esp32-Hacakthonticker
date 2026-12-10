# ESP32-S3 Handheld Stock & Info Ticker

A custom carrier PCB and ESP32-S3 firmware driving a 4.0" ST7796S TFT display with touch input, an IP5306 power/battery circuit, a WS2812B RGB status LED, and a physical button.

## Hardware Layout
PCB Front<img width="2160" height="1201" alt="hackathon pcb front" src="https://github.com/user-attachments/assets/b7f24170-cdae-442f-b29c-1d6282f632d0" />
PCB Back<img width="2160" height="1274" alt="Hackathonpcb Back" src="https://github.com/user-attachments/assets/6d0eafe9-c2b8-4c07-8131-bbbd01676ffc" />

## Repository Structure
- `Hardware/` — Gerber archive (`Gerber_PCB1_2026-12-10.zip`), board renders, and schematic PDF (`schematic.pdf.pdf`)
- `firmware/` — ESP32-S3 Arduino sketch (`ticker.ino`) and `TFT_eSPI` configuration (`User_Setup.h`)
- `BOM.csv` — Bill of materials with components and quantities

## Pinout
| Function | ESP32-S3 Pin | Notes |
| --- | --- | --- |
| TFT CS / RST / DC | GPIO 8 / 9 / 10 | Set in `User_Setup.h` (`ST7796_DRIVER`) |
| TFT MOSI / SCLK / MISO | GPIO 11 / 12 / 13 | HSPI display bus in `User_Setup.h` |
| Touch CLK / CS / DIN / DO / IRQ | GPIO 14 / 15 / 16 / 17 / 18 | Dedicated SPI bus in `ticker.ino` |
| Backlight (`BL_PIN`) | GPIO 40 | Active LOW P-MOSFET (`0` = off, `255` = full) |
| RGB LED (`LED_PIN`) | GPIO 21 | WS2812B status LED |
| Push Button (`BTN_PIN`) | GPIO 42 | Active LOW to GND (tap = lock/wake, hold = screen off) |
| Battery Sense (`BAT_PIN`) | GPIO 1 | Voltage divider input |
| USB Sense (`USB_PIN`) | GPIO 2 | USB 5V divider input |

## Setup & Flashing
1. Copy `firmware/User_Setup.h` into `Documents/Arduino/libraries/TFT_eSPI/User_Setup.h` (back up the original file first).
2. Open `firmware/ticker.ino` in Arduino IDE and install `TFT_eSPI`, `XPT2046_Touchscreen`, `ArduinoJson` (v7), and `Adafruit NeoPixel`.
3. Select **ESP32S3 Dev Module** with **USB CDC On Boot: Enabled** and **PSRAM: OPI PSRAM**, update your Wi-Fi/API config in `ticker.ino`, and upload.
