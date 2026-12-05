// Bambu Touch Panel - direct mode: up to 4 printers, no hub needed.
#include <Arduino.h>
#include <WiFi.h>
#include <lvgl.h>

#include "display_touch.h"
#include "platform.h"
#include "thumbnail.h"
#include "file_service.h"
#include "printers.h"
#include "settings.h"
#include "ui.h"

void discoveryLoop();

static void showMessage(const char* text) {
  lv_obj_clean(lv_screen_active());
  lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x111418), 0);
  lv_obj_t* l = lv_label_create(lv_screen_active());
  lv_label_set_text(l, text);
  lv_obj_set_style_text_color(l, lv_color_white(), 0);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(l);
  lv_timer_handler();
}

void setup() {
  Serial.begin(115200);
  settingsLoad();

  if (!displayTouchBegin()) {
    // Never carry on without a display: LVGL would crash and the board would reboot-loop.
    // Stay alive with the serial message so the cause can be read and OTA/USB re-flash still works.
    for (;;) {
      Serial.println("Display init failed - check board_pins.h and the PSRAM setting (qio_opi, 8 MB OPI)");
      delay(3000);
    }
  }
  setBacklight(settings().brightness);

  uiSplash();   // FusedCloud start-up animation while Wi-Fi connects
  // Saved network in range -> connected in a few seconds. Otherwise the panel
  // starts anyway and its first screen is the on-screen Wi-Fi setup.
  wifiBootConnect(5000, [] { lv_timer_handler(); });   // keeps the animation running; the UI retries Wi-Fi itself
  timeSyncBegin(settings().tzOffsetMin);   // SNTP syncs whenever Wi-Fi comes up
  otaBegin();
  printers().begin();
  lv_obj_clean(lv_screen_active());
  uiBegin();
}

void loop() {
  printers().loop();
  wifiLoop();
  otaLoop();
  discoveryLoop();
  if (printers().hasAny()) thumbnailLoop(activePrinter().state().file);
  beepLoop();
  lv_timer_handler();

  // screen sleep (clock / off, touch to wake) is handled by the UI: ui/ui_sleep.cpp

  if (uiPortalRequested()) {
    showMessage("Setup portal open\n\nJoin Wi-Fi \"BambuPanel-XXXX\" on your phone.");
    wifiSetup(true);
    ESP.restart();
  }
  delay(5);
}
