#include "display_touch.h"

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <TAMC_GT911.h>
#include <Wire.h>
#include <lvgl.h>

#include "board_pins.h"

namespace {

Arduino_ESP32RGBPanel* rgbpanel = new Arduino_ESP32RGBPanel(
    PIN_DE, PIN_VSYNC, PIN_HSYNC, PIN_PCLK,
    PIN_R0, PIN_R1, PIN_R2, PIN_R3, PIN_R4,
    PIN_G0, PIN_G1, PIN_G2, PIN_G3, PIN_G4, PIN_G5,
    PIN_B0, PIN_B1, PIN_B2, PIN_B3, PIN_B4,
    0 /* hsync_polarity */, HSYNC_FRONT, HSYNC_PULSE, HSYNC_BACK,
    0 /* vsync_polarity */, VSYNC_FRONT, VSYNC_PULSE, VSYNC_BACK,
    1 /* pclk_active_neg */, PCLK_HZ);

Arduino_RGB_Display* gfx = new Arduino_RGB_Display(SCREEN_W, SCREEN_H, rgbpanel, 0, true);
TAMC_GT911 touch(PIN_TOUCH_SDA, PIN_TOUCH_SCL, PIN_TOUCH_INT, PIN_TOUCH_RST, SCREEN_W, SCREEN_H);

uint32_t lastTouchMs = 0;

#if HAS_CH422G
// CH422G I/O expander (Waveshare 7"): write 0x01 to 0x24 = outputs enabled,
// then the output byte to 0x38. Bit n = EXIO n.
uint8_t exio = 0;
void ch422gWrite() {
  Wire.beginTransmission(0x24);
  Wire.write(0x01);
  Wire.endTransmission();
  Wire.beginTransmission(0x38);
  Wire.write(exio);
  Wire.endTransmission();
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
  touch.read();
  if (touch.isTouched && touch.touches > 0) {
    data->point.x = touch.points[0].x;
    data->point.y = touch.points[0].y;
    data->state = LV_INDEV_STATE_PRESSED;
    lastTouchMs = millis();
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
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
  ledcWrite(0, map(percent > 100 ? 100 : percent, 0, 100, 0, 255));
#endif
}

uint32_t msSinceLastTouch() { return millis() - lastTouchMs; }

bool displayTouchBegin() {
#if HAS_CH422G
  // reset the LCD and the touch controller through the expander; INT low during
  // the touch reset selects GT911 address 0x5D
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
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
#endif
  if (!gfx->begin()) return false;
  gfx->fillScreen(0x0000);

#if !HAS_CH422G
  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_BACKLIGHT, 0);
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
#endif
  setBacklight(80);

  touch.begin(GT911_ADDR1);
  // Some batches report touch mirrored; change if taps land in the wrong place.
  touch.setRotation(TOUCH_ROTATION);

  lv_init();
  lv_tick_set_cb(tickCb);

  lv_display_t* disp = lv_display_create(SCREEN_W, SCREEN_H);
  const size_t bufPixels = SCREEN_W * 60;  // 60-line partial buffers
  const size_t bufBytes = bufPixels * sizeof(uint16_t);
  void* buf1 = heap_caps_malloc(bufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  void* buf2 = heap_caps_malloc(bufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf1 || !buf2) return false;
  lv_display_set_buffers(disp, buf1, buf2, bufBytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flushCb);

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);

  lastTouchMs = millis();
  return true;
}
