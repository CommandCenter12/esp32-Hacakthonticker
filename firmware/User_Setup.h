// Replace the contents of  Documents/Arduino/libraries/TFT_eSPI/User_Setup.h
// with this file (keep a copy of the original).
// Pins match the Ticker PCB.

#define ST7796_DRIVER
#define TFT_WIDTH  320
#define TFT_HEIGHT 480

#define TFT_MISO 13
#define TFT_MOSI 11
#define TFT_SCLK 12
#define TFT_CS    8
#define TFT_DC   10
#define TFT_RST   9
// No TOUCH_CS: on the PCB the touch chip has its own SPI pins,
// so the sketch drives it with the XPT2046_Touchscreen library.
// No TFT_BL: the sketch controls the backlight on GPIO40.

#define USE_HSPI_PORT   // needed on ESP32-S3 with esp32 core 3.x

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define LOAD_GFXFF
#define SMOOTH_FONT

#define SPI_FREQUENCY       27000000
#define SPI_READ_FREQUENCY  20000000
