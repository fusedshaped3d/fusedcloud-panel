// Bambu Touch Panel - direct mode: up to 4 printers, no hub needed.
#include <Arduino.h>
#include <WiFi.h>
#include <lvgl.h>

#include "display_touch.h"
#include "platform.h"
#include "thumbnail.h"
#include "file_service.h"
#include "net/cloud_relay.h"
#include "printers.h"
#include "settings.h"
#include "ui.h"
namespace ui { void toast(const char* text, lv_color_t color); }

#include <esp_system.h>
#include <esp_ota_ops.h>
#include <esp_heap_caps.h>
#include <string>
#if __has_include(<esp_core_dump.h>)
#include <esp_core_dump.h>
#endif
#include <esp_chip_info.h>

void discoveryLoop();

// ---------------------------------------------------------------- boot report
// Survives a crash / watchdog / brownout reset (not a power cut): which start-up step was running.
RTC_NOINIT_ATTR static uint32_t rtcMagic, rtcCrashes, rtcStage, rtcMinInternal, rtcHung;
static uint32_t prevHung = 0;
// Hang watch: the UI task beats; if it stops for 20 s (stuck at the logo, a blocking call, a deadlock) the
// panel restarts by itself and the report says where it hung - instead of a frozen screen.
static volatile uint32_t lastBeat = 0;
static volatile bool watchOff = false;
static inline void beat() { lastBeat = millis(); }
void otaBeat() { beat(); }   // long uploads from a computer run inside loop()
static void hangWatch(void*) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (!watchOff && lastBeat && millis() - lastBeat > 20000) {
      rtcHung = 1;
      Serial.printf("[watch] UI task stuck for 20 s at step %u - restarting\n", (unsigned)rtcStage);
      Serial.flush();
      abort();
    }
  }
}
static uint32_t prevMinInternal = 0;
static uint32_t prevStage = 0;
static esp_reset_reason_t bootReason;
static const char* kStages[] = {"-", "settings", "display", "splash", "wifi", "time / ota", "printers", "ui", "running",
                                "ui: activity", "ui: build pages", "ui: printer files", "ui: refresh", "ui: launcher",
                                "ui: splash"};
static constexpr uint32_t kStageCount = sizeof(kStages) / sizeof(kStages[0]);
// The UI builds deep object trees and std::function callbacks: Arduino's default 8 KB loop stack overflows
// (panic while building the UI). 32 KB, in internal RAM.
SET_LOOP_TASK_STACK_SIZE(32 * 1024);

static void stage(uint32_t n);
void bootStep(int n) { stage((uint32_t)n); }   // finer steps from the UI (platform.h)

static const char* reasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "POWER DIP (brownout)";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_EXT: return "reset button";
    default: return "other";
  }
}
// Where the last crash happened (core dump in flash, if the framework keeps one): task, PC and backtrace.
// The addresses map to source lines with the release's firmware .elf (xtensa-esp32s3-elf-addr2line).
static std::string crashSummary() {
#if defined(CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH) && defined(CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF)
  static std::string cached;
  static bool done = false;
  if (done) return cached;
  done = true;
  if (esp_core_dump_image_check() != ESP_OK) return cached;
  esp_core_dump_summary_t* sm = (esp_core_dump_summary_t*)malloc(sizeof(esp_core_dump_summary_t));
  if (!sm) return cached;
  if (esp_core_dump_get_summary(sm) == ESP_OK) {
    char b[160];
    int n = snprintf(b, sizeof b, "%s PC %08lx BT", sm->exc_task, (unsigned long)sm->exc_pc);
    for (uint32_t i = 0; i < sm->exc_bt_info.depth && i < 5 && n < (int)sizeof b - 10; i++)
      n += snprintf(b + n, sizeof b - n, " %08lx", (unsigned long)sm->exc_bt_info.bt[i]);
    cached = b;
    Serial.printf("[boot] last crash: %s\n", b);
  }
  free(sm);
  esp_core_dump_image_erase();   // shown once; the next crash writes a new one
#endif
  return cached;
}

static bool isCrash(esp_reset_reason_t r) {
  return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT || r == ESP_RST_BROWNOUT;
}
static void stage(uint32_t n) {
  beat();
  if (n >= kStageCount) n = 0;
  rtcStage = n;
  rtcMinInternal = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  Serial.printf("[boot] step %u: %s  (internal free %u, low %u, largest %u; PSRAM %u)\n", (unsigned)n, kStages[n],
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)rtcMinInternal,
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)ESP.getFreePsram());
}
static void bootReport(int firstLine, bool full) {
  char b[120];
  snprintf(b, sizeof b, "Last restart: %s", prevHung ? "FROZE (no response for 20 s)" : reasonText(bootReason));
  diagLine(firstLine, b, isCrash(bootReason) ? 0xF800 : 0xFFFF);
  if (isCrash(bootReason)) {
    snprintf(b, sizeof b, prevHung ? "It hung during: %s  (%u times in a row)" : "It stopped during: %s  (%u times in a row)", kStages[prevStage < kStageCount ? prevStage : 0],
             (unsigned)rtcCrashes);
    diagLine(firstLine + 1, b, 0xFFE0);
  }
  if (!full) return;
  std::string cd = crashSummary();
  if (!cd.empty()) diagLine(firstLine + 4, cd.c_str(), 0xFD20);
  snprintf(b, sizeof b, "Flash %u MB   PSRAM %u MB (%s)   chip rev %d", (unsigned)(ESP.getFlashChipSize() >> 20),
           (unsigned)(ESP.getPsramSize() >> 20), psramFound() ? "ok" : "MISSING", (int)ESP.getChipRevision());
  diagLine(firstLine + 2, b);
  snprintf(b, sizeof b, "Free RAM %u KB   free PSRAM %u KB   lowest %u KB",
           (unsigned)(ESP.getFreeHeap() >> 10), (unsigned)(ESP.getFreePsram() >> 10), (unsigned)(prevMinInternal >> 10));
  diagLine(firstLine + 3, b);
}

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

#ifdef DISPLAY_TEST
// ---------------------------------------------------------------- hardware test (env waveshare_7in_test)
void setup() {
  Serial.begin(115200);
  bootReason = esp_reset_reason();
  bool ok = displayTouchBegin();
  Serial.printf("[test] display %s\n", ok ? "ok" : "FAILED");
  if (!ok) {
    for (;;) {   // no picture: report on serial every few seconds and blink the error code
      Serial.printf("[test] DISPLAY FAILED, code %d (1 = no PSRAM, 2 = RGB panel, 3 = memory). Flash %u MB, PSRAM %u MB, "
                    "reset: %s\n", displayError(), (unsigned)(ESP.getFlashChipSize() >> 20),
                    (unsigned)(ESP.getPsramSize() >> 20), reasonText(bootReason));
      blinkError(displayError());
    }
  }
  diagClear();
  const uint16_t bars[] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0x07FF, 0xF81F, 0xFFFF, 0x8410};
  for (int i = 0; i < 8; i++) diagRect(i * 100, 300, 100, 180, bars[i]);
  diagLine(0, "FusedCloud panel - hardware test", 0x07FF, 3);
  diagLine(2, "Colour bars below: red green blue yellow cyan magenta white grey");
  bootReport(3, true);
  diagLine(7, "Touch the screen: a dot follows your finger", 0xFFE0);
  setBacklight(100);
}
void loop() {
  int x, y;
  if (touchPoint(x, y)) {
    diagRect(x - 6, y - 6, 12, 12, 0xFFFF);
    char b[48];
    snprintf(b, sizeof b, "touch x=%d y=%d", x, y);
    diagLine(8, b, 0x07E0);
    Serial.println(b);
  }
  delay(15);
}
#else
void setup() {
  Serial.begin(115200);
  bootReason = esp_reset_reason();
  if (rtcMagic != 0xF05EDC10) { rtcMagic = 0xF05EDC10; rtcCrashes = 0; rtcStage = 0; }
  prevStage = rtcStage;
  prevHung = rtcHung;
  rtcHung = 0;
  beat();
  prevMinInternal = rtcMinInternal;
  // Internal RAM (~300 KB) is what Wi-Fi, timers and task stacks need. ESP32 Arduino puts every allocation
  // up to 4 KB there - so thousands of small LVGL objects filled it and Wi-Fi crashed (esp_timer_create /
  // os_timer_setfn: ESP_ERR_NO_MEM). Send allocations to the 8 MB PSRAM first instead;
  // drivers that need internal RAM ask for it explicitly and still get it.
  // 0: every ordinary allocation tries PSRAM first. Internal RAM is left to what explicitly asks for it
  // (Wi-Fi driver, timers, task stacks, draw buffers). With 32 it still ran down to 9 KB and Wi-Fi
  // connect / the phone setup page crashed.
  if (psramFound()) heap_caps_malloc_extmem_enable(0);
  // Watchdog on the UI task: if start-up or the main loop hangs for 20 s (e.g. stuck at the logo), the
  // panel restarts by itself and the crash report shows the step and where it hung (task watchdog).
  xTaskCreatePinnedToCore(hangWatch, "hangwatch", 3072, nullptr, configMAX_PRIORITIES - 2, nullptr, 0);
  rtcCrashes = isCrash(bootReason) ? rtcCrashes + 1 : 0;
  Serial.printf("\n[boot] FusedCloud panel %s, reset: %s, previous step: %s, crashes in a row: %u\n",
                kPanelFirmwareVersion, reasonText(bootReason), kStages[prevStage < kStageCount ? prevStage : 0], (unsigned)rtcCrashes);
  stage(1);
  settingsLoad();

  stage(2);
  if (!displayTouchBegin()) {
    // Never carry on without a display: LVGL would crash and the board would reboot-loop.
    // Stay alive with the serial message so the cause can be read and OTA/USB re-flash still works.
    for (;;) {
      Serial.printf("Display init failed, code %d (1 = no PSRAM, 2 = RGB panel, 3 = memory)\n", displayError());
      blinkError(displayError());
    }
  }
  setBacklight(settings().brightness < 20 ? 80 : settings().brightness);

  if (rtcCrashes >= 3) {
    // Safe mode: it keeps crashing at start-up. Show why on the screen instead of blinking, and start nothing
    // else. USB flashing still works; a power cycle (or the reset button) tries a normal start again.
    diagClear();
    diagLine(0, "FusedCloud panel - SAFE MODE", 0xF800, 3);
    diagLine(1, "The panel restarted several times while starting up.");
    bootReport(2, true);
    diagLine(7, isCrash(bootReason) && bootReason == ESP_RST_BROWNOUT
                    ? "Power dip: use a 5 V 2 A supply and a short data cable."
                    : "Send a photo of this screen. Press RESET to try again.", 0xFFE0);
    diagLine(8, "Serial log: 115200 baud on the UART1 USB-C port.", 0x8410);
    rtcCrashes = 0;   // the next reset is a normal attempt
    watchOff = true;
    // The other app slot still holds the version from before the last update: offer to go back to it.
    const esp_partition_t* run = esp_ota_get_running_partition();
    const esp_partition_t* other = run ? esp_ota_get_next_update_partition(run) : nullptr;
    esp_app_desc_t od;
    bool canBack = other && esp_ota_get_partition_description(other, &od) == ESP_OK;   // empty after a USB flash
    if (canBack) diagLine(10, "Tap the screen to go back to the previous version", 0x07E0, 3);
    for (;;) {
      int x, y;
      if (canBack && touchPoint(x, y)) {
        diagLine(12, "Switching back... restarting", 0x07E0);
        if (esp_ota_set_boot_partition(other) == ESP_OK) {
          delay(800);
          ESP.restart();
        }
        diagLine(12, "Could not switch back", 0xF800);
      }
      delay(30);
    }
  }
  if (isCrash(bootReason)) {   // show what happened for a moment
    diagClear();
    bootReport(0, true);
    for (int i = 0; i < 25; i++) { delay(100); beat(); }
  }

  stage(3);
  uiSplash();   // FusedCloud start-up animation while Wi-Fi connects
  // Saved network in range -> connected in a few seconds. Otherwise the panel
  // starts anyway and its first screen is the on-screen Wi-Fi setup.
  stage(4);
  if (bootReason == ESP_RST_BROWNOUT) {   // last start died of a power dip: Wi-Fi at lower power (less current)
    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(WIFI_POWER_11dBm);
  }
  wifiBootConnect(8000, [] { lv_timer_handler(); beat(); });   // keeps the animation running; the UI retries Wi-Fi itself
  stage(5);
  timeSyncBegin(settings().tzOffsetMin);   // SNTP syncs whenever Wi-Fi comes up
  otaBegin();
  cloudRelayBegin();
  stage(6);
  printers().begin();
  stage(7);
  lv_obj_clean(lv_screen_active());
  uiBegin();
  if (!touchFound()) ui::toast(LV_SYMBOL_WARNING "  Touch controller (GT911) not found - check the touch ribbon cable", lv_color_hex(0xE5484D));
  stage(8);
}

void loop() {
  beat();
  static uint32_t memLog = 0;
  if (millis() - memLog > 30000) {   // memory on the serial log every 30 s (find leaks / low memory)
    memLog = millis();
    Serial.printf("[mem] internal free %u (lowest %u, largest block %u), PSRAM free %u\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)ESP.getFreePsram());
  }
  static bool settled = false;
  if (!settled && millis() > 60000) {   // a minute without a crash: forget earlier crashes
    settled = true;
    rtcCrashes = 0;
  }
  printers().loop();
  wifiLoop();
  otaLoop();
  cloudRelayLoop();
  discoveryLoop();
  if (printers().hasAny()) thumbnailLoop(activePrinter().state().file);
  beepLoop();
  lv_timer_handler();

  // screen sleep (clock / off, touch to wake) is handled by the UI: ui/ui_sleep.cpp

  if (uiPortalRequested()) {
    showMessage("Setup portal open\n\nJoin Wi-Fi \"FusedCloud-XXXX\" on your phone.");
    watchOff = true;   // the phone portal waits for the user
    wifiSetup(true);
    delay(300);
    ESP.restart();
  }
  delay(2);   // short: the touch is read from lv_timer_handler()
}
#endif  // DISPLAY_TEST
