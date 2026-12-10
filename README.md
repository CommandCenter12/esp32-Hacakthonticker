# ESP32-S3 Stock Ticker PCB

This is my custom 2-layer carrier PCB (`140 x 75 mm`) designed in EasyEDA Pro. It connects an **ESP32-S3-DevKitC-1** to a **4.0" ST7796S SPI TFT screen (480x320 with touch)** so I don't have to use a messy breadboard and jumper wires.

## How the Board is Laid Out

* **Front:** Has the ESP32-S3 (`2x 1x22` female headers) and the `1x14` screen socket so the display sits flat on top without hitting anything.
* **Back:** Has the LiPo battery plug (`JST-PH 2-pin`) and space to tape/velcro the battery flat. All the buttons and ports (USB-C, ON/OFF switch, wake button, GPIO button, and status LED) sit along the bottom edge on the back so they are easy to reach.
* **Mounting:** `4x M3` holes (`3.2 mm` drill) in the corners for standoffs or a 3D-printed case.

## Parts List

| Part | Qty | Details |
| :--- | :---: | :--- |
| Custom Carrier PCB | 1 | `140 x 75 mm`, 2-layer |
| ESP32-S3-DevKitC-1 | 1 | Plugs into the `2x 1x22` headers |
| 4.0" ST7796S TFT Display | 1 | `480x320` SPI screen + touch (`1x14` header) |
| 1x22 Female Headers | 2 | `2.54 mm` pitch for the ESP32-S3 |
| 1x14 Female Header | 1 | `2.54 mm` pitch for the screen |
| 3.7V LiPo Battery | 1 | Plugs into the 2-pin JST connector on the back |
| M3 Standoffs & Screws | 4 | Fits the `3.2 mm` corner holes |

## Screen & Touch Pins (`1x14` Header)

| Pin | Label | What it Does | ESP32-S3 Pin |
| :---: | :--- | :--- | :--- |
| 1 | `VCC` | Screen Power | `3V3` / `5V` |
| 2 | `GND` | Ground | `GND` |
| 3 | `CS` | Screen Chip Select | `GPIO8` |
| 4 | `RESET` | Screen Reset | *(Fill in GPIO)* |
| 5 | `DC` | Data / Command | *(Fill in GPIO)* |
| 6 | `SDI` | SPI MOSI | *(Fill in GPIO)* |
| 7 | `SCK` | SPI Clock | *(Fill in GPIO)* |
| 8 | `LED` | Backlight | `3V3` / GPIO |
| 9 | `SDO` | SPI MISO | *(Fill in GPIO)* |
| 10 | `T_CLK` | Touch Clock | *(Fill in GPIO)* |
| 11 | `T_CS` | Touch Chip Select | *(Fill in GPIO)* |
| 12 | `T_DIN` | Touch MOSI | *(Fill in GPIO)* |
| 13 | `T_DO` | Touch MISO | *(Fill in GPIO)* |
| 14 | `T_IRQ` | Touch Interrupt | *(Fill in GPIO)* |

## Files in This Repo

* `hardware/` - Schematic PDF, PCB screenshots, and Gerbers for ordering
* `firmware/` - ESP32-S3 code for pulling stock prices and running the screen
* `BOM.csv` - Parts list
* `README.md` - Project overview

## Putting It Together

1. Solder the `2x 1x22` headers and the `1x14` header onto the **front** of the PCB. Make sure Pin 1 lines up with the mark on the board.
2. Clip the sharp pins sticking out on the **back** and put Kapton or electrical tape over them so they don't poke the battery.
3. Plug in the ESP32-S3 and the 4.0" screen, screw in the `4x M3` standoffs, and upload the code over USB-C.
