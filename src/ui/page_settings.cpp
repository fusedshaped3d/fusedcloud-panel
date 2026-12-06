// Settings: Display | Connection | System
#include <cstdio>
#include <vector>

#include "board_pins.h"
#include "platform.h"
#include "settings.h"
#include "ui.h"
#include "ui_internal.h"

namespace ui {
namespace {

constexpr int kSecs = 6;
lv_obj_t* secs[kSecs];
lv_obj_t *pinState, *btnSetPin, *btnRemovePin, *btnLockNow, *swLockDim;
int section = 0;
lv_obj_t *briSlider, *briValue, *sleepSeg, *tzLabel, *connInfo, *sysInfo;
const uint16_t kSleepSec[] = {60, 120, 300, 600, 0};

std::string tzText(int m) {
  char b[24];
  int a = m < 0 ? -m : m;
  snprintf(b, sizeof b, "UTC%c%d:%02d", m < 0 ? '-' : '+', a / 60, a % 60);
  return b;
}

void buildDisplay(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);

  label(c, "Brightness", &lv_font_montserrat_16, cText());
#if HAS_CH422G
  briSlider = nullptr;
  briValue = label(c, "On  (Waveshare 7\" backlight hardware is On/Off only - no PWM dimming)", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(briValue, kContentW - 40);
  lv_label_set_long_mode(briValue, LV_LABEL_LONG_WRAP);
  lv_obj_align(briValue, LV_ALIGN_TOP_LEFT, 0, 34);
#else
  briSlider = lv_slider_create(c);
  lv_obj_set_size(briSlider, 440, 14);
  lv_slider_set_range(briSlider, 10, 100);
  lv_slider_set_value(briSlider, settings().brightness, LV_ANIM_OFF);
  lv_obj_align(briSlider, LV_ALIGN_TOP_LEFT, 8, 44);
  briValue = label(c, "", &lv_font_montserrat_20, cText());
  lv_obj_align(briValue, LV_ALIGN_TOP_RIGHT, 0, 34);
  lv_label_set_text_fmt(briValue, "%d%%", settings().brightness);
  onEvent(briSlider, LV_EVENT_VALUE_CHANGED, [](lv_event_t*) {
    int v = lv_slider_get_value(briSlider);
    lv_label_set_text_fmt(briValue, "%d%%", v);
    setBacklightPct(v);
  });
  onEvent(briSlider, LV_EVENT_RELEASED, [](lv_event_t*) {
    settings().brightness = lv_slider_get_value(briSlider);
    settingsSave();
  });
#endif

  lv_obj_t* sl = label(c, "Sleep after", &lv_font_montserrat_16, cText());
  lv_obj_align(sl, LV_ALIGN_TOP_LEFT, 0, 90);
  static const char* map[] = {"1 min", "2 min", "5 min", "10 min", "Never", ""};
  sleepSeg = segmented(c, map, kContentW - 28, 52);
  lv_obj_align(sleepSeg, LV_ALIGN_TOP_LEFT, 0, 120);
  for (int i = 0; i < 5; i++)
    if (kSleepSec[i] == settings().dimAfterSec) lv_buttonmatrix_set_button_ctrl(sleepSeg, i, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(sleepSeg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    uint32_t i = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    if (i < 5) {
      settings().dimAfterSec = kSleepSec[i];
      settingsSave();
      toast("Saved", cGreen());
    }
  });

  lv_obj_t* tl = label(c, "Time zone (for clock and finish time)", &lv_font_montserrat_16, cText());
  lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 0, 196);
  lv_obj_t* minus = button(c, LV_SYMBOL_MINUS, cCard2(), 64, 52);
  lv_obj_align(minus, LV_ALIGN_TOP_LEFT, 0, 226);
  tzLabel = label(c, tzText(settings().tzOffsetMin).c_str(), &lv_font_montserrat_20, cText());
  lv_obj_set_width(tzLabel, 140);
  lv_obj_set_style_text_align(tzLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(tzLabel, LV_ALIGN_TOP_LEFT, 72, 240);
  lv_obj_t* plus = button(c, LV_SYMBOL_PLUS, cCard2(), 64, 52);
  lv_obj_align(plus, LV_ALIGN_TOP_LEFT, 220, 226);
  auto change = [](int d) {
    int v = settings().tzOffsetMin + d;
    if (v < -720 || v > 840) return;
    settings().tzOffsetMin = v;
    settingsSave();
    timeSyncBegin(v);
    lv_label_set_text(tzLabel, tzText(v).c_str());
  };
  onClick(minus, [change] { change(-30); });
  onClick(plus, [change] { change(30); });
}


// ---------------------------------------------------------------- theme
void buildTheme(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  label(c, "Theme", &lv_font_montserrat_16, cText());
  lv_obj_t* row = box(c, kContentW - 28, 132);
  lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, 28);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(row, 8, 0);
  for (int i = 0; i < kThemeCount; i++) {
    const ThemeDef& t = kThemes[i];
    bool on = settings().theme == i;
    lv_obj_t* tile = lv_obj_create(row);
    lv_obj_set_size(tile, 120, 128);
    lv_obj_set_style_bg_color(tile, lv_color_hex(t.bg), 0);
    lv_obj_set_style_radius(tile, 14, 0);
    lv_obj_set_style_border_width(tile, on ? 3 : 1, 0);
    lv_obj_set_style_border_color(tile, on ? cBlue() : lv_color_hex(t.card2), 0);
    lv_obj_set_style_pad_all(tile, 8, 0);
    lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
    pressFeedback(tile);
    // mini preview: a card with a title line, a muted line and an accent pill
    lv_obj_t* cd = lv_obj_create(tile);
    lv_obj_set_size(cd, 100, 64);
    lv_obj_set_style_bg_color(cd, lv_color_hex(t.card), 0);
    lv_obj_set_style_border_width(cd, 0, 0);
    lv_obj_set_style_radius(cd, 8, 0);
    lv_obj_remove_flag(cd, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_t* l1 = lv_obj_create(cd);
    lv_obj_set_size(l1, 60, 8);
    lv_obj_set_style_bg_color(l1, lv_color_hex(t.text), 0);
    lv_obj_set_style_border_width(l1, 0, 0);
    lv_obj_align(l1, LV_ALIGN_TOP_LEFT, -6, -6);
    lv_obj_t* l2 = lv_obj_create(cd);
    lv_obj_set_size(l2, 44, 6);
    lv_obj_set_style_bg_color(l2, lv_color_hex(t.muted), 0);
    lv_obj_set_style_border_width(l2, 0, 0);
    lv_obj_align(l2, LV_ALIGN_TOP_LEFT, -6, 8);
    lv_obj_t* pill = lv_obj_create(cd);
    lv_obj_set_size(pill, 40, 14);
    lv_obj_set_style_radius(pill, 7, 0);
    lv_obj_set_style_bg_color(pill, cBlue(), 0);
    lv_obj_set_style_border_width(pill, 0, 0);
    lv_obj_align(pill, LV_ALIGN_BOTTOM_RIGHT, 6, 6);
    for (lv_obj_t* o : {l1, l2, pill}) lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_t* n = label(tile, t.name, &lv_font_montserrat_14, lv_color_hex(t.text));
    lv_obj_align(n, LV_ALIGN_BOTTOM_MID, 0, 0);
    onClick(tile, [i] { applyTheme(i, -1); });
  }
  lv_obj_t* al = label(c, "Accent colour", &lv_font_montserrat_16, cText());
  lv_obj_align(al, LV_ALIGN_TOP_LEFT, 0, 172);
  lv_obj_t* arow = box(c, kContentW - 28, 64);
  lv_obj_align(arow, LV_ALIGN_TOP_LEFT, 0, 200);
  lv_obj_set_flex_flow(arow, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(arow, 14, 0);
  for (int i = 0; i < kAccentCount; i++) {
    bool on = settings().accent == i;
    lv_obj_t* dot = lv_obj_create(arow);
    lv_obj_set_size(dot, 56, 56);
    lv_obj_set_style_radius(dot, 28, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(kAccents[i].color), 0);
    lv_obj_set_style_border_width(dot, on ? 4 : 0, 0);
    lv_obj_set_style_border_color(dot, cText(), 0);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
    pressFeedback(dot);
    if (on) {
      lv_obj_t* ok = label(dot, LV_SYMBOL_OK, &lv_font_montserrat_20, lv_color_white());
      lv_obj_center(ok);
    }
    onClick(dot, [i] { applyTheme(-1, i); });
  }
  lv_obj_t* accName = label(c, kAccents[settings().accent % kAccentCount].name, &lv_font_montserrat_14, cMuted());
  lv_obj_align(accName, LV_ALIGN_TOP_LEFT, 150, 172);
  lv_obj_t* mrow = box(c, 330, 62);
  lv_obj_align(mrow, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t* mn = label(mrow, "Animations", &lv_font_montserrat_16, cText());
  lv_obj_align(mn, LV_ALIGN_TOP_LEFT, 0, 6);
  lv_obj_t* mh = label(mrow, "Off = calmer screen, less work for the chip", &lv_font_montserrat_14, cMuted());
  lv_obj_align(mh, LV_ALIGN_BOTTOM_LEFT, 0, -8);
  lv_obj_t* sw = lv_switch_create(c);
  lv_obj_set_size(sw, 68, 36);
  lv_obj_align(sw, LV_ALIGN_BOTTOM_LEFT, 360, -14);
  if (settings().motion) lv_obj_add_state(sw, LV_STATE_CHECKED);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw](lv_event_t*) {
    settings().motion = lv_obj_has_state(sw, LV_STATE_CHECKED);
    applyTheme(-1, -1);
  });
}

// ---------------------------------------------------------------- Wi-Fi
lv_obj_t *wifiList, *wifiNow, *wifiScanBtn, *wifiSpin;
std::vector<WifiNet> wifiNets;
bool wifiScanning = false, wifiWasConnecting = false;
std::string wifiTarget;

void wifiPasswordDialog(const std::string& ssid, bool secure);

void wifiStartScan() {
  wifiScanStart();
  wifiScanning = true;
  setVisible(wifiSpin, true);
}

void wifiFillList() {
  lv_obj_clean(wifiList);
  std::string cur = wifiSsid();
  for (const WifiNet& n : wifiNets) {
    lv_obj_t* r = lv_obj_create(wifiList);
    lv_obj_set_size(r, lv_pct(100), 54);
    lv_obj_set_style_bg_color(r, n.ssid == cur ? cCard2() : cCard(), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_radius(r, 10, 0);
    lv_obj_set_style_pad_hor(r, 12, 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    pressFeedback(r);
    // signal bars
    int bars = n.rssi > -55 ? 4 : n.rssi > -67 ? 3 : n.rssi > -77 ? 2 : 1;
    for (int k = 0; k < 4; k++) {
      lv_obj_t* b = lv_obj_create(r);
      lv_obj_set_size(b, 5, 6 + k * 5);
      lv_obj_set_style_radius(b, 2, 0);
      lv_obj_set_style_border_width(b, 0, 0);
      lv_obj_set_style_bg_color(b, k < bars ? (n.ssid == cur ? cGreen() : cText()) : lv_color_hex(0x3a3f46), 0);
      lv_obj_align(b, LV_ALIGN_LEFT_MID, k * 8, 10 - (6 + k * 5) / 2);
      lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_t* l = label(r, n.ssid.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_set_width(l, 240);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 44, 0);
    std::string right = std::string(n.ssid == cur ? "Connected  " : "") + (n.secure ? "secured" : "open");
    lv_obj_t* rr = label(r, right.c_str(), &lv_font_montserrat_14, n.ssid == cur ? cGreen() : cMuted());
    lv_obj_align(rr, LV_ALIGN_RIGHT_MID, 0, 0);
    std::string ss = n.ssid;
    bool sec = n.secure;
    onClick(r, [ss, sec] { wifiPasswordDialog(ss, sec); });
  }
  if (wifiNets.empty()) label(wifiList, "Tap Scan to look for networks.", &lv_font_montserrat_14, cMuted());
}

void wifiPasswordDialog(const std::string& ssid, bool secure) {
  if (!secure) {
    wifiTarget = ssid;
    wifiConnectTo(ssid, "");
    wifiWasConnecting = true;
    return;
  }
  lv_obj_t* bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(bg, 800, 480);
  lv_obj_set_style_bg_color(bg, cBg(), 0);
  lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(bg, 0, 0);
  lv_obj_set_style_radius(bg, 0, 0);
  lv_obj_remove_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
  std::string t = "Password for \"" + ssid + "\"";
  lv_obj_t* tl = label(bg, t.c_str(), &lv_font_montserrat_16, cText());
  lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 10, 10);
  lv_obj_t* ta = lv_textarea_create(bg);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_password_mode(ta, false);   // shown while typing (eye button hides it)
  lv_obj_set_size(ta, 500, 48);
  lv_obj_align(ta, LV_ALIGN_TOP_LEFT, 10, 40);
  lv_obj_t* show = button(bg, LV_SYMBOL_EYE_OPEN, cCard2(), 56, 48);
  lv_obj_align(show, LV_ALIGN_TOP_LEFT, 520, 40);
  onClick(show, [ta, show] {
    bool hide = !lv_textarea_get_password_mode(ta);
    lv_textarea_set_password_mode(ta, hide);
    lv_label_set_text(lv_obj_get_child(show, 0), hide ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
  });
  lv_obj_t* ok = button(bg, "Connect", cBlue(), 100, 48);
  lv_obj_align(ok, LV_ALIGN_TOP_RIGHT, -10, 40);
  lv_obj_t* cancel = button(bg, "Cancel", cCard2(), 96, 48);
  lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, -118, 40);
  lv_obj_t* kb = keyboard(bg);
  lv_obj_set_size(kb, 800, 330);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(kb, ta);
  std::string ss = ssid;
  onClick(ok, [bg, ta, ss] {
    std::string pw = lv_textarea_get_text(ta);
    if (pw.size() < 8) {
      toast("Wi-Fi passwords have at least 8 characters", cAmber());
      return;
    }
    wifiTarget = ss;
    wifiConnectTo(ss, pw);
    wifiWasConnecting = true;
    lv_obj_delete_async(bg);
  });
  onClick(cancel, [bg] { lv_obj_delete_async(bg); });
}

void buildWifi(lv_obj_t* sec) {
  lv_obj_t* a = card(sec, 400, kContentH - 60);
  label(a, "Networks", &lv_font_montserrat_16, cText());
  wifiSpin = lv_spinner_create(a);
  lv_obj_set_size(wifiSpin, 22, 22);
  lv_obj_set_style_arc_width(wifiSpin, 3, 0);
  lv_obj_set_style_arc_width(wifiSpin, 3, LV_PART_INDICATOR);
  lv_obj_align(wifiSpin, LV_ALIGN_TOP_LEFT, 96, 0);
  setVisible(wifiSpin, false);
  wifiScanBtn = button(a, LV_SYMBOL_REFRESH "  Scan", cCard2(), 110, 38, &lv_font_montserrat_14);
  lv_obj_align(wifiScanBtn, LV_ALIGN_TOP_RIGHT, 0, -6);
  onClick(wifiScanBtn, [] { wifiStartScan(); });
  wifiList = box(a, 372, kContentH - 60 - 28 - 44);
  lv_obj_align(wifiList, LV_ALIGN_TOP_LEFT, 0, 40);
  lv_obj_set_flex_flow(wifiList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(wifiList, 6, 0);
  lv_obj_add_flag(wifiList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(wifiList, LV_DIR_VER);
  wifiFillList();

  lv_obj_t* b = card(sec, kContentW - 412, kContentH - 60);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(b, "This panel", &lv_font_montserrat_16, cText());
  wifiNow = label(b, "", &lv_font_montserrat_14, cText());
  lv_obj_set_width(wifiNow, kContentW - 440);
  lv_label_set_long_mode(wifiNow, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(wifiNow, 6, 0);
  lv_obj_align(wifiNow, LV_ALIGN_TOP_LEFT, 0, 30);
  lv_obj_t* n = label(b, "The printers must be on the same network as the panel (LAN mode). Changing Wi-Fi reconnects them.",
                      &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(n, kContentW - 440);
  lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
  lv_obj_align(n, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void refreshWifi() {
  if (wifiScanning) {
    std::vector<WifiNet> r;
    if (wifiScanResult(r)) {
      wifiScanning = false;
      wifiNets = r;
      setVisible(wifiSpin, false);
      wifiFillList();
    }
  }
  WifiState ws = wifiState();
  if (wifiWasConnecting && ws == WifiState::Connected) {
    wifiWasConnecting = false;
    toast(("Connected to " + wifiSsid()).c_str(), cGreen());
    wifiFillList();
  } else if (wifiWasConnecting && ws == WifiState::Failed) {
    wifiWasConnecting = false;
    toast("Couldn't connect - check the password", cRed());
    wifiFillList();
  }
  int rssi = wifiRssi();
  const char* q = rssi > -55 ? "excellent" : rssi > -67 ? "good" : rssi > -77 ? "fair" : "weak";
  std::string t;
  if (ws == WifiState::Connecting || wifiWasConnecting) t = "Connecting to " + wifiTarget + "...";
  else if (ws == WifiState::Connected)
    t = "Network: " + wifiSsid() + "\nSignal: " + std::to_string(rssi) + " dBm (" + q + ")\nPanel IP: " + panelIp();
  else t = "Not connected. Pick a network.";
  lv_label_set_text(wifiNow, t.c_str());
}

void buildConnection(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  connInfo = label(c, "", &lv_font_montserrat_16, cText());
  lv_obj_set_style_text_line_space(connInfo, 8, 0);
  lv_obj_t* pm = button(c, LV_SYMBOL_LIST "  Printers", cBlue(), 300, 60);
  lv_obj_align(pm, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(pm, [] { launcherShow(-1); });
  lv_obj_t* b = button(c, LV_SYMBOL_WIFI "  Wi-Fi / hub setup", cCard2(), 300, 60);
  lv_obj_align(b, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(b, [] {
    confirm("Open setup portal?",
            "The panel disconnects and opens Wi-Fi \"BambuPanel-XXXX\". Join it with your phone to change Wi-Fi "
            "or the hub address. Printers are managed on the panel.",
            "Open portal", cBlue(), [] { requestPortal(); });
  });
}

void refreshConnection() {
  int rssi = wifiRssi();
  std::string t = "Printers on this panel: " + std::to_string(printers().count()) + " of 4" +
                  "\nShowing: " + printers().active().cfg.name + " (" + prof->model + ")" +
                  "\nPrinter IP: " + printers().active().cfg.host +
                  "\nSerial: " + printers().active().cfg.serial +
                  "\nLink: " + (online() ? "online" : activePrinter().status() == LinkStatus::AuthFailed ? "refused (access code?)" : "offline") +
                  "\nPanel IP: " + panelIp() + "   Wi-Fi " + std::to_string(rssi) + " dBm" +
                  "\nHub: " + (settings().hubUrl.isEmpty() ? std::string("not set (optional, Phase 3)") : std::string(settings().hubUrl.c_str()));
  lv_label_set_text(connInfo, t.c_str());
}

lv_obj_t* settingSwitch(lv_obj_t* parent, const char* name, const char* hint, bool initial, std::function<void(bool)> onChange) {
  lv_obj_t* row = box(parent, 290, 62);
  lv_obj_t* n = label(row, name, &lv_font_montserrat_16, cText());
  lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 6);
  lv_obj_t* h = label(row, hint, &lv_font_montserrat_14, cMuted());
  lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 0, -8);
  lv_obj_t* sw = lv_switch_create(row);
  lv_obj_set_size(sw, 68, 36);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
  if (initial) lv_obj_add_state(sw, LV_STATE_CHECKED);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw, onChange](lv_event_t*) { onChange(lv_obj_has_state(sw, LV_STATE_CHECKED)); });
  return sw;
}

void buildAlerts(lv_obj_t* sec) {
  lv_obj_t* a = card(sec, (kContentW - 12) / 2, kContentH - 60);
  label(a, "Alerts", &lv_font_montserrat_20, cText());
  lv_obj_t* list = box(a, (kContentW - 12) / 2 - 28, 140);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 34);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  settingSwitch(list, "Sound", "Beeps (needs a buzzer pin)", settings().sound, [](bool v) {
    settings().sound = v;
    settingsSave();
  });
  settingSwitch(list, "Pop-ups", "Finish, fail, attention", settings().popups, [](bool v) {
    settings().popups = v;
    settingsSave();
  });
  lv_obj_t* test = button(a, LV_SYMBOL_BELL "  Test alert", cCard2(), (kContentW - 12) / 2 - 28, 56);
  lv_obj_align(test, LV_ALIGN_BOTTOM_LEFT, 0, -68);
  onClick(test, [] {
    beep(2);
    toast(LV_SYMBOL_BELL "  This is how alerts look", cBlue());
  });
  lv_obj_t* open = button(a, LV_SYMBOL_LIST "  Notification history", cCard2(), (kContentW - 12) / 2 - 28, 56);
  lv_obj_align(open, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(open, [] { showNotifications(); });

  lv_obj_t* l = card(sec, (kContentW - 12) / 2, kContentH - 60);
  lv_obj_align(l, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(l, "Screen lock", &lv_font_montserrat_20, cText());
  pinState = label(l, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(pinState, LV_ALIGN_TOP_LEFT, 0, 32);
  swLockDim = settingSwitch(l, "Lock when screen dims", "Needs a PIN", settings().lockOnDim, [](bool v) {
    settings().lockOnDim = v;
    settingsSave();
  });
  lv_obj_align(lv_obj_get_parent(swLockDim), LV_ALIGN_TOP_LEFT, 0, 58);
  const int bw = (kContentW - 12) / 2 - 28;
  btnSetPin = button(l, LV_SYMBOL_EDIT "  Set PIN", cBlue(), bw, 52);
  lv_obj_align(btnSetPin, LV_ALIGN_BOTTOM_LEFT, 0, -128);
  onClick(btnSetPin, [] {
    pinDialog("New 4-digit PIN", [](const std::string& first) {
      if (first.empty()) return;
      pinDialog("Repeat the PIN", [first](const std::string& second) {
        if (second.empty()) return;
        if (second != first) {
          toast(LV_SYMBOL_WARNING "  PINs did not match", cRed());
          return;
        }
        settings().lockPin = first.c_str();
        settingsSave();
        toast(LV_SYMBOL_OK "  PIN saved", cGreen());
      });
    });
  });
  btnRemovePin = button(l, LV_SYMBOL_TRASH "  Remove PIN", cCard2(), bw, 52);
  lv_obj_align(btnRemovePin, LV_ALIGN_BOTTOM_LEFT, 0, -64);
  onClick(btnRemovePin, [] {
    pinDialog("Enter current PIN", [](const std::string& p) {
      if (p.empty()) return;
      if (p != settings().lockPin.c_str()) {
        toast(LV_SYMBOL_WARNING "  Wrong PIN", cRed());
        return;
      }
      settings().lockPin = "";
      settingsSave();
      toast("Screen lock off", cBlue());
    });
  });
  btnLockNow = button(l, LV_SYMBOL_EYE_CLOSE "  Lock now", cCard2(), bw, 52);
  lv_obj_align(btnLockNow, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(btnLockNow, [] { lockNow(); });
}

void refreshAlerts() {
  bool hasPin = !settings().lockPin.isEmpty();
  lv_label_set_text(pinState, hasPin ? "PIN set. Lock screen shows progress." : "No PIN set: the screen never locks.");
  lv_label_set_text(lv_obj_get_child(btnSetPin, 0), hasPin ? LV_SYMBOL_EDIT "  Change PIN" : LV_SYMBOL_EDIT "  Set PIN");
  setEnabled(btnRemovePin, hasPin);
  setEnabled(btnLockNow, hasPin);
  setEnabled(swLockDim, hasPin);
}

void buildSystem(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  sysInfo = label(c, "", &lv_font_montserrat_16, cText());
  lv_obj_set_style_text_line_space(sysInfo, 8, 0);
  lv_obj_t* r = button(c, LV_SYMBOL_REFRESH "  Restart panel", cCard2(), 240, 60);
  lv_obj_align(r, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(r, [] { confirm("Restart the panel?", "The printer is not affected.", "Restart", cBlue(), [] { panelRestart(); }); });
  lv_obj_t* f = button(c, LV_SYMBOL_TRASH "  Factory reset", cRed(), 240, 60);
  lv_obj_align(f, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(f, [] {
    confirm("Factory reset?", "Erases Wi-Fi, printer and display settings on this panel. The printer is not affected.",
            "Erase all", cRed(), [] { settingsFactoryReset(); });
  });
}

void refreshSystem() {
  uint32_t up = uptimeSec();
  char b[200];
  snprintf(b, sizeof b,
           "Panel firmware: %s\nUptime: %luh %02lum\nFree memory: %lu KB RAM, %lu KB PSRAM\nProfile: %s%s",
           kPanelFirmwareVersion, (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60),
           (unsigned long)freeHeapKb(), (unsigned long)freePsramKb(), prof->model,
           prof->verified ? "" : " (unverified)");
  lv_label_set_text(sysInfo, b);
}

}  // namespace

void settingsBuild(lv_obj_t* page) {
  static const char* map[] = {"Display", "Theme", "Wi-Fi", "Connection", "Alerts", "System", ""};
  lv_obj_t* seg = segmented(page, map, kContentW);
  for (int i = 0; i < kSecs; i++) {
    secs[i] = box(page, kContentW, kContentH - 60);
    lv_obj_align(secs[i], LV_ALIGN_TOP_LEFT, 0, 60);
  }
  buildDisplay(secs[0]);
  buildTheme(secs[1]);
  buildWifi(secs[2]);
  buildConnection(secs[3]);
  buildAlerts(secs[4]);
  buildSystem(secs[5]);
  lv_buttonmatrix_set_button_ctrl(seg, section, LV_BUTTONMATRIX_CTRL_CHECKED);   // stay on the tab after a theme rebuild
  auto show = [] { for (int i = 0; i < kSecs; i++) setVisible(secs[i], i == section); };
  show();
  onEvent(seg, LV_EVENT_VALUE_CHANGED, [show](lv_event_t* e) {
    section = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    show();
    if (section == 2 && wifiNets.empty() && !wifiScanning) wifiStartScan();
    settingsRefresh();
  });
}

void settingsRefresh() {
  if (section == 2) refreshWifi();
  else if (section == 3) refreshConnection();
  else if (section == 4) refreshAlerts();
  else if (section == 5) refreshSystem();
}

}  // namespace ui
