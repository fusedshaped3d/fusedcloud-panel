#include <algorithm>
#include <vector>
// Home: one of three views depending on printer state.
//  * Offline  - why we can't reach the printer and what to do
//  * Idle     - ready card, quick actions, filament strip, last print result
//  * Job      - preparing / printing / paused / finished / failed, with model image
#include <cmath>
#include <cstdio>

#include "platform.h"
#include "thumbnail.h"
#include "ui.h"
#include "ams_info.h"
#include "hms.h"
#include "file_service.h"
#include <cstring>
#include "ui_internal.h"

namespace ui {
namespace {

enum class View { None, Offline, Idle, Job };
View view = View::None;
lv_obj_t *vOffline, *vIdle, *vJob;

// offline
lv_obj_t *offTitle, *offHint;
// idle
lv_obj_t *idleFanTile, *idleFanSpin, *idleFanLbl, *idleLightTile, *idleBulb, *idleLightLbl;
lv_obj_t *idleTemps, *idleNozzle, *idleLastFile, *idleLastResult, *idleStats, *idleLightBtn, *idleAms, *idleFilTitle;
uint32_t idleAmsSig = 0;
// job
lv_obj_t *thumbImg, *thumbPlaceholder, *progBar, *progPct, *progLayer;
lv_obj_t *usePill, *useSpool, *useLbl, *jobPathBox, *jobPath, *skipBtn;   // "filament in use" badge over the model picture

// Which spool feeds the toolhead: AMS slot, AMS HT or external.
bool trayInfo(const PrinterState& s, int idx, const AmsTray*& t, std::string& name) {
  if (idx == 254) { t = &s.external; name = "Ext"; return true; }
  for (size_t i = 0; i < s.ams.size(); i++) {
    const AmsUnit& u = s.ams[i];
    if (u.id >= 128 && idx == u.id) { t = &u.trays[0]; name = amsUnitName(s, (int)i); return true; }
    if (u.id < 128 && idx >= 0 && idx < 128 && idx / 4 == u.id) {
      t = &u.trays[idx % 4];
      name = amsUnitName(s, (int)i) + std::to_string(idx % 4 + 1);
      return true;
    }
  }
  return false;
}
lv_obj_t *jobFile, *jobStage, *jobBig, *jobSub, *jobTemps, *tempBox[3], *jobSpinner;
lv_obj_t* chipBulb;
lv_obj_t *chipRow, *chipSpeed, *chipSpeedLbl, *chipLight, *chipLightLbl, *chipFan, *chipFanSpin, *chipFanLbl, *notice, *noticeLbl;
lv_obj_t* idleChips[3];
lv_obj_t *btnPrimary, *btnPrimaryLbl, *btnSecondary, *btnSecondaryLbl;
uint32_t shownThumb = 0;

// Finished/failed jobs stay on screen until the user taps Done.
std::string ackedFile;
std::string lastResultFile, lastResultText;
lv_color_t lastResultColor;

const char* kSpeedNames[] = {"", "Silent", "Standard", "Sport", "Ludicrous"};

// ------------------------------------------------------------ offline
void buildOffline(lv_obj_t* page) {
  vOffline = card(page, 520, 300);
  lv_obj_center(vOffline);
  lv_obj_t* icon = label(vOffline, LV_SYMBOL_WIFI, &lv_font_montserrat_40, cMuted());
  lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 10);
  offTitle = label(vOffline, "", &lv_font_montserrat_20, cText());
  lv_obj_align(offTitle, LV_ALIGN_TOP_MID, 0, 70);
  offHint = label(vOffline, "", &lv_font_montserrat_16, cMuted());
  lv_obj_set_width(offHint, 470);
  lv_obj_set_style_text_align(offHint, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(offHint, LV_LABEL_LONG_WRAP);
  lv_obj_align(offHint, LV_ALIGN_TOP_MID, 0, 106);
  lv_obj_t* b = button(vOffline, LV_SYMBOL_SETTINGS "  Open settings", cBlue(), 240, 52);
  lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, 0);
  onClick(b, [] { goTo(Page::Settings); });
}

void refreshOffline() {
  switch (activePrinter().status()) {
    case LinkStatus::NoWifi:
      lv_label_set_text(offTitle, "No Wi-Fi connection");
      lv_label_set_text(offHint, "The panel lost Wi-Fi. It reconnects on its own; if it doesn't, check the "
                                 "router or run Wi-Fi setup from Settings.");
      break;
    case LinkStatus::AuthFailed:
      lv_label_set_text(offTitle, "Printer refused the connection");
      lv_label_set_text(offHint, "Check the access code on the printer screen (it changes when LAN mode is "
                                 "toggled) and that LAN Only + Developer Mode are on.");
      break;
    default:
      lv_label_set_text(offTitle, "Connecting to printer...");
      lv_label_set_text(offHint, "Make sure the printer is on, on the same network, and in LAN Only + "
                                 "Developer Mode. Check the IP in Settings.");
  }
}

// ------------------------------------------------------------ idle
lv_obj_t* tile(lv_obj_t* parent, const char* icon, const char* text, lv_obj_t** textOut = nullptr,
               int w = (kContentW - 36) / 4, lv_color_t bg = cCard()) {
  lv_obj_t* t = lv_button_create(parent);
  lv_obj_set_size(t, w, 110);
  lv_obj_set_style_bg_color(t, bg, 0);
  lv_obj_set_style_radius(t, 14, 0);
  lv_obj_set_style_shadow_width(t, 0, 0);
  lv_obj_t* i = label(t, icon, &lv_font_montserrat_28, cBlue());
  lv_obj_align(i, LV_ALIGN_TOP_MID, 0, 12);
  lv_obj_t* l = label(t, text, &lv_font_montserrat_16, cText());
  lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -12);
  if (textOut) *textOut = l;
  return t;
}

// Idle Home: the printer drawn large with a message beside it, then two
// cards: "Print files" (last model) and a status strip (temperatures, AMS,
// Wi-Fi, alerts). Everything on it is tappable.
lv_obj_t *idleArt, *idleMsg, *idleSub, *idleAccent, *idleFilesImg, *idleFilesPh, *idleFilesSub, *idleWifi, *idleWifiLbl,
         *idleHms, *idleHmsLbl, *idleAmsTitle, *idleAmsRows, *idleLightQuick, *idleFanQuick, *idleFanQuickSpin,
         *idleBusy, *idleBusyLbl;
lv_obj_t* idleTempLbl[3];
std::string idleArtModel;
uint32_t idleMsgAt = 0, idleMsgIdx = 0;
std::string idleFilesShown;
struct IdlePic { std::vector<uint8_t> png; lv_image_dsc_t dsc; };
IdlePic* idlePic = nullptr;

lv_obj_t* statCol(lv_obj_t* parent, int x, int w) {
  lv_obj_t* c = lv_button_create(parent);
  lv_obj_set_size(c, w, 118);
  lv_obj_set_pos(c, x, 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
  lv_obj_set_style_shadow_width(c, 0, 0);
  lv_obj_set_style_radius(c, 10, 0);
  lv_obj_set_style_pad_all(c, 4, 0);
  lv_obj_set_style_bg_color(c, cCard2(), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, LV_STATE_PRESSED);
  return c;
}

void buildIdle(lv_obj_t* page) {
  vIdle = box(page, kContentW, kContentH);
  idleArtModel.clear();
  idleFilesShown.clear();
  // ---- top: printer + message
  idleArt = box(vIdle, 260, 252);   // filled in refreshIdle (model can change)
  lv_obj_set_pos(idleArt, 6, 0);
  lv_obj_add_flag(idleArt, LV_OBJ_FLAG_CLICKABLE);
  onClick(idleArt, [] { quickSheet(); });
  idleAccent = lv_obj_create(vIdle);
  lv_obj_remove_style_all(idleAccent);
  lv_obj_set_size(idleAccent, 4, 58);
  lv_obj_set_pos(idleAccent, 290, 70);
  lv_obj_set_style_radius(idleAccent, 2, 0);
  lv_obj_set_style_bg_color(idleAccent, cGreen(), 0);
  lv_obj_set_style_bg_opa(idleAccent, LV_OPA_COVER, 0);
  idleMsg = label(vIdle, "", &lv_font_montserrat_20, cText());
  lv_obj_set_width(idleMsg, 360);
  lv_label_set_long_mode(idleMsg, LV_LABEL_LONG_WRAP);
  lv_obj_set_pos(idleMsg, 306, 70);
  idleSub = label(vIdle, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(idleSub, 360);
  lv_label_set_long_mode(idleSub, LV_LABEL_LONG_WRAP);
  lv_obj_set_pos(idleSub, 306, 142);
  // busy strip (homing, calibrating, heating...) - tap for the step-by-step view
  idleBusy = lv_button_create(vIdle);
  lv_obj_set_size(idleBusy, 360, 44);
  lv_obj_set_pos(idleBusy, 306, 192);
  lv_obj_set_style_bg_color(idleBusy, cCard(), 0);
  lv_obj_set_style_shadow_width(idleBusy, 0, 0);
  lv_obj_set_style_radius(idleBusy, 22, 0);
  lv_obj_t* bsp = lv_spinner_create(idleBusy);
  lv_obj_set_size(bsp, 26, 26);
  lv_obj_set_style_arc_width(bsp, 4, 0);
  lv_obj_set_style_arc_width(bsp, 4, LV_PART_INDICATOR);
  lv_obj_align(bsp, LV_ALIGN_LEFT_MID, 0, 0);
  idleBusyLbl = label(idleBusy, "", &lv_font_montserrat_16, cText());
  lv_obj_align(idleBusyLbl, LV_ALIGN_LEFT_MID, 36, 0);
  onClick(idleBusy, [] { actionMonitorOpenCurrent(); });
  setVisible(idleBusy, false);
  // quick light / fans (top right)
  idleLightQuick = lv_button_create(vIdle);
  lv_obj_set_size(idleLightQuick, 52, 52);
  lv_obj_set_pos(idleLightQuick, kContentW - 60, 4);
  lv_obj_set_style_bg_color(idleLightQuick, cCard(), 0);
  lv_obj_set_style_radius(idleLightQuick, 26, 0);
  lv_obj_set_style_shadow_width(idleLightQuick, 0, 0);
  lv_obj_set_style_pad_all(idleLightQuick, 0, 0);
  idleBulb = lightBulb(idleLightQuick, 40);
  lv_obj_center(idleBulb);
  onClick(idleLightQuick, [] { send(activePrinter().cmd().light(st().chamberLight != 1)); });
  onEvent(idleLightQuick, LV_EVENT_LONG_PRESSED, [](lv_event_t*) { quickSheet(); });
  idleFanQuick = lv_button_create(vIdle);
  lv_obj_set_size(idleFanQuick, 52, 52);
  lv_obj_set_pos(idleFanQuick, kContentW - 122, 4);
  lv_obj_set_style_bg_color(idleFanQuick, cCard(), 0);
  lv_obj_set_style_radius(idleFanQuick, 26, 0);
  lv_obj_set_style_shadow_width(idleFanQuick, 0, 0);
  lv_obj_set_style_pad_all(idleFanQuick, 0, 0);
  idleFanQuickSpin = fanSpinner(idleFanQuick, 36);
  lv_obj_center(idleFanQuickSpin);
  onClick(idleFanQuick, [] { quickSheet(); });
  lv_obj_t* camQuick = lv_button_create(vIdle);   // camera
  lv_obj_set_size(camQuick, 52, 52);
  lv_obj_set_pos(camQuick, kContentW - 184, 4);
  lv_obj_set_style_bg_color(camQuick, cCard(), 0);
  lv_obj_set_style_radius(camQuick, 26, 0);
  lv_obj_set_style_shadow_width(camQuick, 0, 0);
  lv_obj_t* camIco = label(camQuick, LV_SYMBOL_VIDEO, &lv_font_montserrat_20, cText());
  lv_obj_center(camIco);
  onClick(camQuick, [] { cameraOpen(printers().activeIndex()); });

  // ---- bottom left: print files
  lv_obj_t* files = lv_button_create(vIdle);
  lv_obj_set_size(files, 262, 140);
  lv_obj_set_pos(files, 0, kContentH - 140);
  lv_obj_set_style_bg_color(files, cCard(), 0);
  lv_obj_set_style_radius(files, 16, 0);
  lv_obj_set_style_shadow_width(files, 0, 0);
  lv_obj_set_style_pad_all(files, 10, 0);
  idleFilesPh = label(files, LV_SYMBOL_FILE, &lv_font_montserrat_40, cBlue());
  lv_obj_align(idleFilesPh, LV_ALIGN_LEFT_MID, 22, 0);
  idleFilesImg = lv_image_create(files);
  lv_obj_set_size(idleFilesImg, 104, 104);
  lv_image_set_inner_align(idleFilesImg, LV_IMAGE_ALIGN_CENTER);
  lv_obj_align(idleFilesImg, LV_ALIGN_LEFT_MID, -2, 0);
  setVisible(idleFilesImg, false);
  lv_obj_t* fl = label(files, "Print files", &lv_font_montserrat_20, cText());
  lv_obj_align(fl, LV_ALIGN_LEFT_MID, 112, -12);
  idleFilesSub = label(files, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(idleFilesSub, 132);
  lv_label_set_long_mode(idleFilesSub, LV_LABEL_LONG_DOT);
  lv_obj_align(idleFilesSub, LV_ALIGN_LEFT_MID, 112, 16);
  onClick(files, [] { openFiles(); });

  // ---- bottom right: status strip with dividers
  lv_obj_t* stat = lv_obj_create(vIdle);
  lv_obj_set_size(stat, kContentW - 274, 140);
  lv_obj_set_pos(stat, 274, kContentH - 140);
  lv_obj_set_style_bg_color(stat, cCard(), 0);
  lv_obj_set_style_border_width(stat, 0, 0);
  lv_obj_set_style_radius(stat, 16, 0);
  lv_obj_set_style_pad_all(stat, 11, 0);
  lv_obj_remove_flag(stat, LV_OBJ_FLAG_SCROLLABLE);
  const int sw = kContentW - 274 - 22;
  const int cw[4] = {108, 120, 70, 70};
  int x = 0;
  lv_obj_t* cols[4];
  for (int i = 0; i < 4; i++) {
    int w = i == 3 ? sw - x : cw[i];
    cols[i] = statCol(stat, x, w);
    x += w;
    if (i < 3) {
      lv_obj_t* div = lv_obj_create(stat);
      lv_obj_remove_style_all(div);
      lv_obj_set_size(div, 1, 96);
      lv_obj_set_pos(div, x, 11);
      lv_obj_set_style_bg_color(div, cCard2(), 0);
      lv_obj_set_style_bg_opa(div, LV_OPA_COVER, 0);
    }
  }
  // temperatures (tap a line for the numpad)
  static const char* tIcon[3] = {"N", "B", "C"};
  for (int k = 0; k < 3; k++) {
    lv_obj_t* r = lv_button_create(cols[0]);
    lv_obj_set_size(r, cw[0] - 8, 34);
    lv_obj_set_pos(r, 0, 2 + k * 36);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_t* ic = label(r, tIcon[k], &lv_font_montserrat_14, cMuted());
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 2, 0);
    idleTempLbl[k] = label(r, "--", &lv_font_montserrat_16, cText());
    lv_obj_align(idleTempLbl[k], LV_ALIGN_LEFT_MID, 22, 0);
    onClick(r, [k] { if (k < 2 || prof->chamberHeat) editHeater(k); });
  }
  // AMS capsules (tap for the filament page)
  idleAmsTitle = label(cols[1], "AMS", &lv_font_montserrat_14, cMuted());
  lv_obj_align(idleAmsTitle, LV_ALIGN_TOP_MID, 0, 2);
  idleAmsRows = box(cols[1], cw[1] - 8, 86);
  lv_obj_align(idleAmsRows, LV_ALIGN_TOP_MID, 0, 24);
  lv_obj_set_flex_flow(idleAmsRows, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(idleAmsRows, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(idleAmsRows, 6, 0);
  lv_obj_remove_flag(idleAmsRows, LV_OBJ_FLAG_CLICKABLE);
  onClick(cols[1], [] { openFilament(); });
  // Wi-Fi
  idleWifi = label(cols[2], LV_SYMBOL_WIFI, &lv_font_montserrat_28, cGreen());
  lv_obj_align(idleWifi, LV_ALIGN_TOP_MID, 0, 18);
  idleWifiLbl = label(cols[2], "Wi-Fi", &lv_font_montserrat_14, cMuted());
  lv_obj_align(idleWifiLbl, LV_ALIGN_BOTTOM_MID, 0, -12);
  onClick(cols[2], [] { goTo(Page::Settings); });
  // alerts
  idleHms = label(cols[3], LV_SYMBOL_OK, &lv_font_montserrat_28, cGreen());
  lv_obj_align(idleHms, LV_ALIGN_TOP_MID, 0, 18);
  idleHmsLbl = label(cols[3], "0", &lv_font_montserrat_16, cMuted());
  lv_obj_align(idleHmsLbl, LV_ALIGN_BOTTOM_MID, 0, -12);
  onClick(cols[3], [] {
    if (printerNeedsAttention(st())) errorDialog(printers().activeIndex());
    else machineShow(7);
  });
}

// One line on what the printer is up to, with a few friendly ones when idle.
std::string idleMessage(const PrinterState& s) {
  float bed = std::isnan(s.bed) ? 0 : s.bed;
  if (s.optDoorOpen == 1) return "The door is open.";
  if (bed > 45 && (std::isnan(s.bedTarget) || s.bedTarget < 1)) {
    char b[64];
    snprintf(b, sizeof b, "The bed is still warm (%d°C). Let it cool before removing parts.", (int)bed);
    return b;
  }
  if (!std::isnan(s.nozzleTarget) && s.nozzleTarget > 0) return "Heating up. Ready in a moment.";
  for (size_t i = 0; i < s.ams.size(); i++)
    if (s.ams[i].humidityPct >= 40) {
      return "AMS " + amsUnitName(s, (int)i) + " humidity is " + std::to_string(s.ams[i].humidityPct) +
             "%. Consider drying the filament.";
    }
  static const char* lines[] = {"Ready when you are.", "Plate clear? Let's make something.",
                                "Idle, warm-up free and waiting for layers.", "All quiet. Pick a file to start.",
                                "Good time to wipe the plate."};
  uint32_t now = uptimeSec();
  if (now - idleMsgAt > 12) {
    idleMsgAt = now;
    idleMsgIdx = (idleMsgIdx + 1) % 5;
    fadeIn(idleMsg, 400);
  }
  return lines[idleMsgIdx];
}

void refreshIdle() {
  const PrinterState& s = st();
  // drawing follows the model
  std::string model = printers().active().cfg.model;
  if (model != idleArtModel) {
    idleArtModel = model;
    lv_obj_clean(idleArt);
    lv_obj_t* art = printerArt(idleArt, 250, 246, model.c_str());
    lv_obj_center(art);
  }
  if (lv_obj_get_child_count(idleArt)) printerArtSet(lv_obj_get_child(idleArt, 0), s);
  lv_label_set_text(idleMsg, idleMessage(s).c_str());
  std::string sub = printers().active().cfg.name + "  •  " + prof->model;
  if (!s.nozzleDiameter.empty()) sub += "  •  " + s.nozzleDiameter + " mm nozzle";
  Activity& a = act();
  if (a.totalJobs()) sub += "\n" + std::to_string(a.totalJobs()) + (a.totalJobs() == 1 ? " print  •  " : " prints  •  ") + std::to_string(a.okJobs() * 100 / a.totalJobs()) + "% ok";
  lv_label_set_text(idleSub, sub.c_str());
  // busy (calibration, homing, heating, filament change)
  bool busy = stageIsBusy(s.stage);
  setVisible(idleBusy, busy);
  if (busy) {
    const char* t = stageText(s.stage);
    lv_label_set_text_fmt(idleBusyLbl, "%s  " LV_SYMBOL_RIGHT, t ? t : "Working");
  }
  lv_obj_set_style_bg_color(idleAccent, busy ? cBlue() : s.hasError() ? cAmber() : cGreen(), 0);
  // quick buttons
  int fan = s.fanPartPct > s.fanAuxPct ? s.fanPartPct : s.fanAuxPct;
  if (s.fanChamberPct > fan) fan = s.fanChamberPct;
  fanSpinnerSet(idleFanQuickSpin, fan < 0 ? 0 : fan);
  lightBulbSet(idleBulb, s.chamberLight);
  // temperatures
  float vals[3] = {s.nozzle, s.bed, s.chamber};
  for (int k = 0; k < 3; k++) {
    if (k == 2 && prof->openFrame) {
      lv_label_set_text(idleTempLbl[k], "--");
      continue;
    }
    if (std::isnan(vals[k])) lv_label_set_text(idleTempLbl[k], "--");
    else lv_label_set_text_fmt(idleTempLbl[k], "%d°C", (int)lroundf(vals[k]));
    lv_obj_set_style_text_color(idleTempLbl[k], vals[k] > 45 ? tempColor(vals[k]) : cText(), 0);
  }
  // AMS capsules: one row per unit (up to 3)
  uint32_t sig = 3 + s.ams.size() * 97 + (uint32_t)s.amsTrayNow;
  for (const AmsUnit& u : s.ams)
    for (const AmsTray& t : u.trays) {
      sig = sig * 31 + (t.present ? 7 : 1);
      for (char ch : t.color) sig = sig * 31 + ch;
    }
  if (sig != idleAmsSig) {
    idleAmsSig = sig;
    lv_obj_clean(idleAmsRows);
    if (s.ams.empty()) {
      lv_label_set_text(idleAmsTitle, "Spool");
      lv_obj_t* r = box(idleAmsRows, 100, 34);
      lv_obj_t* c = lv_obj_create(r);
      lv_obj_set_size(c, 16, 34);
      lv_obj_center(c);
      lv_obj_set_style_radius(c, 8, 0);
      lv_obj_set_style_bg_color(c, s.external.present ? trayColor(s.external) : cCard2(), 0);
    } else {
      lv_label_set_text(idleAmsTitle, s.ams.size() == 1 ? ("AMS-" + amsUnitName(s, 0)).c_str()
                                                        : (std::to_string(s.ams.size()) + " AMS").c_str());
      // Up to 3 units: one row per unit. More (H2 takes 4 AMS + 8 AMS HT = 24 slots):
      // every slot as a small pill, packed into rows, so nothing is hidden.
      std::vector<std::pair<const AmsUnit*, int>> all;
      for (const AmsUnit& u : s.ams)
        for (int k = 0; k < amsCaps(u.kind).slots; k++) all.push_back({&u, k});
      bool dense = s.ams.size() > 3;
      int perRow = dense ? (all.size() > 12 ? 8 : 4) : 0;
      int rows = dense ? (int)((all.size() + perRow - 1) / perRow) : (int)s.ams.size();
      if (rows > 3) rows = 3;
      int ch = rows == 1 ? 40 : rows == 2 ? 26 : 18;
      size_t next = 0;
      for (int i = 0; i < rows; i++) {
        lv_obj_t* r = box(idleAmsRows, 104, ch);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(r, perRow == 8 ? 3 : 6, 0);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
        size_t end = dense ? std::min(all.size(), next + perRow) : next + amsCaps(s.ams[i].kind).slots;
        for (; next < end; next++) {
          const AmsUnit& u = *all[next].first;
          int k = all[next].second;
          const AmsTray& t = u.trays[k];
          lv_obj_t* c = lv_obj_create(r);
          lv_obj_set_size(c, perRow == 8 ? 9 : rows == 1 ? 16 : 13, ch);
          lv_obj_set_style_radius(c, 8, 0);
          lv_obj_set_style_pad_all(c, 0, 0);
          lv_obj_set_style_bg_color(c, t.present ? trayColor(t) : cCard2(), 0);
          bool active = s.amsTrayNow == trayIndex(u.id, k);
          lv_obj_set_style_border_width(c, active ? 2 : (t.present ? 0 : 1), 0);
          lv_obj_set_style_border_color(c, active ? cGreen() : cMuted(), 0);
          lv_obj_remove_flag(c, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
        }
      }
    }
  }
  // Wi-Fi of the printer (falls back to the panel's)
  int rssi = 0;
  if (!s.wifi.empty()) rssi = atoi(s.wifi.c_str());
  if (!rssi) rssi = wifiRssi();
  lv_obj_set_style_text_color(idleWifi, rssi > -60 ? cGreen() : rssi > -72 ? cAmber() : cRed(), 0);
  lv_label_set_text_fmt(idleWifiLbl, "%d dBm", rssi);
  // alerts
  int n = (int)s.hms.size() + (s.printError ? 1 : 0);
  lv_label_set_text(idleHms, n ? LV_SYMBOL_WARNING : LV_SYMBOL_OK);
  lv_obj_set_style_text_color(idleHms, n ? cAmber() : cGreen(), 0);
  lv_label_set_text_fmt(idleHmsLbl, "%d", n);
  lv_obj_set_style_text_color(idleHmsLbl, n ? cAmber() : cMuted(), 0);
  // last print picture on "Print files"
  const auto& hist = act().history();
  std::string last = hist.empty() ? "" : hist.back().file;
  lv_label_set_text(idleFilesSub, last.empty() ? "Browse the printer storage" : ("Last: " + last).c_str());
  if (!last.empty() && last != idleFilesShown) {
    std::vector<std::pair<std::string, uint64_t>> want;
    for (const std::string& c : jobFileCandidates(last, hist.back().gcodeFile)) want.push_back({c, 0});
    files().requestThumbs(want);
    for (const auto& w : want) {
      FileThumb t;
      if (!files().thumb(w.first, t)) continue;
      if (t.png.size() < 33) continue;
      idleFilesShown = last;
      if (idlePic) lv_image_cache_drop(&idlePic->dsc);
      delete idlePic;
      idlePic = new IdlePic();
      idlePic->png = t.png;
      memset(&idlePic->dsc, 0, sizeof idlePic->dsc);
      idlePic->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
      idlePic->dsc.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
      const uint8_t* p = idlePic->png.data();
      idlePic->dsc.header.w = (uint32_t)p[16] << 24 | (uint32_t)p[17] << 16 | (uint32_t)p[18] << 8 | p[19];
      idlePic->dsc.header.h = (uint32_t)p[20] << 24 | (uint32_t)p[21] << 16 | (uint32_t)p[22] << 8 | p[23];
      idlePic->dsc.data = idlePic->png.data();
      idlePic->dsc.data_size = idlePic->png.size();
      lv_image_set_src(idleFilesImg, &idlePic->dsc);
      uint32_t big = idlePic->dsc.header.w > idlePic->dsc.header.h ? idlePic->dsc.header.w : idlePic->dsc.header.h;
      lv_image_set_scale(idleFilesImg, big ? 256 * 104 / big : 256);
      setVisible(idleFilesImg, true);
      setVisible(idleFilesPh, false);
      break;
    }
  }
}

// ------------------------------------------------------------ job
void buildJob(lv_obj_t* page) {
  vJob = box(page, kContentW, kContentH);

  lv_obj_t* left = card(vJob, 300, kContentH);
  lv_obj_t* thumb = lv_obj_create(left);
  lv_obj_set_size(thumb, 272, 272);
  lv_obj_set_style_bg_color(thumb, cCard2(), 0);
  lv_obj_set_style_border_width(thumb, 0, 0);
  lv_obj_set_style_radius(thumb, 12, 0);
  lv_obj_set_style_pad_all(thumb, 0, 0);
  lv_obj_set_style_clip_corner(thumb, true, 0);
  lv_obj_remove_flag(thumb, LV_OBJ_FLAG_SCROLLABLE);
  thumbImg = lv_image_create(thumb);
  lv_obj_set_size(thumbImg, 272, 272);
  lv_image_set_inner_align(thumbImg, LV_IMAGE_ALIGN_CENTER);
  lv_obj_center(thumbImg);
  thumbPlaceholder = box(thumb, 272, 272);
  lv_obj_t* pi = label(thumbPlaceholder, LV_SYMBOL_IMAGE, &lv_font_montserrat_40, cMuted());
  lv_obj_align(pi, LV_ALIGN_CENTER, 0, -30);
  lv_obj_t* pt = label(thumbPlaceholder, "No model preview", &lv_font_montserrat_16, cMuted());
  lv_obj_align(pt, LV_ALIGN_CENTER, 0, 14);
  lv_obj_t* ph = label(thumbPlaceholder, "Loads from the printer storage", &lv_font_montserrat_14, cMuted());
  lv_obj_align(ph, LV_ALIGN_CENTER, 0, 40);
  usePill = lv_obj_create(thumb);
  lv_obj_set_size(usePill, LV_SIZE_CONTENT, 40);
  lv_obj_set_style_bg_color(usePill, lv_color_hex(0x0b0c0e), 0);
  lv_obj_set_style_bg_opa(usePill, LV_OPA_80, 0);
  lv_obj_set_style_border_width(usePill, 0, 0);
  lv_obj_set_style_radius(usePill, 20, 0);
  lv_obj_set_style_pad_left(usePill, 6, 0);
  lv_obj_set_style_pad_right(usePill, 12, 0);
  lv_obj_set_style_pad_ver(usePill, 0, 0);
  lv_obj_set_flex_flow(usePill, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(usePill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(usePill, 8, 0);
  lv_obj_remove_flag(usePill, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(usePill, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(usePill, LV_ALIGN_BOTTOM_LEFT, 8, -88);
  // live filament route under the picture: every slot, the feeding one coloured with flow
  jobPathBox = lv_obj_create(thumb);
  lv_obj_set_size(jobPathBox, 272, 80);
  lv_obj_align(jobPathBox, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_color(jobPathBox, lv_color_hex(0x0b0c0e), 0);
  lv_obj_set_style_bg_opa(jobPathBox, LV_OPA_80, 0);
  lv_obj_set_style_border_width(jobPathBox, 0, 0);
  lv_obj_set_style_radius(jobPathBox, 0, 0);
  lv_obj_set_style_pad_all(jobPathBox, 4, 0);
  lv_obj_remove_flag(jobPathBox, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(jobPathBox, LV_OBJ_FLAG_CLICKABLE);
  onClick(jobPathBox, [] { openFilament(); });
  jobPath = filamentPath(jobPathBox, 264, 72, true);
  lv_obj_center(jobPath);
  skipBtn = button(thumb, LV_SYMBOL_CLOSE " Skip parts", lv_color_hex(0x0b0c0e), LV_SIZE_CONTENT, 40, &lv_font_montserrat_14);
  lv_obj_set_style_bg_opa(skipBtn, LV_OPA_80, 0);
  lv_obj_set_style_pad_hor(skipBtn, 12, 0);
  lv_obj_set_style_radius(skipBtn, 20, 0);
  lv_obj_align(skipBtn, LV_ALIGN_TOP_RIGHT, -8, 8);
  onClick(skipBtn, [] { skipObjectsDialog(); });
  lv_obj_t* camBtn = button(thumb, LV_SYMBOL_VIDEO " Camera", lv_color_hex(0x0b0c0e), LV_SIZE_CONTENT, 40, &lv_font_montserrat_14);
  lv_obj_set_style_bg_opa(camBtn, LV_OPA_80, 0);
  lv_obj_set_style_pad_hor(camBtn, 12, 0);
  lv_obj_set_style_radius(camBtn, 20, 0);
  lv_obj_align(camBtn, LV_ALIGN_TOP_LEFT, 8, 8);
  onClick(camBtn, [] { cameraOpen(printers().activeIndex()); });
  useSpool = spoolSpin(usePill, 30);
  useLbl = label(usePill, "", &lv_font_montserrat_14, cText());
  onClick(usePill, [] { openFilament(); });

  progBar = lv_bar_create(left);
  lv_obj_set_size(progBar, 272, 14);
  lv_obj_align(progBar, LV_ALIGN_TOP_LEFT, 0, 288);
  lv_bar_set_range(progBar, 0, 100);
  lv_obj_set_style_anim_duration(progBar, 800, 0);
  lv_obj_set_style_bg_color(progBar, cCard2(), 0);
  lv_obj_set_style_radius(progBar, 7, 0);
  lv_obj_set_style_radius(progBar, 7, LV_PART_INDICATOR);
  progPct = label(left, "0%", &lv_font_montserrat_40, cText());
  lv_obj_align(progPct, LV_ALIGN_BOTTOM_LEFT, 0, 4);
  progLayer = label(left, "", &lv_font_montserrat_16, cMuted());
  lv_obj_align(progLayer, LV_ALIGN_BOTTOM_RIGHT, 0, -6);

  lv_obj_t* right = card(vJob, kContentW - 312, kContentH);
  lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
  const int rw = kContentW - 312 - 28;
  jobFile = label(right, "", &lv_font_montserrat_20, cText());
  lv_label_set_long_mode(jobFile, LV_LABEL_LONG_DOT);
  lv_obj_set_width(jobFile, rw);
  jobStage = label(right, "", &lv_font_montserrat_16, cMuted());
  lv_obj_set_width(jobStage, rw);
  lv_label_set_long_mode(jobStage, LV_LABEL_LONG_DOT);
  lv_obj_align(jobStage, LV_ALIGN_TOP_LEFT, 0, 30);
  jobBig = label(right, "", &lv_font_montserrat_40, cText());
  lv_obj_align(jobBig, LV_ALIGN_TOP_LEFT, 0, 60);
  jobSpinner = lv_spinner_create(right);
  lv_obj_set_size(jobSpinner, 36, 36);
  lv_spinner_set_anim_params(jobSpinner, 1000, 200);
  lv_obj_set_style_arc_width(jobSpinner, 5, LV_PART_MAIN);
  lv_obj_set_style_arc_width(jobSpinner, 5, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(jobSpinner, cCard2(), LV_PART_MAIN);
  lv_obj_set_style_arc_color(jobSpinner, cGreen(), LV_PART_INDICATOR);
  lv_obj_align(jobSpinner, LV_ALIGN_TOP_RIGHT, 0, 62);
  lv_obj_add_flag(jobSpinner, LV_OBJ_FLAG_HIDDEN);
  jobSub = label(right, "", &lv_font_montserrat_16, cMuted());
  lv_obj_set_width(jobSub, rw);
  lv_label_set_long_mode(jobSub, LV_LABEL_LONG_DOT);
  lv_obj_align(jobSub, LV_ALIGN_TOP_LEFT, 0, 110);

  jobTemps = box(right, rw, 56);
  lv_obj_align(jobTemps, LV_ALIGN_TOP_LEFT, 0, 146);
  lv_obj_set_flex_flow(jobTemps, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(jobTemps, 8, 0);
  const char* tn[] = {"Nozzle", "Bed", "Chamber"};
  for (int i = 0; i < 3; i++) {
    tempBox[i] = tempChip(jobTemps, tn[i], (rw - 16) / 3, 56);
    lv_obj_add_flag(tempBox[i], LV_OBJ_FLAG_CLICKABLE);
    onClick(tempBox[i], [i] { if (i < 2 || prof->chamberHeat) editHeater(i); });
  }
  if (prof->openFrame) setVisible(tempBox[2], false);

  chipRow = box(right, rw, 48);
  lv_obj_align(chipRow, LV_ALIGN_TOP_LEFT, 0, 214);
  chipSpeed = button(chipRow, "", cCard2(), (rw - 16) * 38 / 100, 48);
  chipSpeedLbl = lv_obj_get_child(chipSpeed, 0);
  onClick(chipSpeed, [] {
    int next = st().speedLevel >= 4 || st().speedLevel < 1 ? 1 : st().speedLevel + 1;
    char b[40];
    snprintf(b, sizeof b, "Speed: %s", kSpeedNames[next]);
    send(activePrinter().cmd().speed(next), b);
  });
  chipFan = lv_button_create(chipRow);
  lv_obj_set_size(chipFan, (rw - 16) * 31 / 100, 48);
  lv_obj_set_style_bg_color(chipFan, cCard2(), 0);
  lv_obj_set_style_radius(chipFan, 12, 0);
  lv_obj_set_style_shadow_width(chipFan, 0, 0);
  lv_obj_set_style_pad_all(chipFan, 0, 0);
  lv_obj_align(chipFan, LV_ALIGN_LEFT_MID, (rw - 16) * 38 / 100 + 8, 0);
  chipFanSpin = fanSpinner(chipFan, 30);
  lv_obj_align(chipFanSpin, LV_ALIGN_LEFT_MID, 8, 0);
  chipFanLbl = label(chipFan, "--", &lv_font_montserrat_16, cText());
  lv_obj_align(chipFanLbl, LV_ALIGN_RIGHT_MID, -10, 0);
  onClick(chipFan, [] { quickSheet(); });
  chipLight = button(chipRow, "", cCard2(), (rw - 16) * 31 / 100, 48);
  lv_obj_align(chipLight, LV_ALIGN_RIGHT_MID, 0, 0);
  chipLightLbl = lv_obj_get_child(chipLight, 0);
  lv_obj_align(chipLightLbl, LV_ALIGN_RIGHT_MID, 0, 0);
  chipBulb = lightBulb(chipLight, 32);
  lv_obj_align(chipBulb, LV_ALIGN_LEFT_MID, -4, 0);
  onEvent(chipLight, LV_EVENT_LONG_PRESSED, [](lv_event_t*) { quickSheet(); });
  onClick(chipLight, [] {
    bool on = st().chamberLight != 1;
    send(activePrinter().cmd().light(on), on ? "Light on" : "Light off");
  });

  notice = lv_obj_create(right);
  lv_obj_set_size(notice, rw, 64);
  lv_obj_align(notice, LV_ALIGN_TOP_LEFT, 0, 214);
  lv_obj_set_style_radius(notice, 10, 0);
  lv_obj_set_style_border_width(notice, 0, 0);
  lv_obj_set_style_pad_all(notice, 8, 0);
  lv_obj_remove_flag(notice, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(notice, LV_OBJ_FLAG_CLICKABLE);
  onClick(notice, [] { errorDialog(printers().activeIndex()); });
  noticeLbl = label(notice, "", &lv_font_montserrat_14, lv_color_white());
  lv_obj_set_width(noticeLbl, rw - 16);
  lv_label_set_long_mode(noticeLbl, LV_LABEL_LONG_WRAP);

  btnPrimary = button(right, "", cAmber(), (rw - 12) / 2, 64, &lv_font_montserrat_20);
  lv_obj_align(btnPrimary, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  btnPrimaryLbl = lv_obj_get_child(btnPrimary, 0);
  btnSecondary = button(right, "", cRed(), (rw - 12) / 2, 64, &lv_font_montserrat_20);
  lv_obj_align(btnSecondary, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  btnSecondaryLbl = lv_obj_get_child(btnSecondary, 0);

  onClick(btnPrimary, [] {
    JobState j = st().job();
    if (j == JobState::Running || j == JobState::Prepare) send(activePrinter().cmd().pause(), "Pausing...");
    else if (j == JobState::Paused) send(activePrinter().cmd().resume(), "Resuming...");
    else if (j == JobState::Finished || j == JobState::Failed) {
      ackedFile = st().file;
      view = View::None;  // force switch to idle
    }
  });
  onClick(btnSecondary, [] {
    JobState j = st().job();
    if (j == JobState::Failed) {
      goTo(Page::Machine);
      return;
    }
    if (j == JobState::Finished) return;
    confirm("Stop this print?", "The print will be cancelled and cannot be resumed.", "Stop print", cRed(),
            [] { send(activePrinter().cmd().stop(), "Stopping print"); });
  });
}

void refreshThumb() {
  if (thumbnailVersion() == shownThumb) return;
  shownThumb = thumbnailVersion();
  const void* src = thumbnailSrc();
  if (src) {
    lv_image_set_src(thumbImg, src);
    // scale to fit 272x272 keeping aspect ratio (256 = 100 %)
    const lv_image_dsc_t* d = (const lv_image_dsc_t*)src;
    uint32_t big = d->header.w > d->header.h ? d->header.w : d->header.h;
    lv_image_set_scale(thumbImg, big ? 256 * 272 / big : 256);
  }
  setVisible(thumbImg, src != nullptr);
  setVisible(thumbPlaceholder, src == nullptr);
}

void refreshJob() {
  {   // filament in use
    const PrinterState& q = st();
    const AmsTray* t = nullptr;
    std::string name;
    bool have = trayInfo(q, q.amsTrayNow, t, name);
    setVisible(usePill, have);
    setVisible(skipBtn, q.job() == JobState::Running || q.job() == JobState::Paused);
    setVisible(jobPathBox, have || !q.ams.empty());
    filamentPathSet(jobPath, q, have ? q.amsTrayNow : -1, q.job() == JobState::Running ? 1 : 0, prof->nozzles);
    if (have) {
      std::string txt = name + "  •  " + (t->present ? t->type : std::string("filament"));
      if (t->remainPct >= 0) txt += "  " + std::to_string(t->remainPct) + "%";
      lv_label_set_text(useLbl, txt.c_str());
      spoolSpinSet(useSpool, t->present ? trayColor(*t) : cMuted(), q.job() == JobState::Running);
    }
  }
  const PrinterState& s = st();
  JobState j = s.job();
  refreshThumb();

  lv_color_t accent = j == JobState::Paused ? cAmber() : j == JobState::Failed ? cRed()
                    : j == JobState::Finished ? cBlue() : cGreen();
  int pct = j == JobState::Finished ? 100 : (s.progress < 0 ? 0 : s.progress);
  lv_bar_set_value(progBar, pct, LV_ANIM_ON);
  lv_obj_set_style_bg_color(progBar, accent, LV_PART_INDICATOR);
  lv_label_set_text_fmt(progPct, "%d%%", pct);
  int layer = j == JobState::Finished ? s.totalLayers : (s.layer < 0 ? 0 : s.layer);
  if (s.totalLayers > 0) lv_label_set_text_fmt(progLayer, "Layer %d / %d", layer, s.totalLayers);
  else lv_label_set_text(progLayer, "");

  lv_label_set_text(jobFile, s.file.empty() ? "Print job" : s.file.c_str());

  const char* stage = stageText(s.stage);
  bool needsUser = j == JobState::Paused && stageNeedsUser(s.stage);
  char hm[8];
  switch (j) {
    case JobState::Prepare:
      lv_label_set_text(jobStage, "Preparing");
      lv_label_set_text(jobBig, stage ? stage : "Getting ready");
      lv_obj_set_style_text_font(jobBig, &lv_font_montserrat_28, 0);
      lv_label_set_text(jobSub, s.remainingMin > 0 ? ("Estimated " + fmtDuration(s.remainingMin)).c_str() : "");
      break;
    case JobState::Running:
    case JobState::Paused: {
      lv_label_set_text(jobStage, j == JobState::Paused ? (stage ? stage : "Paused")
                                                         : (stage ? stage : "Printing"));
      lv_label_set_text(jobBig, fmtDuration(s.remainingMin).c_str());
      lv_obj_set_style_text_font(jobBig, &lv_font_montserrat_40, 0);
      std::string sub = "remaining";
      if (s.remainingMin >= 0 && localTimeHM(s.remainingMin, hm, sizeof hm)) sub += std::string("  •  done at ") + hm;
      lv_label_set_text(jobSub, sub.c_str());
      break;
    }
    case JobState::Finished:
      lv_label_set_text(jobStage, "Finished");
      lv_label_set_text(jobBig, LV_SYMBOL_OK " Print complete");
      lv_obj_set_style_text_font(jobBig, &lv_font_montserrat_28, 0);
      lv_label_set_text(jobSub, "Clear the plate before the next job.");
      break;
    case JobState::Failed:
      lv_label_set_text(jobStage, "Stopped");
      lv_label_set_text(jobBig, LV_SYMBOL_CLOSE " Print failed");
      lv_obj_set_style_text_font(jobBig, &lv_font_montserrat_28, 0);
      lv_label_set_text(jobSub, s.hasError() ? "The printer reported an error." : "The print was cancelled.");
      break;
    default: break;
  }
  lv_obj_set_style_text_color(jobBig, j == JobState::Failed ? cRed() : j == JobState::Finished ? cGreen() : cText(), 0);

  tempChipSet(tempBox[0], s.nozzle, s.nozzleTarget);
  tempChipSet(tempBox[1], s.bed, s.bedTarget);
  tempChipSet(tempBox[2], s.chamber, NAN);
  if (chipFan && s.fanPartPct >= 0) {
    fanSpinnerSet(chipFanSpin, s.fanPartPct);
    lv_label_set_text_fmt(chipFanLbl, "%d%%", s.fanPartPct);
  }
  setVisible(jobSpinner, j == JobState::Prepare);

  // notice replaces the chip row when the user must act
  std::string note;
  lv_color_t noteColor = cAmber();
  bool severeK = false;
  std::string kAlert = s.klipper.isKlipper ? klipperAlertText(s, severeK) : "";
  if (!kAlert.empty()) {
    note = std::string(LV_SYMBOL_WARNING " ") + kAlert + ". Tap for details.";
    noteColor = severeK ? cRed() : cAmber();
  } else if (s.klipper.isKlipper) {
    // nothing: Bambu pause reasons don't apply
  } else if (needsUser) {
    note = std::string(LV_SYMBOL_WARNING " ") + pauseReason(s.stage, s.printError).title + ". Tap here for help.";
  } else if (s.hasError() && j != JobState::Finished) {
    note = LV_SYMBOL_WARNING " " + (s.hms.empty() ? std::string("Printer error") : decodeHms(s.hms[0]).title) +
           ". Tap here for help.";
    noteColor = cRed();
  }
  setVisible(notice, !note.empty());
  setVisible(chipRow, note.empty() && (j == JobState::Running || j == JobState::Paused || j == JobState::Prepare));
  if (!note.empty()) {
    lv_label_set_text(noticeLbl, note.c_str());
    lv_obj_set_style_bg_color(notice, noteColor, 0);
  }
  int lvl = s.speedLevel >= 1 && s.speedLevel <= 4 ? s.speedLevel : 2;
  lv_label_set_text_fmt(chipSpeedLbl, LV_SYMBOL_SHUFFLE " %s", kSpeedNames[lvl]);
  lv_label_set_text(chipLightLbl, s.chamberLight == 1 ? "On" : "Off");
  lightBulbSet(chipBulb, s.chamberLight);

  // buttons per state
  switch (j) {
    case JobState::Running:
    case JobState::Prepare:
      lv_label_set_text(btnPrimaryLbl, LV_SYMBOL_PAUSE "  Pause");
      lv_obj_set_style_bg_color(btnPrimary, cAmber(), 0);
      lv_label_set_text(btnSecondaryLbl, LV_SYMBOL_STOP "  Stop");
      lv_obj_set_style_bg_color(btnSecondary, cRed(), 0);
      setVisible(btnSecondary, true);
      break;
    case JobState::Paused:
      lv_label_set_text(btnPrimaryLbl, LV_SYMBOL_PLAY "  Resume");
      lv_obj_set_style_bg_color(btnPrimary, cGreen(), 0);
      lv_label_set_text(btnSecondaryLbl, LV_SYMBOL_STOP "  Stop");
      lv_obj_set_style_bg_color(btnSecondary, cRed(), 0);
      setVisible(btnSecondary, true);
      break;
    case JobState::Finished:
      lv_label_set_text(btnPrimaryLbl, LV_SYMBOL_OK "  Done");
      lv_obj_set_style_bg_color(btnPrimary, cBlue(), 0);
      setVisible(btnSecondary, false);
      break;
    case JobState::Failed:
      lv_label_set_text(btnPrimaryLbl, LV_SYMBOL_OK "  Done");
      lv_obj_set_style_bg_color(btnPrimary, cBlue(), 0);
      lv_label_set_text(btnSecondaryLbl, LV_SYMBOL_LIST "  Details");
      lv_obj_set_style_bg_color(btnSecondary, cCard2(), 0);
      setVisible(btnSecondary, true);
      break;
    default: break;
  }
  setEnabled(btnPrimary, online());
  setEnabled(btnSecondary, online());
}

View pickView() {
  if (!online() || st().reports == 0) return View::Offline;
  JobState j = st().job();
  if (j == JobState::Running || j == JobState::Paused || j == JobState::Prepare) return View::Job;
  if ((j == JobState::Finished || j == JobState::Failed) && st().file != ackedFile) return View::Job;
  return View::Idle;
}

}  // namespace

void homeBuild(lv_obj_t* page) {
  view = View::None;
  idleAmsSig = 0;
  shownThumb = UINT32_MAX;
  lastResultFile.clear();
  buildOffline(page);
  buildIdle(page);
  buildJob(page);
  setVisible(vOffline, false);
  setVisible(vIdle, false);
  setVisible(vJob, false);
}

void homeRefresh() {
  static int lastPrinterIdx = -1;
  int curIdx = printers().hasAny() ? printers().activeIndex() : -1;
  if (curIdx != lastPrinterIdx) {
    lastPrinterIdx = curIdx;
    shownThumb = UINT32_MAX;
    idleAmsSig = 0;
    lastResultFile.clear();
    ackedFile.clear();
    view = View::None;
  }
  // remember the last result for the idle card
  JobState j = st().job();
  if ((j == JobState::Finished || j == JobState::Failed) && !st().file.empty()) {
    lastResultFile = st().file;
    lastResultText = j == JobState::Finished ? LV_SYMBOL_OK " Finished" : LV_SYMBOL_CLOSE " Failed / cancelled";
    lastResultColor = j == JobState::Finished ? cGreen() : cRed();
  }

  View v = pickView();
  if (v != view) {
    view = v;
    setVisible(vOffline, v == View::Offline);
    setVisible(vIdle, v == View::Idle);
    setVisible(vJob, v == View::Job);
  }
  if (v == View::Offline) refreshOffline();
  else if (v == View::Idle) refreshIdle();
  else refreshJob();
}

}  // namespace ui
