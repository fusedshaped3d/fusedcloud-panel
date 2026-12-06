// Frame: status bar on top, navigation rail on the left, one page at a time.
#include "ui.h"

#include <cstdio>

#include "platform.h"
#include "file_service.h"
#include "settings.h"
#include "ui_internal.h"

namespace ui {
namespace {

struct NavItem { const char* icon; const char* name; };
const NavItem kNav[] = {
  {LV_SYMBOL_HOME, "Home"},
  {LV_SYMBOL_COPY, "Farm"},
  {LV_SYMBOL_EDIT, "Prepare"},
  {LV_SYMBOL_DRIVE, "Tools"},
  {LV_SYMBOL_SETTINGS, "Machine"},
  {LV_SYMBOL_LIST, "Settings"},
};
constexpr int kPages = (int)Page::Count;

lv_obj_t* pages[kPages];
lv_obj_t* navBtns[kPages];
Page current = Page::Home;
bool portalRequested = false;

lv_obj_t *lblName, *pillState, *lblState, *lblLink, *lblWifi, *btnAlert, *lblAlert, *lblClock, *btnBell, *lblBell, *lblHeat;

void styleNav(int i, bool active) {
  lv_obj_set_style_bg_color(navBtns[i], active ? cCard2() : cBg(), 0);
  lv_obj_t* icon = lv_obj_get_child(navBtns[i], 0);
  lv_obj_t* text = lv_obj_get_child(navBtns[i], 1);
  lv_obj_set_style_text_color(icon, active ? cBlue() : cMuted(), 0);
  lv_obj_set_style_text_color(text, active ? cText() : cMuted(), 0);
  lv_obj_set_style_border_width(navBtns[i], active ? 4 : 0, 0);
}

void buildStatusBar(lv_obj_t* scr) {
  lv_obj_t* bar = box(scr, 800, kStatusH);
  lv_obj_set_style_bg_color(bar, cCard(), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(bar, 16, 0);
  lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 0, 0);

  lv_obj_t* nameBtn = lv_button_create(bar);
  lv_obj_set_size(nameBtn, 214, 40);
  lv_obj_align(nameBtn, LV_ALIGN_LEFT_MID, -8, 0);
  lv_obj_set_style_bg_opa(nameBtn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(nameBtn, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(nameBtn, cCard2(), LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(nameBtn, 0, 0);
  lv_obj_set_style_pad_hor(nameBtn, 8, 0);
  lv_obj_t* home = label(nameBtn, LV_SYMBOL_HOME, &lv_font_montserrat_20, cBlue());
  lv_obj_align(home, LV_ALIGN_LEFT_MID, 0, 0);
  lblName = label(nameBtn, "", &lv_font_montserrat_20, cText());
  lv_label_set_long_mode(lblName, LV_LABEL_LONG_DOT);
  lv_obj_set_width(lblName, 160);
  lv_obj_align(lblName, LV_ALIGN_LEFT_MID, 32, 0);
  onClick(nameBtn, [] { launcherShow(0); });   // home: this brand's printers, back for all brands

  pillState = lv_obj_create(bar);
  lv_obj_set_size(pillState, LV_SIZE_CONTENT, 30);
  lv_obj_set_style_radius(pillState, 15, 0);
  lv_obj_set_style_border_width(pillState, 0, 0);
  lv_obj_set_style_pad_hor(pillState, 14, 0);
  lv_obj_set_style_pad_ver(pillState, 0, 0);
  lv_obj_remove_flag(pillState, LV_OBJ_FLAG_SCROLLABLE);
  lblState = label(pillState, "", &lv_font_montserrat_14, lv_color_white());
  lv_obj_center(lblState);
  lv_obj_align(pillState, LV_ALIGN_LEFT_MID, 222, 0);

  btnAlert = lv_button_create(bar);
  lv_obj_set_size(btnAlert, LV_SIZE_CONTENT, 32);
  lv_obj_set_style_bg_color(btnAlert, cRed(), 0);
  lv_obj_set_style_radius(btnAlert, 16, 0);
  lv_obj_set_style_shadow_width(btnAlert, 0, 0);
  lblAlert = label(btnAlert, "", &lv_font_montserrat_14, lv_color_white());
  lv_obj_center(lblAlert);
  lv_obj_align(btnAlert, LV_ALIGN_CENTER, 90, 0);
  onClick(btnAlert, [] {
    if (printerNeedsAttention(st())) errorDialog(printers().activeIndex());
    else machineShow(7);
  });

  btnBell = lv_button_create(bar);
  lv_obj_set_size(btnBell, LV_SIZE_CONTENT, 36);
  lv_obj_set_style_bg_color(btnBell, cCard2(), 0);
  lv_obj_set_style_radius(btnBell, 18, 0);
  lv_obj_set_style_shadow_width(btnBell, 0, 0);
  lv_obj_set_style_pad_hor(btnBell, 12, 0);
  lblBell = label(btnBell, LV_SYMBOL_BELL, &lv_font_montserrat_16, cText());
  lv_obj_center(lblBell);
  lv_obj_align(btnBell, LV_ALIGN_RIGHT_MID, -168, 0);
  onClick(btnBell, [] { showNotifications(); });

  lblHeat = label(bar, LV_SYMBOL_CHARGE, &lv_font_montserrat_20, cAmber());
  lv_obj_align(lblHeat, LV_ALIGN_RIGHT_MID, -246, 0);

  lblWifi = label(bar, LV_SYMBOL_WIFI, &lv_font_montserrat_20, cMuted());
  lv_obj_align(lblWifi, LV_ALIGN_RIGHT_MID, 0, 0);
  lblClock = label(bar, "", &lv_font_montserrat_16, cText());
  lv_obj_align(lblClock, LV_ALIGN_RIGHT_MID, -36, 0);
  lblLink = label(bar, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(lblLink, LV_ALIGN_RIGHT_MID, -100, 0);
  lv_obj_set_width(lblLink, 56);
  lv_label_set_long_mode(lblLink, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(lblLink, LV_TEXT_ALIGN_RIGHT, 0);
}

void buildNav(lv_obj_t* scr) {
  lv_obj_t* rail = box(scr, kNavW, 480 - kStatusH);
  lv_obj_set_style_bg_color(rail, cBg(), 0);
  lv_obj_set_style_bg_opa(rail, LV_OPA_COVER, 0);
  lv_obj_align(rail, LV_ALIGN_TOP_LEFT, 0, kStatusH);
  lv_obj_set_flex_flow(rail, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(rail, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_ver(rail, 6, 0);

  for (int i = 0; i < kPages; i++) {
    lv_obj_t* b = lv_button_create(rail);
    lv_obj_set_size(b, kNavW - 12, 64);
    pressFeedback(b);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_color(b, cBlue(), 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t* icon = label(b, kNav[i].icon, &lv_font_montserrat_28, cMuted());
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_t* text = label(b, kNav[i].name, &lv_font_montserrat_14, cMuted());
    lv_obj_align(text, LV_ALIGN_BOTTOM_MID, 0, -5);
    navBtns[i] = b;
    onClick(b, [i] { goTo((Page)i); });
  }
}

void refreshStatusBar() {
  lv_label_set_text(lblName, printers().hasAny() ? printers().active().cfg.name.c_str() : "No printer");

  const PrinterState& s = st();
  const char* text = "Offline";
  lv_color_t color = cCard2();
  if (online()) {
    switch (s.job()) {
      case JobState::Running: text = "Printing"; color = cGreen(); break;
      case JobState::Paused: text = "Paused"; color = cAmber(); break;
      case JobState::Prepare: text = "Preparing"; color = cGreen(); break;
      case JobState::Finished: text = "Finished"; color = cBlue(); break;
      case JobState::Failed: text = "Failed"; color = cRed(); break;
      case JobState::Idle: text = "Idle"; color = cBlue(); break;
      default: text = "Connecting"; color = cCard2();
    }
  }
  lv_label_set_text(lblState, text);
  lv_obj_set_style_bg_color(pillState, color, 0);
  pulse(pillState, online() && (s.job() == JobState::Running || s.job() == JobState::Prepare), 2000);
  bool heating = isHeating(s.nozzle, s.nozzleTarget) || isHeating(s.bed, s.bedTarget);
  setVisible(lblHeat, online() && heating);
  pulse(lblHeat, online() && heating, 700);

  int alerts = (int)s.hms.size() + (s.printError ? 1 : 0);
  setVisible(btnAlert, online() && alerts > 0);
  lv_label_set_text_fmt(lblAlert, LV_SYMBOL_WARNING " %d alert%s", alerts, alerts == 1 ? "" : "s");

  switch (activePrinter().status()) {
    case LinkStatus::Online: lv_label_set_text(lblLink, prof->model); break;
    case LinkStatus::AuthFailed: lv_label_set_text(lblLink, "Code?"); break;
    case LinkStatus::NoWifi: lv_label_set_text(lblLink, "No net"); break;
    default: lv_label_set_text(lblLink, "..."); break;
  }
  int rssi = wifiRssi();
  lv_obj_set_style_text_color(lblWifi, rssi > -60 ? cGreen() : rssi > -75 ? cAmber() : cRed(), 0);
  char hm[8];
  lv_label_set_text(lblClock, localTimeHM(0, hm, sizeof hm) ? hm : "");
  int unread = act().unread();
  if (unread > 0) lv_label_set_text_fmt(lblBell, LV_SYMBOL_BELL " %d", unread);
  else lv_label_set_text(lblBell, LV_SYMBOL_BELL);
  lv_obj_set_style_bg_color(btnBell, unread > 0 ? cBlue() : cCard2(), 0);
}

}  // namespace

void goTo(Page p) {
  current = p;
  for (int i = 0; i < kPages; i++) {
    setVisible(pages[i], i == (int)p);
    styleNav(i, i == (int)p);
  }
  switch (current) {
    case Page::Home: homeRefresh(); break;
    case Page::Farm: farmRefresh(); break;
    case Page::Prepare: prepareRefresh(); break;
    case Page::Tools: toolsRefresh(); break;
    case Page::Machine: machineRefresh(); break;
    case Page::Settings: settingsRefresh(); break;
    default: break;
  }
}

bool portalWanted() {
  bool r = portalRequested;
  portalRequested = false;
  return r;
}

void requestPortal() { portalRequested = true; }

}  // namespace ui

bool uiPortalRequested() { return ui::portalWanted(); }

namespace ui {
namespace {
uint32_t builtVersion = 0, builtTheme = 0;
lv_timer_t* refreshTimer = nullptr;

void buildAll(Page show) {
  prof = &profileFor(printers().hasAny() ? printers().active().cfg.model.c_str() : "");
  lv_obj_t* scr = lv_screen_active();
  lv_obj_clean(scr);
  lv_obj_set_style_bg_color(scr, cBg(), 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_text_color(scr, cText(), 0);
  current = Page::Count;  // force fade + nav styling in goTo

  buildStatusBar(scr);
  buildNav(scr);
  for (int i = 0; i < kPages; i++) {
    pages[i] = box(scr, kContentW, kContentH);
    lv_obj_align(pages[i], LV_ALIGN_TOP_LEFT, kNavW + kPad, kStatusH + kPad);
  }
  homeBuild(pages[(int)Page::Home]);
  farmBuild(pages[(int)Page::Farm]);
  prepareBuild(pages[(int)Page::Prepare]);
  toolsBuild(pages[(int)Page::Tools]);
  machineBuild(pages[(int)Page::Machine]);
  settingsBuild(pages[(int)Page::Settings]);
  goTo(show);
  builtVersion = printers().version();
  builtTheme = themeVersion();
}
}  // namespace

void rebuildIfNeeded() {
  static bool builtAny = false;
  static const Profile* builtProf = nullptr;
  bool any = printers().hasAny();
  const Profile* wantProf = any && !printers().active().cfg.isKlipper()
                                ? &profileFor(printers().active().cfg.model.c_str())
                                : prof;
  if (themeVersion() == builtTheme && any == builtAny && wantProf == builtProf &&
      (printers().version() == builtVersion || any)) {
    builtVersion = printers().version();
    return;
  }
  builtAny = any;
  builtProf = wantProf;
  static bool rebuildQueued = false;
  if (rebuildQueued) return;
  rebuildQueued = true;
  lv_async_call([](void*) {
    rebuildQueued = false;
    Page keep = current == Page::Count ? Page::Home : current;
    buildAll(keep);
    if (printers().hasAny()) {
      const PrinterEntry& e = printers().active().cfg;
      files().setMoonraker(e.isKlipper() ? (e.port ? e.port : 7125) : 0);
      files().setPrinter(e.host, e.code);
    }
  }, nullptr);
}
}  // namespace ui

void uiBegin() {
  using namespace ui;
  bootStep(9);
  activityBegin();
  bootStep(10);
  buildAll(Page::Home);
  bootStep(11);
  if (printers().hasAny()) {
    const PrinterEntry& e = printers().active().cfg;
    files().setMoonraker(e.isKlipper() ? (e.port ? e.port : 7125) : 0);
    files().setPrinter(e.host, e.code);
  }
  bootStep(12);
  uiRefresh();
  if (!refreshTimer) refreshTimer = lv_timer_create([](lv_timer_t*) { uiRefresh(); }, 250, nullptr);
  // One home screen: Wi-Fi first on a new panel, then brands -> printers -> open.
  bootStep(13);
  if (wifiState() != WifiState::Connected && wifiSavedList().empty()) launcherWifiFirst();
  else launcherShow(-1);
  bootStep(14);
  uiSplashBegin();   // no-op if main already started it
  uiSplashReady();
}

void uiSplash() { ui::uiSplashBegin(); }

namespace ui {
namespace {
// Firmware update: ask once per new version, and cover the screen while it installs.
// something modal open on top (a dialog, keyboard, pop-up) - the launcher home itself doesn't count
bool modalOpen() {
  lv_obj_t* top = lv_layer_top();
  int n = 0;
  for (uint32_t i = 0; i < lv_obj_get_child_count(top); i++) {
    lv_obj_t* o = lv_obj_get_child(top, i);
    if (!lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) n++;
  }
  return n > (launcherOpen() ? 1 : 0);
}

void otaRefresh() {
  static std::string asked;
  static lv_obj_t *cover = nullptr, *bar = nullptr, *txt = nullptr;
  OtaInfo o = otaInfo();
  if (o.state == OtaState::Available && o.latest != asked && !modalOpen()) {
    asked = o.latest;
    std::string t = "Version " + o.latest + " is available (you have " + kPanelFirmwareVersion +
                    "). Install it now? The panel restarts in about a minute; your printers and settings are kept.";
    confirm(LV_SYMBOL_DOWNLOAD "  Panel update", t.c_str(), "Install", cGreen(), [] { otaInstall(); });
  }
  bool show = o.state == OtaState::Installing || o.state == OtaState::Done;
  if (show && !cover) {
    cover = lv_obj_create(lv_layer_top());
    lv_obj_set_size(cover, 800, 480);
    lv_obj_set_style_bg_color(cover, cBg(), 0);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cover, 0, 0);
    lv_obj_set_style_radius(cover, 0, 0);
    lv_obj_remove_flag(cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(cover, LV_OBJ_FLAG_CLICKABLE);   // swallow taps while updating
    lv_obj_t* h = label(cover, LV_SYMBOL_DOWNLOAD "  Updating the panel", &lv_font_montserrat_28, cText());
    lv_obj_align(h, LV_ALIGN_CENTER, 0, -70);
    bar = lv_bar_create(cover);
    lv_obj_set_size(bar, 560, 18);
    lv_obj_align(bar, LV_ALIGN_CENTER, 0, 0);
    txt = label(cover, "", &lv_font_montserrat_16, cMuted());
    lv_obj_align(txt, LV_ALIGN_CENTER, 0, 50);
  }
  if (!show && cover) {
    lv_obj_delete(cover);
    cover = bar = txt = nullptr;
    if (o.state == OtaState::Failed) toast((LV_SYMBOL_WARNING "  Update failed: " + o.message).c_str(), cRed());
  }
  if (cover) {
    static int lastPct = -1;
    static OtaState lastSt = OtaState::Idle;
    static std::string lastMsg;
    if (o.pct != lastPct || o.state != lastSt || o.message != lastMsg) {
      lastPct = o.pct;
      lastSt = o.state;
      lastMsg = o.message;
      lv_bar_set_value(bar, o.pct, LV_ANIM_OFF);
      std::string t = o.state == OtaState::Done ? "Done. Restarting..."
                      : std::to_string(o.pct) + "%  " + (o.message.empty() ? "Downloading " + o.latest : o.message) +
                            "\nKeep the panel powered. Printers keep printing.";
      lv_label_set_text(txt, t.c_str());
      lv_obj_set_style_text_align(txt, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_align(txt, LV_ALIGN_CENTER, 0, 50);
    }
  }
}
}  // namespace
}  // namespace ui

void uiRefresh() {
  using namespace ui;
  otaRefresh();
  activityTick();
  rebuildIfNeeded();
  {   // the file browser follows the active printer (FTPS for Bambu, Moonraker for Klipper)
    static int lastActive = -1;
    static std::string lastHost;
    if (printers().hasAny() && (printers().activeIndex() != lastActive || printers().active().cfg.host != lastHost)) {
      lastActive = printers().activeIndex();
      const PrinterEntry& e = printers().active().cfg;
      lastHost = e.host;
      files().setMoonraker(e.isKlipper() ? (e.port ? e.port : 7125) : 0);
      files().setFused(e.fusedPaired() ? e.serial : "", e.fusedPaired() ? e.code : "");
      files().setPrinter(e.host, e.fusedPaired() ? "" : e.code);
    }
  }
  launcherRefresh();
  uiSplashTick();
  uiSleepTick();
  kmodeFollowActive();   // Klipper printer shown -> Klipper screen; Bambu -> these pages
  lockRefresh();
  printerSwitcherRefresh();
  errorDialogRefresh();
  if (launcherOpen() || klipperCenterOpen()) return;   // Bambu pages are covered: skip hidden refreshes
  refreshStatusBar();
  // Only the visible page does its (cheap) refresh work.
  switch (current) {
    case Page::Home: homeRefresh(); break;
    case Page::Farm: farmRefresh(); break;
    case Page::Prepare: prepareRefresh(); break;
    case Page::Tools: toolsRefresh(); break;
    case Page::Machine: machineRefresh(); break;
    case Page::Settings: settingsRefresh(); break;
    default: break;
  }
}
