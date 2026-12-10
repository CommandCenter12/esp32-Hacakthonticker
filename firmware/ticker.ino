// =====================================================================
//  Ticker - ESP32-S3 handheld (PCB version)
//
//  Libraries (Arduino Library Manager):
//    TFT_eSPI (Bodmer), XPT2046_Touchscreen (Paul Stoffregen),
//    ArduinoJson v7 (Benoit Blanchon), Adafruit NeoPixel
//  Board: ESP32S3 Dev Module, esp32 core 3.x
//    USB CDC On Boot: Enabled  (so Serial works over the USB port)
//    PSRAM: OPI PSRAM          (N16R8 / N8R8 boards)
//
//  IMPORTANT: the display pins are NOT set in this file. TFT_eSPI ignores
//  #defines in the sketch, so they go in TFT_eSPI/User_Setup.h
//  (see User_Setup.h next to this file).
// =====================================================================

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <SPI.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <Adafruit_NeoPixel.h>
#include <Preferences.h>
#include <time.h>

// ===== PCB PINS (from the schematic) =====
// Display (CS 8, RST 9, DC 10, MOSI 11, SCK 12, MISO 13) -> User_Setup.h
const int T_CLK_PIN = 14;   // touch has its OWN SPI bus on the PCB
const int T_CS_PIN  = 15;
const int T_DIN_PIN = 16;   // touch MOSI
const int T_DO_PIN  = 17;   // touch MISO
const int T_IRQ_PIN = 18;
const int BL_PIN    = 40;   // backlight P-MOSFET: LOW = on, HIGH = off
const int LED_PIN   = 21;   // WS2812B RGB LED
const int BTN_PIN   = 42;   // button to GND
const int BAT_PIN   = 1;    // battery divider (R5/R6)
const int USB_PIN   = 2;    // USB 5V divider (R7/R8)

// Divider ratio = (top + bottom) / bottom. Equal resistors -> 2.0.
// Check R5/R6 and R7/R8 values on your schematic and change if needed.
const float BAT_DIVIDER = 2.0;
const float USB_DIVIDER = 2.0;

// Touch calibration (raw XPT2046 values). Turn on TOUCH_DEBUG, tap the
// four corners, and put the smallest/biggest numbers you see here.
#define TOUCH_DEBUG 0
const int TS_MINX = 300, TS_MAXX = 3800;
const int TS_MINY = 300, TS_MAXY = 3800;
const bool TS_FLIP_X = false, TS_FLIP_Y = false;

// ===== CONFIG =====
const char WIFI_SSID[]   = "JetFiber_raed ";      // keep the trailing space
const char WIFI_PASS[]   = "YOUR_WIFI_PASSWORD";
const char FINNHUB_KEY[] = "YOUR_NEW_FINNHUB_KEY";
const char PROXY_HOST[]  = "192.168.86.25";        // your Mac's IP
const float LAT = 31.8536, LON = 35.2326;          // Beit Hanina
const char PIN_CODE[] = "091520";
const unsigned long DIM_AFTER_MS    = 30000UL;     // dim screen
const unsigned long AUTO_LOCK_MS    = 120000UL;    // lock
const unsigned long SCREEN_OFF_MS   = 60000UL;     // backlight off on lock screen
const unsigned long LONG_PRESS_MS   = 1200UL;
const int NSTOCK = 5;
const char* SYMBOLS[NSTOCK] = {"AMD", "MU", "AMZN", "MRVL", "SONY"};

// ===== OBJECTS =====
TFT_eSPI tft = TFT_eSPI();
SPIClass touchSPI(FSPI);                 // display uses HSPI (see User_Setup.h)
XPT2046_Touchscreen ts(T_CS_PIN, T_IRQ_PIN);
Adafruit_NeoPixel led(1, LED_PIN, NEO_GRB + NEO_KHZ800);
Preferences prefs;

// ===== TYPES =====
struct Weather { float temp = 0, hi = 0, lo = 0; int code = 0; bool ok = false; };
enum Screen { SCR_LOCK, SCR_HOME, SCR_CAL, SCR_WEATHER, SCR_CLOCK, SCR_STOCKS, SCR_DETAIL, SCR_SETTINGS };

// ===== STATE =====
float prices[NSTOCK], changes[NSTOCK];
bool stocksOk = false;
Weather wx;
String calLines[8];
int calCount = 0;
String explanation = "";
unsigned long lastStocks = 0, lastSlow = 0, lastTick = 0, lastActivity = 0, lastTapMs = 0;
unsigned long lastBattery = 0, lastWifiTry = 0, lastLed = 0;
Screen screen = SCR_LOCK;
String entered = "";
bool wrongPin = false;
int selStock = 0;
bool wasTouching = false;

int brightness = 200;          // 10..255, saved
bool ledEnabled = true;        // saved
bool dimmed = false, screenOff = false;

float batV = 0, usbV = 0;
int batPct = 0;
bool usbIn = false;

bool btnDown = false, longDone = false;
unsigned long btnSince = 0;

const char* KEYS[4][3] = {{"1","2","3"},{"4","5","6"},{"7","8","9"},{"C","0","<"}};
const int NTILES = 5;
const char* TILE_LABELS[NTILES] = {"CALENDAR", "WEATHER", "CLOCK", "SETTINGS", "LOCK"};
const Screen TILE_SCREENS[NTILES] = {SCR_CAL, SCR_WEATHER, SCR_CLOCK, SCR_SETTINGS, SCR_LOCK};
int tileX(int i) { return 6 + i * 95; }

// ===== BACKLIGHT =====
void setBacklight(int level) {               // 0 = off, 255 = full
  level = constrain(level, 0, 255);
  ledcWrite(BL_PIN, 255 - level);            // P-MOSFET is on when the pin is LOW
}

void applyBacklight() {
  if (screenOff) setBacklight(0);
  else if (dimmed) setBacklight(max(10, brightness / 5));
  else setBacklight(brightness);
}

void wake() {
  bool changed = dimmed || screenOff;
  dimmed = false;
  screenOff = false;
  if (changed) applyBacklight();
}

// ===== POWER SENSING =====
int batteryPercent(float v) {
  // rough LiPo curve
  const float V[] = {3.30, 3.60, 3.70, 3.75, 3.80, 3.85, 3.95, 4.05, 4.15, 4.20};
  const int   P[] = {0,    5,    15,   25,   40,   55,   70,   85,   95,   100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 10; i++)
    if (v <= V[i]) return P[i - 1] + (int)((v - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1]));
  return 100;
}

float readVolts(int pin, float divider) {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(pin);
  return (mv / 8.0f) / 1000.0f * divider;
}

void readPower() {
  float v = readVolts(BAT_PIN, BAT_DIVIDER);
  batV = (batV == 0) ? v : batV * 0.8f + v * 0.2f;      // smooth
  batPct = batteryPercent(batV);
  usbV = readVolts(USB_PIN, USB_DIVIDER);
  usbIn = usbV > 4.0f;
}

bool charging() { return usbIn && batV < 4.15f; }

// ===== RGB LED =====
void setLed(uint8_t r, uint8_t g, uint8_t b) {
  if (!ledEnabled) { r = g = b = 0; }
  led.setPixelColor(0, led.Color(r, g, b));
  led.show();
}

void updateLed(unsigned long now) {
  bool blink = (now / 500) % 2;
  if (WiFi.status() != WL_CONNECTED)     setLed(blink ? 40 : 0, 0, 0);       // red blink: no Wi-Fi
  else if (!usbIn && batPct <= 10)       setLed(blink ? 60 : 0, 0, 0);       // fast red: battery low
  else if (charging())                   setLed(40, 15, 0);                  // orange: charging
  else if (usbIn)                        setLed(0, 40, 0);                   // green: full
  else if (screen == SCR_LOCK)           setLed(0, 0, screenOff ? 0 : 10);   // dim blue: locked
  else if (stocksOk) {
    float avg = 0;
    for (int i = 0; i < NSTOCK; i++) avg += changes[i];
    avg /= NSTOCK;
    if (avg >= 0) setLed(0, 20, 0); else setLed(20, 0, 0);                   // stocks mood
  } else setLed(0, 0, 0);
}

// ===== TOUCH =====
bool readTouch(int& x, int& y) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  if (p.z < 200) return false;
#if TOUCH_DEBUG
  Serial.printf("raw x %d  y %d  z %d\n", p.x, p.y, p.z);
#endif
  x = map(p.x, TS_MINX, TS_MAXX, 0, 479);
  y = map(p.y, TS_MINY, TS_MAXY, 0, 319);
  if (TS_FLIP_X) x = 479 - x;
  if (TS_FLIP_Y) y = 319 - y;
  x = constrain(x, 0, 479);
  y = constrain(y, 0, 319);
  return true;
}

// ===== HTTP =====
String httpGet(Client& c, const char* host, uint16_t port, const String& path) {
  String body;
  if (WiFi.status() != WL_CONNECTED) return body;
  if (!c.connect(host, port)) return body;
  // HTTP/1.0 so the server never sends "chunked" replies that break the JSON
  c.print(String("GET ") + path + " HTTP/1.0\r\nHost: " + host +
          "\r\nUser-Agent: Ticker\r\nConnection: close\r\n\r\n");
  unsigned long t = millis();
  while ((c.connected() || c.available()) && millis() - t < 10000) {
    while (c.available()) { body += (char)c.read(); t = millis(); }
    delay(2);
  }
  c.stop();
  int i = body.indexOf("\r\n\r\n");
  return i >= 0 ? body.substring(i + 4) : body;
}

bool parseJson(const String& body, JsonDocument& doc) {
  int s = body.indexOf('{');
  if (s < 0) return false;
  return !deserializeJson(doc, body.substring(s));
}

// ===== DATA =====
void fetchWeather() {
  WiFiClientSecure c;
  c.setInsecure();
  String path = String("/v1/forecast?latitude=") + String(LAT, 4) + "&longitude=" + String(LON, 4) +
    "&current=temperature_2m,weather_code&daily=temperature_2m_max,temperature_2m_min"
    "&timezone=Asia%2FJerusalem&forecast_days=1";
  JsonDocument doc;
  if (!parseJson(httpGet(c, "api.open-meteo.com", 443, path), doc)) return;
  wx.temp = doc["current"]["temperature_2m"] | 0.0;
  wx.code = doc["current"]["weather_code"] | 0;
  wx.hi = doc["daily"]["temperature_2m_max"][0] | 0.0;
  wx.lo = doc["daily"]["temperature_2m_min"][0] | 0.0;
  wx.ok = true;
}

void fetchStocks() {
  bool any = false;
  for (int i = 0; i < NSTOCK; i++) {
    WiFiClientSecure c;
    c.setInsecure();
    String path = String("/api/v1/quote?symbol=") + SYMBOLS[i] + "&token=" + FINNHUB_KEY;
    JsonDocument doc;
    if (!parseJson(httpGet(c, "finnhub.io", 443, path), doc)) continue;
    prices[i] = doc["c"] | 0.0;
    changes[i] = doc["dp"] | 0.0;
    any = true;
  }
  if (any) stocksOk = true;
}

void fetchCalendar() {
  WiFiClient c;
  String body = httpGet(c, PROXY_HOST, 8080, "/calendar");
  int s = body.indexOf('[');
  if (s < 0) return;                       // keep the old list if the proxy is offline
  JsonDocument doc;
  if (deserializeJson(doc, body.substring(s))) return;
  calCount = 0;
  for (JsonObject ev : doc.as<JsonArray>()) {
    if (calCount >= 8) break;
    calLines[calCount++] = String((const char*)(ev["time"] | "")) + "  " +
                           String((const char*)(ev["title"] | ""));
  }
}

void fetchExplanation(int i) {
  WiFiClient c;
  String body = httpGet(c, PROXY_HOST, 8080, String("/explain?symbol=") + SYMBOLS[i]);
  body.trim();
  explanation = body.length() ? body.substring(0, 400) : String("Proxy offline.");
}

const char* wxText(int c) {
  if (c == 0) return "Clear";
  if (c <= 3) return "Partly cloudy";
  if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 67) return "Rain";
  if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers";
  if (c >= 95) return "Storm";
  return "Cloudy";
}

// getLocalTime() waits 5 s by default if the time isn't set yet -> freezes the UI
bool nowTime(struct tm* ti) { return getLocalTime(ti, 10); }

// ===== UI HELPERS =====
bool inR(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

void button(int x, int y, int w, int h, const char* label, uint16_t fill, uint8_t font) {
  tft.fillRoundRect(x, y, w, h, 6, fill);
  tft.setTextFont(font);
  tft.setTextColor(TFT_WHITE, fill);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(label, x + w / 2, y + h / 2);
  tft.setTextDatum(TL_DATUM);
}

void backButton() { button(0, 0, 90, 40, "< BACK", TFT_DARKGREY, 2); }

void title(const char* t) {
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextFont(4);
  tft.setTextDatum(TC_DATUM);
  tft.drawString(t, 260, 10);
  tft.setTextDatum(TL_DATUM);
}

// word-wraps text inside a box
void drawWrapped(const String& s, int x, int y, int w, int lineH, int maxY) {
  String line, word;
  int cy = y;
  for (int i = 0; i <= (int)s.length(); i++) {
    char ch = i < (int)s.length() ? s[i] : ' ';
    if (ch == ' ' || ch == '\n') {
      String test = line.length() ? line + " " + word : word;
      if (tft.textWidth(test) > w && line.length()) {
        if (cy > maxY) return;
        tft.drawString(line, x, cy);
        cy += lineH;
        line = word;
      } else line = test;
      word = "";
      if (ch == '\n') { if (cy > maxY) return; tft.drawString(line, x, cy); cy += lineH; line = ""; }
    } else word += ch;
  }
  if (line.length() && cy <= maxY) tft.drawString(line, x, cy);
}

void drawStatus(int x, int y, uint16_t bg) {
  // battery + USB + Wi-Fi, ~110 px wide
  tft.fillRect(x, y, 110, 20, bg);
  uint16_t col = batPct <= 15 && !usbIn ? TFT_RED : TFT_WHITE;
  tft.drawRect(x, y + 3, 30, 14, col);
  tft.fillRect(x + 30, y + 7, 3, 6, col);
  tft.fillRect(x + 2, y + 5, (26 * batPct) / 100, 10, col);
  char buf[12];
  snprintf(buf, sizeof buf, "%d%%", batPct);
  tft.setTextFont(2);
  tft.setTextColor(col, bg);
  tft.drawString(buf, x + 38, y + 2);
  if (usbIn) { tft.setTextColor(TFT_YELLOW, bg); tft.drawString("USB", x + 74, y + 2); }
  else if (WiFi.status() != WL_CONNECTED) { tft.setTextColor(TFT_RED, bg); tft.drawString("NoWiFi", x + 70, y + 2); }
}

void drawTopClock() {
  struct tm ti;
  char buf[24];
  tft.fillRect(0, 0, 360, 56, TFT_DARKGREY);
  tft.setTextColor(TFT_WHITE, TFT_DARKGREY);
  if (nowTime(&ti)) {
    tft.setTextFont(4);
    strftime(buf, sizeof buf, "%H:%M", &ti);
    tft.drawString(buf, 10, 6);
    tft.setTextFont(2);
    strftime(buf, sizeof buf, "%d/%m/%Y", &ti);
    tft.drawString(buf, 10, 36);
  }
  tft.setTextFont(4);
  if (wx.ok) snprintf(buf, sizeof buf, "%.0f C", wx.temp); else snprintf(buf, sizeof buf, "-- C");
  tft.drawString(buf, 130, 6);
  tft.setTextFont(2);
  tft.drawString(wx.ok ? wxText(wx.code) : "...", 130, 34);
  drawStatus(245, 18, TFT_DARKGREY);
}

// ===== SCREENS =====
void drawHome() {
  tft.fillScreen(TFT_BLACK);
  drawTopClock();
  button(370, 8, 100, 40, "STOCKS", TFT_NAVY, 2);
  for (int i = 0; i < NTILES; i++) button(tileX(i), 70, 89, 100, TILE_LABELS[i], 0x1926, 2);

  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setTextFont(2);
  tft.drawString("TODAY", 10, 185);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  if (calCount == 0) { tft.drawString("No events today", 10, 205); return; }
  for (int i = 0; i < calCount && i < 5; i++) {
    String line = calLines[i];
    if (line.length() > 55) line = line.substring(0, 55);
    tft.drawString(line, 10, 205 + i * 22);
  }
}

void drawCal() {
  tft.fillScreen(TFT_BLACK);
  backButton();
  title("CALENDAR");
  tft.setTextFont(2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  if (calCount == 0) { tft.drawString("No events today", 20, 80); return; }
  for (int i = 0; i < calCount; i++) tft.drawString(calLines[i], 20, 60 + i * 30);
}

void drawWeather() {
  tft.fillScreen(TFT_BLACK);
  backButton();
  title("WEATHER");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  if (!wx.ok) { tft.setTextFont(4); tft.drawString("Loading...", 20, 80); return; }
  char buf[32];
  tft.setTextFont(7);
  snprintf(buf, sizeof buf, "%.0f", wx.temp);
  tft.drawString(buf, 40, 60);
  tft.setTextFont(4);
  tft.drawString("C", 40 + tft.textWidth(buf, 7) + 10, 70);
  tft.drawString(wxText(wx.code), 40, 180);
  snprintf(buf, sizeof buf, "High %.0f   Low %.0f", wx.hi, wx.lo);
  tft.drawString(buf, 40, 230);
  tft.setTextFont(2);
  tft.drawString("Beit Hanina, Jerusalem", 40, 280);
}

void drawClockBody() {
  tft.fillRect(0, 60, 480, 260, TFT_BLACK);
  struct tm ti;
  if (!nowTime(&ti)) {
    tft.setTextFont(4);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("Waiting for time...", 100, 150);
    return;
  }
  char buf[24];
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextDatum(TC_DATUM);
  tft.setTextFont(7);
  strftime(buf, sizeof buf, "%H:%M:%S", &ti);
  tft.drawString(buf, 240, 100);
  tft.setTextFont(4);
  strftime(buf, sizeof buf, "%A %d/%m/%Y", &ti);
  tft.drawString(buf, 240, 230);
  tft.setTextDatum(TL_DATUM);
}

void drawClock() {
  tft.fillScreen(TFT_BLACK);
  backButton();
  drawClockBody();
}

void drawStocks() {
  tft.fillScreen(TFT_BLACK);
  backButton();
  title("STOCKS");
  for (int i = 0; i < NSTOCK; i++) {
    int y = 50 + i * 54;
    tft.fillRoundRect(10, y, 460, 48, 6, TFT_DARKGREY);
    tft.setTextColor(TFT_WHITE, TFT_DARKGREY);
    tft.setTextFont(4);
    tft.drawString(SYMBOLS[i], 20, y + 12);
    char buf[24];
    if (stocksOk) snprintf(buf, sizeof buf, "$%.2f", prices[i]); else snprintf(buf, sizeof buf, "--");
    tft.drawString(buf, 180, y + 12);
    snprintf(buf, sizeof buf, "%+.2f%%", changes[i]);
    tft.setTextColor(changes[i] >= 0 ? TFT_GREEN : TFT_RED, TFT_DARKGREY);
    tft.drawString(buf, 340, y + 12);
  }
}

void drawDetail() {
  tft.fillScreen(TFT_BLACK);
  backButton();
  title(SYMBOLS[selStock]);
  char buf[32];
  snprintf(buf, sizeof buf, "$%.2f  %+.2f%%", prices[selStock], changes[selStock]);
  tft.setTextFont(4);
  tft.setTextColor(changes[selStock] >= 0 ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.drawString(buf, 10, 55);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextFont(2);
  drawWrapped(explanation, 10, 95, 460, 18, 270);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("Based on recent headlines. Not investment advice.", 10, 296);
}

void drawSettings() {
  tft.fillScreen(TFT_BLACK);
  backButton();
  title("SETTINGS");
  char buf[48];

  tft.setTextFont(4);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Brightness", 20, 70);
  button(220, 60, 60, 44, "-", TFT_DARKGREY, 4);
  snprintf(buf, sizeof buf, "%d%%", brightness * 100 / 255);
  tft.fillRect(290, 60, 90, 44, TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(buf, 295, 70);
  button(390, 60, 60, 44, "+", TFT_DARKGREY, 4);

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("RGB light", 20, 130);
  button(220, 120, 230, 44, ledEnabled ? "ON" : "OFF", ledEnabled ? TFT_DARKGREEN : TFT_MAROON, 4);

  tft.setTextFont(2);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  snprintf(buf, sizeof buf, "Battery: %.2f V  (%d%%)  %s", batV, batPct,
           charging() ? "charging" : (usbIn ? "full" : "on battery"));
  tft.drawString(buf, 20, 190);
  snprintf(buf, sizeof buf, "USB: %s (%.2f V)", usbIn ? "plugged in" : "not plugged in", usbV);
  tft.drawString(buf, 20, 212);
  if (WiFi.status() == WL_CONNECTED) {
    snprintf(buf, sizeof buf, "Wi-Fi: %d dBm   IP %s", WiFi.RSSI(), WiFi.localIP().toString().c_str());
  } else snprintf(buf, sizeof buf, "Wi-Fi: not connected");
  tft.drawString(buf, 20, 234);
  tft.drawString("Button: tap = lock / wake,  hold = screen off", 20, 268);
}

void drawDots() {
  tft.fillRect(0, 0, 480, 78, TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextFont(4);
  tft.drawString("ENTER PIN", 160, 8);
  for (int i = 0; i < 6; i++) {
    uint16_t col = (i < (int)entered.length()) ? TFT_WHITE : TFT_DARKGREY;
    tft.fillCircle(170 + i * 28, 52, 8, col);
  }
  if (wrongPin) {
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.setTextFont(2);
    tft.drawString("WRONG", 360, 44);
  }
  drawStatus(10, 50, TFT_BLACK);
}

void drawLock() {
  tft.fillScreen(TFT_BLACK);
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 3; c++)
      button(c * 160 + 4, 80 + r * 60 + 3, 152, 54, KEYS[r][c], TFT_DARKGREY, 4);
  drawDots();
}

void go(Screen s) {
  screen = s;
  switch (s) {
    case SCR_LOCK:     entered = ""; wrongPin = false; drawLock(); break;
    case SCR_HOME:     drawHome(); break;
    case SCR_CAL:      drawCal(); break;
    case SCR_WEATHER:  drawWeather(); break;
    case SCR_CLOCK:    drawClock(); break;
    case SCR_STOCKS:   drawStocks(); break;
    case SCR_DETAIL:   drawDetail(); break;
    case SCR_SETTINGS: drawSettings(); break;
  }
}

void redrawCurrent() {
  if (screen != SCR_LOCK && screen != SCR_DETAIL) go(screen);
}

// ===== TAP HANDLERS =====
void lockTap(int x, int y) {
  if (y < 80) return;
  int r = (y - 80) / 60;
  int c = x / 160;
  if (r > 3 || c > 2) return;
  String k = KEYS[r][c];
  wrongPin = false;
  if (k == "C") entered = "";
  else if (k == "<") { if (entered.length()) entered.remove(entered.length() - 1); }
  else if (entered.length() < 6) entered += k;

  if (entered.length() == 6) {
    if (entered == PIN_CODE) { entered = ""; go(SCR_HOME); return; }
    entered = "";
    wrongPin = true;
  }
  drawDots();
}

void settingsTap(int x, int y) {
  if (inR(x, y, 220, 60, 60, 44)) brightness = max(10, brightness - 25);
  else if (inR(x, y, 390, 60, 60, 44)) brightness = min(255, brightness + 25);
  else if (inR(x, y, 220, 120, 230, 44)) ledEnabled = !ledEnabled;
  else return;
  prefs.putInt("bright", brightness);
  prefs.putBool("led", ledEnabled);
  applyBacklight();
  drawSettings();
}

void handleTap(int x, int y) {
  if (screen == SCR_LOCK) { lockTap(x, y); return; }
  if (inR(x, y, 0, 0, 90, 40) && screen != SCR_HOME) {
    go(screen == SCR_DETAIL ? SCR_STOCKS : SCR_HOME);
    return;
  }
  if (screen == SCR_HOME) {
    if (inR(x, y, 370, 8, 100, 40)) { go(SCR_STOCKS); return; }
    for (int i = 0; i < NTILES; i++)
      if (inR(x, y, tileX(i), 70, 89, 100)) { go(TILE_SCREENS[i]); return; }
  } else if (screen == SCR_SETTINGS) {
    settingsTap(x, y);
  } else if (screen == SCR_STOCKS) {
    for (int i = 0; i < NSTOCK; i++) {
      if (inR(x, y, 10, 50 + i * 54, 460, 48)) {
        selStock = i;
        explanation = "Loading...";
        go(SCR_DETAIL);
        fetchExplanation(i);
        drawDetail();
        return;
      }
    }
  }
}

// ===== BUTTON (GPIO42) =====
void tickButton(unsigned long now) {
  bool down = digitalRead(BTN_PIN) == LOW;
  if (down && !btnDown) { btnDown = true; longDone = false; btnSince = now; }
  if (down && btnDown && !longDone && now - btnSince > LONG_PRESS_MS) {
    longDone = true;                                   // hold: screen off
    screenOff = true;
    applyBacklight();
  }
  if (!down && btnDown) {
    btnDown = false;
    if (!longDone && now - btnSince > 30) {            // short tap
      lastActivity = now;
      if (screenOff || dimmed) wake();
      else if (screen != SCR_LOCK) go(SCR_LOCK);
    }
  }
}

// ===== DISPLAY TICK =====
void tickDisplay(unsigned long now) {
  int tx, ty;
  bool touching = readTouch(tx, ty);
  if (touching && !wasTouching && now - lastTapMs > 200) {
    lastTapMs = now;
    lastActivity = now;
    if (screenOff || dimmed) wake();                   // first tap only wakes the screen
    else handleTap(tx, ty);
  }
  wasTouching = touching;

  unsigned long idle = now - lastActivity;
  if (screen != SCR_LOCK && idle > AUTO_LOCK_MS) go(SCR_LOCK);
  if (!dimmed && !screenOff && idle > DIM_AFTER_MS) { dimmed = true; applyBacklight(); }
  if (screen == SCR_LOCK && !screenOff && idle > AUTO_LOCK_MS + SCREEN_OFF_MS) {
    screenOff = true;
    applyBacklight();
  }

  if (now - lastTick > 1000) {
    lastTick = now;
    if (screenOff) return;
    if (screen == SCR_HOME) drawTopClock();
    else if (screen == SCR_CLOCK) drawClockBody();
  }
}

// ===== WIFI =====
bool connectWifi(unsigned long timeoutMs) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(250);
  return WiFi.status() == WL_CONNECTED;
}

void refreshAll() {
  fetchWeather();
  fetchStocks();
  fetchCalendar();
}

// ===== SETUP / LOOP =====
void setup() {
  Serial.begin(115200);

  pinMode(BTN_PIN, INPUT_PULLUP);
  analogReadResolution(12);
  ledcAttach(BL_PIN, 5000, 8);         // esp32 core 3.x API
  setBacklight(0);

  prefs.begin("ticker", false);
  brightness = prefs.getInt("bright", 200);
  ledEnabled = prefs.getBool("led", true);

  led.begin();
  led.setBrightness(255);
  setLed(0, 0, 0);

  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  applyBacklight();

  touchSPI.begin(T_CLK_PIN, T_DO_PIN, T_DIN_PIN, T_CS_PIN);
  ts.begin(touchSPI);
  ts.setRotation(1);

  readPower();
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextFont(2);
  tft.drawString("Connecting Wi-Fi...", 20, 20);

  if (connectWifi(20000)) {
    configTzTime("IST-2IDT,M3.4.4/26,M10.5.0", "pool.ntp.org");   // Israel time, auto DST
    tft.drawString("Loading data...", 20, 44);
    refreshAll();
  } else {
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.drawString("Wi-Fi failed - will keep retrying.", 20, 44);
    delay(1500);
  }

  unsigned long now = millis();
  lastStocks = lastSlow = lastTick = lastActivity = lastBattery = lastWifiTry = now;
  go(SCR_LOCK);
}

void loop() {
  unsigned long now = millis();
  tickButton(now);
  tickDisplay(now);

  if (now - lastBattery > 5000) {
    lastBattery = now;
    readPower();
    if (screen == SCR_LOCK && !screenOff) drawStatus(10, 50, TFT_BLACK);
  }
  if (now - lastLed > 250) { lastLed = now; updateLed(now); }

  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastWifiTry > 30000) { lastWifiTry = now; WiFi.reconnect(); }
    return;
  }
  static bool timeSet = false;
  if (!timeSet) {                                        // Wi-Fi came back (or first connect)
    configTzTime("IST-2IDT,M3.4.4/26,M10.5.0", "pool.ntp.org");
    timeSet = true;
    if (!wx.ok) { refreshAll(); redrawCurrent(); }
  }

  if (screenOff) return;                                  // save battery while the screen is off
  if (now - lastStocks > 60000) {
    lastStocks = now;
    fetchStocks();
    redrawCurrent();
  }
  if (now - lastSlow > 600000) {
    lastSlow = now;
    fetchWeather();
    fetchCalendar();
    redrawCurrent();
  }
}
