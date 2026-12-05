#include "display_touch.h"

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include <Wire.h>
#include <lvgl.h>

#include "board_pins.h"

namespace {
// 16 MHz is the panel spec, but with the frame buffer in PSRAM (Arduino-ESP32 2.x has no bounce buffers)
// the LCD runs short of data and the picture shakes. 14 MHz (~34 Hz refresh) leaves headroom.
#if ESP_ARDUINO_VERSION_MAJOR >= 3
constexpr int kDefaultPclkMhz = PCLK_HZ / 1000000;   // bounce buffers feed the LCD: full speed is steady
#else
constexpr int kDefaultPclkMhz = PCLK_HZ / 1000000 > 12 ? 12 : PCLK_HZ / 1000000;   // most headroom without bounce buffers
#endif

// Created in displayTouchBegin() with the pixel clock chosen in Settings (Sleep & screen > Screen clock).
Arduino_ESP32RGBPanel* rgbpanel = nullptr;
Arduino_RGB_Display* gfx = nullptr;
int pclkMhz = 0;

// --- minimal GT911 driver (the library called pinMode/digitalWrite on the "-1" reset pin of the
// Waveshare board -> gpio_set_level(227) errors and a crash). Reset is done by the caller.
uint8_t gtAddr = 0;
bool gtRead(uint16_t reg, uint8_t* buf, size_t n) {
  Wire.beginTransmission(gtAddr);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)gtAddr, (int)n) != (int)n) return false;
  for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
void gtClear() {
  Wire.beginTransmission(gtAddr);
  Wire.write(0x81);
  Wire.write(0x4E);
  Wire.write(0);
  Wire.endTransmission();
}
bool gtProbe() {
  const uint8_t addrs[2] = {0x5D, 0x14};
  for (uint8_t a : addrs) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { gtAddr = a; return true; }
  }
  return false;
}
bool touchOk = false;

// 1 = touched (x, y set), 0 = released, -1 = nothing new / no touch chip
int gtPoll(int& x, int& y) {
  if (!touchOk) return -1;
  uint8_t st = 0;
  if (!gtRead(0x814E, &st, 1) || !(st & 0x80)) return -1;
  uint8_t n = st & 0x0F;
  int res = 0;
  if (n > 0 && n <= 5) {
    // point 1: 0x814F track id, 0x8150/51 X (low, high), 0x8152/53 Y (low, high), 0x8154/55 size
    uint8_t p[7];
    if (gtRead(0x814F, p, 7)) {
      x = p[1] | (p[2] << 8);
      y = p[3] | (p[4] << 8);
#if TOUCH_ROTATION == ROTATION_INVERTED
      x = SCREEN_W - 1 - x;
      y = SCREEN_H - 1 - y;
#endif
      if (x < 0) x = 0;
      if (x >= SCREEN_W) x = SCREEN_W - 1;
      if (y < 0) y = 0;
      if (y >= SCREEN_H) y = SCREEN_H - 1;
      res = 1;
    }
  }
  gtClear();
  return res;
}

uint32_t lastTouchMs = 0;
bool panelUp = false;
int gDisplayError = 0;   // 0 ok, 1 no PSRAM, 2 RGB panel start failed, 3 draw buffers

#if HAS_CH422G
// CH422G I/O expander (Waveshare 7"): write 0x01 to 0x24 = outputs enabled,
// then the output byte to 0x38. Bit n = EXIO n.
uint8_t exio = 0;
bool exioOk = false;
void ch422gWrite() {
  for (int tries = 0; tries < 3; tries++) {   // I2C can NACK right after power-up
    Wire.beginTransmission(0x24);
    Wire.write(0x01);
    uint8_t a = Wire.endTransmission();
    Wire.beginTransmission(0x38);
    Wire.write(exio);
    uint8_t b = Wire.endTransmission();
    exioOk = (a == 0 && b == 0);
    if (exioOk) return;
    delay(5);
  }
  Serial.println("[display] CH422G expander not answering (check I2C pins 8/9)");
}
void exioSet(int bit, bool on) {
  if (on) exio |= (1 << bit);
  else exio &= ~(1 << bit);
  ch422gWrite();
}
#endif

void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  uint32_t w = lv_area_get_width(area), h = lv_area_get_height(area);
  gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t*)px, w, h);
  lv_display_flush_ready(disp);
}

void touchCb(lv_indev_t*, lv_indev_data_t* data) {
  static int16_t lx = 0, ly = 0;
  static bool down = false;
  int x, y;
  int r = gtPoll(x, y);
  if (r == 1) { lx = x; ly = y; down = true; lastTouchMs = millis(); }
  else if (r == 0) down = false;     // r < 0: no new data, keep the last state
  data->point.x = lx;
  data->point.y = ly;
  data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

uint32_t tickCb() { return millis(); }

}  // namespace

#if HAS_CH422G
void expanderSet(int bit, bool on) { exioSet(bit, on); }   // SD card CS (net/sd_esp32.cpp)
#endif

void setBacklight(uint8_t percent) {
#if HAS_CH422G
  exioSet(CH422G_EXIO_BL, percent > 0);   // on/off only on this board
#else
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_BACKLIGHT, map(percent > 100 ? 100 : percent, 0, 100, 0, 255));
#else
  ledcWrite(0, map(percent > 100 ? 100 : percent, 0, 100, 0, 255));
#endif
#endif
}

bool displayReady() { return panelUp; }
int displayPclkMhz() { return pclkMhz ? pclkMhz : kDefaultPclkMhz; }
void displaySetPclkMhz(int mhz) {   // used from the next start
  Preferences p;
  p.begin("panel", false);
  p.putUChar("pclk", (uint8_t)mhz);
  p.end();
}
int displayError() { return gDisplayError; }

// No picture: tell what failed with the backlight. N short flashes, pause, repeat (N = displayError()).
void blinkError(int n) {
  for (int i = 0; i < n; i++) {
    setBacklight(100);
    delay(250);
    setBacklight(0);
    delay(250);
  }
  delay(1500);
}
void diagClear(uint16_t c) { if (panelUp) gfx->fillScreen(c); }
void diagRect(int x, int y, int w, int h, uint16_t c) { if (panelUp) gfx->fillRect(x, y, w, h, c); }
void diagLine(int line, const char* text, uint16_t c, uint8_t size) {
  if (!panelUp) return;
  int y = 8 + line * 30;
  gfx->fillRect(0, y - 2, SCREEN_W, 28, 0x0000);
  gfx->setTextSize(size);
  gfx->setTextColor(c);
  gfx->setCursor(12, y);
  gfx->print(text);
}
bool touchPoint(int& x, int& y) { return gtPoll(x, y) == 1; }
bool touchFound() { return touchOk; }

uint32_t msSinceLastTouch() { return millis() - lastTouchMs; }

bool displayTouchBegin() {
  Serial.printf("[boot] free heap %u, PSRAM %u (found: %s)\n", (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getFreePsram(), psramFound() ? "yes" : "NO");
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
  Wire.setClock(400000);
#if HAS_CH422G
  // reset the LCD and the touch controller through the expander; INT low while the touch
  // controller leaves reset selects the GT911 address 0x5D
  pinMode(PIN_TOUCH_INT, OUTPUT);
  digitalWrite(PIN_TOUCH_INT, LOW);
  exio = 0;
  ch422gWrite();
  delay(20);
  exioSet(CH422G_EXIO_LCD_RST, true);
  exioSet(CH422G_EXIO_TP_RST, true);
  delay(60);
  pinMode(PIN_TOUCH_INT, INPUT);
  exioSet(CH422G_EXIO_SD_CS, true);   // SD card not selected
#else
  if (PIN_TOUCH_RST >= 0) {           // GT911 reset with INT low -> address 0x5D
    if (PIN_TOUCH_INT >= 0) { pinMode(PIN_TOUCH_INT, OUTPUT); digitalWrite(PIN_TOUCH_INT, LOW); }
    pinMode(PIN_TOUCH_RST, OUTPUT);
    digitalWrite(PIN_TOUCH_RST, LOW);
    delay(10);
    digitalWrite(PIN_TOUCH_RST, HIGH);
    delay(60);
    if (PIN_TOUCH_INT >= 0) pinMode(PIN_TOUCH_INT, INPUT);
  }
#endif
  if (!psramFound()) {   // the 768 KB frame buffer lives in PSRAM
    Serial.println("[display] PSRAM not found: the screen cannot start (board needs 8 MB OPI PSRAM enabled)");
    gDisplayError = 1;
    return false;
  }
  {
    Preferences p;
    p.begin("panel", true);
    pclkMhz = p.getUChar("pclk", 0);
    p.end();
    if (pclkMhz < 8 || pclkMhz > 20) pclkMhz = kDefaultPclkMhz;
  }
  Serial.printf("[display] pixel clock %d MHz\n", pclkMhz);
  rgbpanel = new Arduino_ESP32RGBPanel(
      PIN_DE, PIN_VSYNC, PIN_HSYNC, PIN_PCLK,
      PIN_R0, PIN_R1, PIN_R2, PIN_R3, PIN_R4,
      PIN_G0, PIN_G1, PIN_G2, PIN_G3, PIN_G4, PIN_G5,
      PIN_B0, PIN_B1, PIN_B2, PIN_B3, PIN_B4,
      0 /* hsync_polarity */, HSYNC_FRONT, HSYNC_PULSE, HSYNC_BACK,
      0 /* vsync_polarity */, VSYNC_FRONT, VSYNC_PULSE, VSYNC_BACK,
      1 /* pclk_active_neg */, pclkMhz * 1000000, false /* useBigEndian */, 0 /* de_idle_high */,
      0 /* pclk_idle_high */, SCREEN_W * 10 /* bounce buffer: 10 lines in internal RAM feed the LCD */);
  gfx = new Arduino_RGB_Display(SCREEN_W, SCREEN_H, rgbpanel, 0, true);
  if (!gfx->begin()) {
    Serial.println("[display] RGB panel init failed");
    gDisplayError = 2;
    return false;
  }
  gfx->fillScreen(0x0000);
  panelUp = true;

#if !HAS_CH422G
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BACKLIGHT, 5000, 8);
#else
  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_BACKLIGHT, 0);
#endif
#endif
  setBacklight(80);

  touchOk = gtProbe();
  if (touchOk) {
    gtClear();
    Serial.printf("[touch] GT911 at 0x%02X\n", gtAddr);
  } else {
    Serial.println("[touch] GT911 not found on I2C: the screen works, touch is off");
  }

  lv_init();
  lv_tick_set_cb(tickCb);

  lv_display_t* disp = lv_display_create(SCREEN_W, SCREEN_H);
  // Draw buffers in fast INTERNAL RAM: LVGL renders there and only the finished pixels are copied to the
  // PSRAM frame buffer. Rendering straight into PSRAM doubles PSRAM traffic, and the LCD - which reads the
  // frame buffer from PSRAM non-stop - then misses data and the picture shakes / shifts sideways.
  // PSRAM only if internal RAM is short.
  const int lineSteps[] = {16, 10};   // 2 x 16 lines = 51 KB: leaves internal RAM for Wi-Fi and TLS
  void *buf1 = nullptr, *buf2 = nullptr;
  size_t bufBytes = 0;
  const uint32_t caps[] = {MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT};
  for (uint32_t cap : caps) {
    for (int lines : lineSteps) {
      bufBytes = (size_t)SCREEN_W * lines * sizeof(uint16_t);
      buf1 = heap_caps_malloc(bufBytes, cap);
      buf2 = buf1 ? heap_caps_malloc(bufBytes, cap) : nullptr;
      if (buf1 && buf2) break;
      if (buf1) heap_caps_free(buf1);
      buf1 = buf2 = nullptr;
    }
    if (buf1) {
      Serial.printf("[display] draw buffers 2 x %u bytes in %s\n", (unsigned)bufBytes,
                    cap & MALLOC_CAP_INTERNAL ? "internal RAM" : "PSRAM");
      break;
    }
  }
  if (!buf1) {
    Serial.println("[display] LVGL draw buffer allocation failed");
    gDisplayError = 3;
    return false;
  }
  lv_display_set_buffers(disp, buf1, buf2, bufBytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flushCb);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  // bounce buffers keep the LCD fed, so redraw at 50 fps for smoother scrolling and animation
  if (lv_timer_t* rt = lv_display_get_refr_timer(disp)) lv_timer_set_period(rt, 20);
#endif

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  // read the touch chip every 10 ms (default: once per 30 ms refresh) so taps and fast typing register
  if (lv_timer_t* rt = lv_indev_get_read_timer(indev)) lv_timer_set_period(rt, 10);

  lastTouchMs = millis();
  Serial.printf("[boot] display ready, free heap %u, PSRAM %u\n", (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getFreePsram());
  return true;
}
