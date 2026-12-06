// Machine: Fans & lights | Speed | Info | Health
#include <cmath>
#include <cstdio>

#include "platform.h"
#include "file_service.h"
#include "settings.h"
#include "ui_internal.h"
#include "hms.h"
#include "profiles.h"

namespace ui {
namespace {

constexpr int kSecs = 8;
lv_obj_t* secs[kSecs];
lv_obj_t* segMachine;
int section = 0;

// ---------------------------------------------------------- fans & lights
struct FanRow { Fan fan; lv_obj_t *slider, *value, *spinner; };
std::vector<FanRow> fans;
lv_obj_t *swChamber = nullptr, *swWork = nullptr;

void addFan(lv_obj_t* parent, const char* name, const char* hint, Fan f) {
  lv_obj_t* row = box(parent, kContentW - 28, 64);
  lv_obj_t* sp = fanSpinner(row, 52);
  lv_obj_align(sp, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* n = label(row, name, &lv_font_montserrat_16, cText());
  lv_obj_align(n, LV_ALIGN_TOP_LEFT, 66, 6);
  lv_obj_t* h = label(row, hint, &lv_font_montserrat_14, cMuted());
  lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 66, -8);
  lv_obj_t* s = lv_slider_create(row);
  lv_obj_set_size(s, 240, 14);
  lv_slider_set_range(s, 0, 100);
  lv_obj_align(s, LV_ALIGN_RIGHT_MID, -90, 0);
  lv_obj_t* v = label(row, "--", &lv_font_montserrat_20, cText());
  lv_obj_set_width(v, 70);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
  fans.push_back({f, s, v, sp});
  onEvent(s, LV_EVENT_VALUE_CHANGED, [v, s](lv_event_t*) { lv_label_set_text_fmt(v, "%d%%", (int)lv_slider_get_value(s)); });
  onEvent(s, LV_EVENT_RELEASED, [f, s, sp](lv_event_t*) {
    int pct = (int)lv_slider_get_value(s);
    char t[32];
    snprintf(t, sizeof t, "Fan set to %d%%", pct);
    if (send(activePrinter().cmd().fan(f, pct), t)) {
      PrinterState& mut = activePrinter().state();
      if (f == Fan::Part) mut.fanPartPct = pct;
      else if (f == Fan::Aux) mut.fanAuxPct = pct;
      else mut.fanChamberPct = pct;
      fanSpinnerSet(sp, pct);
    }
  });
}

lv_obj_t* addSwitch(lv_obj_t* parent, const char* name, const char* node) {
  lv_obj_t* row = box(parent, kContentW - 28, 56);
  lv_obj_t* n = label(row, name, &lv_font_montserrat_16, cText());
  lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* sw = lv_switch_create(row);
  lv_obj_set_size(sw, 76, 40);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw, node](lv_event_t*) {
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (send(activePrinter().cmd().light(on, node), on ? "Light on" : "Light off")) {
      PrinterState& mut = activePrinter().state();
      if (!strcmp(node, "work_light")) mut.workLight = on ? 1 : 0;
      else mut.chamberLight = on ? 1 : 0;
    }
  });
  return sw;
}

void buildFans(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 4, 0);
  addFan(c, "Part cooling fan", "Cools the printed layer", Fan::Part);
  if (prof->auxFan) addFan(c, "Aux fan", "Side fan for extra cooling", Fan::Aux);
  if (prof->chamberFan) addFan(c, "Chamber fan", "Exhaust; lower for ABS/ASA", Fan::Chamber);
  if (prof->chamberLight || prof->openFrame) swChamber = addSwitch(c, prof->openFrame ? "Light" : "Chamber light", "chamber_light");
  if (prof->workLight) swWork = addSwitch(c, "Work light", "work_light");
}

void refreshFans() {
  const PrinterState& s = st();
  for (FanRow& r : fans) {
    int pct = r.fan == Fan::Part ? s.fanPartPct : r.fan == Fan::Aux ? s.fanAuxPct : s.fanChamberPct;
    if (pct >= 0) fanSpinnerSet(r.spinner, pct);
    if (pct >= 0 && !lv_obj_has_state(r.slider, LV_STATE_PRESSED)) {
      lv_slider_set_value(r.slider, pct, LV_ANIM_OFF);
      lv_label_set_text_fmt(r.value, "%d%%", pct);
    }
    setEnabled(r.slider, online());
  }
  auto sync = [](lv_obj_t* sw, int v) {
    if (!sw || v < 0) return;
    if (v) lv_obj_add_state(sw, LV_STATE_CHECKED);
    else lv_obj_remove_state(sw, LV_STATE_CHECKED);
  };
  sync(swChamber, s.chamberLight);
  sync(swWork, s.workLight);
}

// ---------------------------------------------------------- speed
lv_obj_t* speedTiles[4];
lv_obj_t* speedNote;
struct SpeedInfo { const char* name; const char* pct; const char* hint; };
const SpeedInfo kSpeeds[] = {
  {"Silent", "50%", "Quietest, slowest"},
  {"Standard", "100%", "Normal quality"},
  {"Sport", "124%", "Faster, a bit louder"},
  {"Ludicrous", "166%", "Fastest, may cost quality"},
};

void buildSpeed(lv_obj_t* sec) {
  lv_obj_t* grid = box(sec, kContentW, kContentH - 60);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(grid, 12, 0);
  for (int i = 0; i < 4; i++) {
    lv_obj_t* t = lv_button_create(grid);
    lv_obj_set_size(t, (kContentW - 12) / 2, 132);
    lv_obj_set_style_bg_color(t, cCard(), 0);
    lv_obj_set_style_radius(t, 14, 0);
    lv_obj_set_style_shadow_width(t, 0, 0);
    lv_obj_set_style_border_color(t, cBlue(), 0);
    lv_obj_t* n = label(t, kSpeeds[i].name, &lv_font_montserrat_20, cText());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 6, 6);
    lv_obj_t* p = label(t, kSpeeds[i].pct, &lv_font_montserrat_40, cBlue());
    lv_obj_align(p, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_t* h = label(t, kSpeeds[i].hint, &lv_font_montserrat_14, cMuted());
    lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 6, -6);
    speedTiles[i] = t;
    onClick(t, [i] {
      char m[40];
      snprintf(m, sizeof m, "Speed: %s", kSpeeds[i].name);
      send(activePrinter().cmd().speed(i + 1), m);
    });
  }
  speedNote = label(grid, "Speed modes apply to the running print.", &lv_font_montserrat_14, cMuted());
}

void refreshSpeed() {
  int lvl = st().speedLevel;
  bool printing = st().job() == JobState::Running || st().job() == JobState::Paused;
  for (int i = 0; i < 4; i++) {
    lv_obj_set_style_border_width(speedTiles[i], lvl == i + 1 ? 3 : 0, 0);
    setEnabled(speedTiles[i], online() && printing);
  }
  lv_label_set_text(speedNote, printing ? "Tap a mode to change the running print's speed."
                                        : "Speed modes can be changed while a print is running.");
}

// ---------------------------------------------------------- info
lv_obj_t* infoLeft;
lv_obj_t* infoRight;

void buildInfo(lv_obj_t* sec) {
  lv_obj_t* a = card(sec, (kContentW - 12) / 2, kContentH - 60);
  label(a, "Printer", &lv_font_montserrat_14, cMuted());
  infoLeft = label(a, "", &lv_font_montserrat_14, cText());
  lv_obj_set_width(infoLeft, (kContentW - 12) / 2 - 28);
  lv_label_set_long_mode(infoLeft, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(infoLeft, 6, 0);
  lv_obj_align(infoLeft, LV_ALIGN_TOP_LEFT, 0, 24);
  lv_obj_add_flag(a, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* b = card(sec, (kContentW - 12) / 2, kContentH - 60);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(b, "Connection & firmware", &lv_font_montserrat_14, cMuted());
  infoRight = label(b, "", &lv_font_montserrat_14, cText());
  lv_obj_set_width(infoRight, (kContentW - 12) / 2 - 28);
  lv_label_set_long_mode(infoRight, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(infoRight, 6, 0);
  lv_obj_align(infoRight, LV_ALIGN_TOP_LEFT, 0, 24);
  lv_obj_t* r = button(b, LV_SYMBOL_REFRESH "  Refresh", cCard2(), 150, 44);
  lv_obj_align(r, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(r, [] {
    send(activePrinter().cmd().getVersion());
    send(activePrinter().cmd().pushAll(), "Refreshing");
  });
}

void refreshInfo() {
  const PrinterState& s = st();
  PrinterSlot& slot = printers().active();
  BuildVolume v = buildVolume(prof->model);
  char vol[48];
  snprintf(vol, sizeof vol, "%d x %d x %d mm%s", v.x, v.y, v.z, v.bedSlinger ? " (bed slinger)" : " (CoreXY)");
  std::string feats;
  auto add = [&](bool on, const char* f) { if (on) feats += std::string(feats.empty() ? "" : ", ") + f; };
  add(!prof->openFrame, "enclosed");
  add(prof->chamberHeat, "chamber heating");
  add(prof->nozzles >= 2, "dual nozzle");
  add(prof->toolChanger, "tool changer");
  add(prof->laserModule, "laser / cutter modules");
  add(hasMicroLidar(prof->model), "micro lidar");
  add(prof->auxFan, "aux fan");
  add(prof->chamberFan, "chamber fan");
  std::string ams;
  for (size_t i = 0; i < s.ams.size(); i++)
    ams += std::string(i ? ", " : "") + amsUnitName(s, (int)i) + " " + amsKindName(s.ams[i].kind);
  const char* cam = prof->camera == CameraKind::Jpeg6000 ? "JPEG stream (shown on the panel)"
                  : prof->camera == CameraKind::Rtsps ? "RTSPS video (external camera on the panel)" : "none";
  std::string l = "Name: " + slot.cfg.name +
                  "\nModel: " + std::string(prof->model) + (prof->verified ? "" : "  (profile unverified)") +
                  "\nSerial: " + slot.cfg.serial +
                  "\nNozzle: " + (s.nozzleDiameter.empty() ? "--" : s.nozzleDiameter + " mm") +
                  (s.nozzleType.empty() ? "" : "  " + s.nozzleType) + "   max " + std::to_string(prof->maxNozzleC) + "°C" +
                  "\nBed max: " + std::to_string(prof->maxBedC) + "°C" +
                  "\nBuild volume: " + vol +
                  "\nCamera: " + cam + (slot.cfg.camUrl.empty() ? "" : "\nExternal camera: " + slot.cfg.camUrl) +
                  "\nFeatures: " + (feats.empty() ? "--" : feats) +
                  "\nAMS: " + (ams.empty() ? "none" : ams);
  lv_label_set_text(infoLeft, l.c_str());

  LinkStatus ls = slot.link.status();
  const char* st_ = ls == LinkStatus::Online ? "Online (LAN MQTT)" : ls == LinkStatus::Connecting ? "Connecting..."
                  : ls == LinkStatus::AuthFailed ? "Access code rejected - check LAN mode / code" : ls == LinkStatus::NoWifi ? "Panel Wi-Fi down" : "Off";
  uint32_t age = slot.link.msSinceReport() / 1000;
  char b[96];
  snprintf(b, sizeof b, "Last update: %s", age < 2 ? "just now" : (std::to_string(age) + " s ago").c_str());
  std::string r = std::string("Status: ") + st_ + "\n" + b + "\nIP: " + slot.cfg.host +
                  "\nPrinter Wi-Fi: " + (s.wifi.empty() ? "--" : s.wifi) + "\n";
  for (const FirmwareModule& m : s.firmware) {
    if (m.version.empty()) continue;
    std::string n = m.product.empty() ? m.name : m.product;
    r += n + ":  " + m.version + "\n";
  }
  if (s.firmware.empty()) r += "Firmware: waiting for version info...";
  lv_label_set_text(infoRight, r.c_str());
}

// ---------------------------------------------------------- health
lv_obj_t *healthSummary, *healthList;
uint32_t healthSig = 0;

lv_obj_t* qrSmall(lv_obj_t* parent, const std::string& url, int size) {
  lv_obj_t* qb = lv_obj_create(parent);
  lv_obj_set_size(qb, size + 8, size + 8);
  lv_obj_set_style_bg_color(qb, lv_color_white(), 0);
  lv_obj_set_style_radius(qb, 6, 0);
  lv_obj_set_style_border_width(qb, 0, 0);
  lv_obj_set_style_pad_all(qb, 4, 0);
  lv_obj_remove_flag(qb, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_t* q = lv_qrcode_create(qb);
  lv_qrcode_set_size(q, size);
  lv_qrcode_set_dark_color(q, lv_color_black());
  lv_qrcode_set_light_color(q, lv_color_white());
  lv_qrcode_update(q, url.c_str(), (uint32_t)url.size());
  lv_obj_center(q);
  return qb;
}

void buildHealth(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  healthSummary = label(c, "", &lv_font_montserrat_20, cText());
  healthList = box(c, kContentW - 28, kContentH - 60 - 28 - 70);
  lv_obj_align(healthList, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_flex_flow(healthList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(healthList, 8, 0);
  lv_obj_add_flag(healthList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(healthList, LV_DIR_VER);
  lv_obj_t* note = label(c, "Scan a code with your phone to open the Bambu Lab wiki page for that error. Tap a row for actions.",
                         &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(note, kContentW - 28);
  lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
  lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void healthRow(const std::string& title, const std::string& sub, const std::string& fix, const std::string& url,
               lv_color_t sev) {
  lv_obj_t* r = lv_obj_create(healthList);
  lv_obj_set_size(r, kContentW - 40, 104);
  lv_obj_set_style_bg_color(r, cCard2(), 0);
  lv_obj_set_style_border_width(r, 0, 0);
  lv_obj_set_style_radius(r, 12, 0);
  lv_obj_set_style_pad_all(r, 8, 0);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* bar = lv_obj_create(r);
  lv_obj_set_size(bar, 6, 86);
  lv_obj_set_style_bg_color(bar, sev, 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_radius(bar, 3, 0);
  lv_obj_align(bar, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
  int tw = kContentW - 40 - 16 - 16 - 104;
  lv_obj_t* t = label(r, title.c_str(), &lv_font_montserrat_16, cText());
  lv_obj_set_width(t, tw);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 16, 0);
  lv_obj_t* sb = label(r, sub.c_str(), &lv_font_montserrat_14, sev);
  lv_obj_align(sb, LV_ALIGN_TOP_LEFT, 16, 24);
  lv_obj_t* f = label(r, fix.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(f, tw);
  lv_label_set_long_mode(f, LV_LABEL_LONG_WRAP);
  lv_obj_set_height(f, 38);
  lv_obj_align(f, LV_ALIGN_TOP_LEFT, 16, 46);
  if (!url.empty()) {
    lv_obj_t* q = qrSmall(r, url, 80);
    lv_obj_align(q, LV_ALIGN_RIGHT_MID, 0, 0);
  }
  onClick(r, [] { errorDialog(printers().activeIndex()); });
}

void refreshHealth() {
  const PrinterState& s = st();
  uint32_t sig = 7 + (uint32_t)s.printError * 31 + (uint32_t)s.hms.size() * 131 + printers().activeIndex();
  for (const std::string& h : s.hms)
    for (char ch : h) sig = sig * 31 + ch;
  if (sig == healthSig) return;
  healthSig = sig;
  lv_obj_clean(healthList);
  if (!s.hasError()) {
    lv_label_set_text(healthSummary, LV_SYMBOL_OK "  No alerts");
    lv_obj_set_style_text_color(healthSummary, cGreen(), 0);
    lv_obj_t* l = label(healthList, "The printer reports no errors or HMS warnings.", &lv_font_montserrat_16, cMuted());
    (void)l;
    return;
  }
  int n = (int)s.hms.size() + (s.printError ? 1 : 0);
  lv_label_set_text_fmt(healthSummary, LV_SYMBOL_WARNING "  %d alert%s", n, n == 1 ? "" : "s");
  lv_obj_set_style_text_color(healthSummary, cRed(), 0);
  if (s.printError) {
    char code[16];
    snprintf(code, sizeof code, "%04lX-%04lX", ((unsigned long)s.printError >> 16) & 0xFFFF,
             (unsigned long)s.printError & 0xFFFF);
    PauseReason pr = pauseReason(s.stage, s.printError);
    healthRow(pr.title.empty() ? "Print error" : pr.title, std::string("Error code ") + code,
              pr.fix.empty() ? "See the wiki page for this code." : pr.fix,
              "https://wiki.bambulab.com/en/hms/error-code", cRed());
  }
  for (const std::string& h : s.hms) {
    HmsInfo hi = decodeHms(h);
    lv_color_t c = hi.severity <= 1 ? cRed() : hi.severity == 2 ? cAmber() : cBlue();
    healthRow(hi.title, hi.moduleName + "  •  " + hmsSeverityName(hi.severity) + "  •  HMS_" + hi.code, hi.fix, hi.url, c);
  }
}

// ---------------------------------------------------------- graph
lv_obj_t *chart, *legendN, *legendB, *legendC, *graphNote;
lv_chart_series_t *serN, *serB, *serC;

void buildGraph(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  legendN = label(c, "", &lv_font_montserrat_16, lv_color_hex(0xF97316));
  legendB = label(c, "", &lv_font_montserrat_16, cBlue());
  lv_obj_align(legendB, LV_ALIGN_TOP_LEFT, 180, 0);
  legendC = label(c, "", &lv_font_montserrat_16, cGreen());
  lv_obj_align(legendC, LV_ALIGN_TOP_LEFT, 340, 0);
  graphNote = label(c, "Last 10 minutes", &lv_font_montserrat_14, cMuted());
  lv_obj_align(graphNote, LV_ALIGN_TOP_RIGHT, 0, 2);
  chart = lv_chart_create(c);
  lv_obj_set_size(chart, kContentW - 28 - 44, kContentH - 60 - 28 - 40);
  lv_obj_align(chart, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(chart, Activity::kTempPoints);
  lv_chart_set_div_line_count(chart, 5, 7);
  lv_obj_set_style_bg_color(chart, cCard(), 0);
  lv_obj_set_style_border_width(chart, 0, 0);
  lv_obj_set_style_line_color(chart, cCard2(), LV_PART_MAIN);
  lv_obj_set_style_size(chart, 0, 0, LV_PART_INDICATOR);  // no point dots
  lv_obj_set_style_line_width(chart, 3, LV_PART_ITEMS);
  serN = lv_chart_add_series(chart, lv_color_hex(0xF97316), LV_CHART_AXIS_PRIMARY_Y);
  serB = lv_chart_add_series(chart, cBlue(), LV_CHART_AXIS_PRIMARY_Y);
  serC = prof->openFrame ? nullptr : lv_chart_add_series(chart, cGreen(), LV_CHART_AXIS_PRIMARY_Y);
  // y-axis labels drawn as plain labels (0 / mid / max), updated with the range
  for (int i = 0; i < 3; i++) {
    lv_obj_t* l = label(c, "", &lv_font_montserrat_14, cMuted());
    lv_obj_set_user_data(l, (void*)(intptr_t)i);
  }
}

void refreshGraph() {
  const auto& t = act().temps();
  const PrinterState& s = st();
  lv_label_set_text(legendN, ("Nozzle " + fmtTemp(s.nozzle)).c_str());
  lv_label_set_text(legendB, ("Bed " + fmtTemp(s.bed)).c_str());
  lv_label_set_text(legendC, prof->openFrame ? "" : ("Chamber " + fmtTemp(s.chamber)).c_str());
  float maxV = 60;
  for (const TempSample& p : t) {
    if (!std::isnan(p.nozzle) && p.nozzle > maxV) maxV = p.nozzle;
    if (!std::isnan(p.bed) && p.bed > maxV) maxV = p.bed;
  }
  int top = ((int)maxV / 50 + 1) * 50;
  lv_chart_set_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, top);
  int n = Activity::kTempPoints, off = n - (int)t.size();
  for (int i = 0; i < n; i++) {
    bool have = i >= off;
    const TempSample* p = have ? &t[i - off] : nullptr;
    auto v = [](float f) { return std::isnan(f) ? LV_CHART_POINT_NONE : (int32_t)lroundf(f); };
    lv_chart_set_value_by_id(chart, serN, i, p ? v(p->nozzle) : LV_CHART_POINT_NONE);
    lv_chart_set_value_by_id(chart, serB, i, p ? v(p->bed) : LV_CHART_POINT_NONE);
    if (serC) lv_chart_set_value_by_id(chart, serC, i, p ? v(p->chamber) : LV_CHART_POINT_NONE);
  }
  lv_chart_refresh(chart);
  // axis labels
  lv_obj_t* c = lv_obj_get_parent(chart);
  uint32_t cnt = lv_obj_get_child_count(c);
  int k = 0;
  for (uint32_t i = 0; i < cnt; i++) {
    lv_obj_t* o = lv_obj_get_child(c, i);
    if (o == chart || o == legendN || o == legendB || o == legendC || o == graphNote) continue;
    int which = k++;
    int val = which == 0 ? top : which == 1 ? top / 2 : 0;
    lv_label_set_text_fmt(o, "%d", val);
    int y = 40 + (int)((kContentH - 60 - 28 - 40) * (which / 2.0f)) - 8;
    lv_obj_set_pos(o, 0, y);
  }
}

// ---------------------------------------------------------- history
lv_obj_t *statJobs, *statOk, *statHours, *histList;
size_t histShown = (size_t)-1;

lv_obj_t* stat(lv_obj_t* parent, const char* name, lv_obj_t** value) {
  lv_obj_t* c = card(parent, (kContentW - 24) / 3, 96);
  label(c, name, &lv_font_montserrat_14, cMuted());
  *value = label(c, "--", &lv_font_montserrat_28, cText());
  lv_obj_align(*value, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  return c;
}

void buildHistory(lv_obj_t* sec) {
  lv_obj_t* row = box(sec, kContentW, 96);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(row, 12, 0);
  stat(row, "Prints", &statJobs);
  stat(row, "Success rate", &statOk);
  stat(row, "Print hours", &statHours);
  histList = card(sec, kContentW, kContentH - 60 - 108);
  lv_obj_align(histList, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_add_flag(histList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(histList, LV_DIR_VER);
  lv_obj_set_flex_flow(histList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(histList, 6, 0);
}

struct HistPic {
  std::vector<uint8_t> png;
  lv_image_dsc_t dsc;
};
struct HistRow {
  std::vector<std::string> candidates;
  lv_obj_t *img, *ph, *reprint;
  std::string found;
  bool done = false;
};
std::vector<HistRow> histRows;
uint32_t histThumbs = 0;

void histFill() {
  for (HistRow& h : histRows) {
    if (h.done) continue;
    bool pending = false;
    for (const std::string& c : h.candidates) {
      FileThumb t;
      if (!files().thumb(c, t)) { pending = true; break; }
      if (t.ok && (!t.png.empty() || t.plates > 0)) {
        h.found = c;
        if (t.png.size() > 33) {
          HistPic* hp = new HistPic();
          hp->png = t.png;
          memset(&hp->dsc, 0, sizeof hp->dsc);
          hp->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
          hp->dsc.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
          const uint8_t* p = hp->png.data();
          hp->dsc.header.w = (uint32_t)p[16] << 24 | (uint32_t)p[17] << 16 | (uint32_t)p[18] << 8 | p[19];
          hp->dsc.header.h = (uint32_t)p[20] << 24 | (uint32_t)p[21] << 16 | (uint32_t)p[22] << 8 | p[23];
          hp->dsc.data = hp->png.data();
          hp->dsc.data_size = hp->png.size();
          lv_image_set_src(h.img, &hp->dsc);
          uint32_t big = hp->dsc.header.w > hp->dsc.header.h ? hp->dsc.header.w : hp->dsc.header.h;
          lv_image_set_scale(h.img, big ? 256 * 62 / big : 256);
          onEvent(h.img, LV_EVENT_DELETE, [hp](lv_event_t*) {
            lv_image_cache_drop(&hp->dsc);
            delete hp;
          });
          setVisible(h.img, true);
          setVisible(h.ph, false);
        }
        break;
      }
    }
    if (pending) continue;
    h.done = true;
    if (h.found.empty()) {
      lv_obj_clean(h.ph);
      lv_obj_center(label(h.ph, LV_SYMBOL_FILE, &lv_font_montserrat_28, cMuted()));
    }
    setEnabled(h.reprint, !h.found.empty() && online() && !st().isPrinting());
  }
}

void refreshHistory() {
  Activity& a = act();
  lv_label_set_text_fmt(statJobs, "%u", (unsigned)a.totalJobs());
  if (a.totalJobs()) lv_label_set_text_fmt(statOk, "%u%%", (unsigned)(a.okJobs() * 100 / a.totalJobs()));
  else lv_label_set_text(statOk, "--");
  char h[16];
  snprintf(h, sizeof h, "%.1f h", a.printHours());
  lv_label_set_text(statHours, h);
  uint32_t tv = files().thumbsVersion();
  if (tv != histThumbs) {
    histThumbs = tv;
    histFill();
  }
  size_t sig = a.history().size() * 1000 + (size_t)printers().activeIndex();
  if (histShown == sig) return;
  histShown = sig;
  lv_obj_clean(histList);
  histRows.clear();
  if (a.history().empty()) {
    label(histList, "Finished and failed prints on this printer are listed here.", &lv_font_montserrat_16, cMuted());
    return;
  }
  std::vector<std::pair<std::string, uint64_t>> want;
  for (auto it = a.history().rbegin(); it != a.history().rend(); ++it) {
    lv_obj_t* r = lv_obj_create(histList);
    lv_obj_set_size(r, kContentW - 28, 78);
    lv_obj_set_style_bg_color(r, cCard2(), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_radius(r, 10, 0);
    lv_obj_set_style_pad_all(r, 6, 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* pic = lv_obj_create(r);
    lv_obj_set_size(pic, 66, 66);
    lv_obj_set_style_bg_color(pic, cCard(), 0);
    lv_obj_set_style_border_width(pic, 0, 0);
    lv_obj_set_style_radius(pic, 8, 0);
    lv_obj_set_style_pad_all(pic, 0, 0);
    lv_obj_remove_flag(pic, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_align(pic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* ph = box(pic, 66, 66);
    lv_obj_t* sp = lv_spinner_create(ph);
    lv_obj_set_size(sp, 24, 24);
    lv_obj_center(sp);
    lv_obj_t* img = lv_image_create(pic);
    lv_obj_set_size(img, 66, 66);
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CENTER);
    setVisible(img, false);

    lv_obj_t* f = label(r, it->file.c_str(), &lv_font_montserrat_16, cText());
    lv_label_set_long_mode(f, LV_LABEL_LONG_DOT);
    lv_obj_set_width(f, 330);
    lv_obj_align(f, LV_ALIGN_TOP_LEFT, 78, 4);
    // status chip
    std::string chip = it->success ? LV_SYMBOL_OK " Finished" : LV_SYMBOL_CLOSE " Failed";
    if (!it->success && it->progress > 0) chip += " at " + std::to_string(it->progress) + "%";
    lv_obj_t* c = label(r, chip.c_str(), &lv_font_montserrat_14, lv_color_white());
    lv_obj_set_style_bg_color(c, it->success ? lv_color_hex(0x15803d) : lv_color_hex(0xb91c1c), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, 8, 0);
    lv_obj_set_style_pad_hor(c, 8, 0);
    lv_obj_set_style_pad_ver(c, 2, 0);
    lv_obj_align(c, LV_ALIGN_BOTTOM_LEFT, 78, -4);
    std::string meta = fmtDuration((int)it->durationMin);
    int plate = plateFromGcodeFile(it->gcodeFile);
    if (!it->gcodeFile.empty()) meta += "  •  plate " + std::to_string(plate);
    if (it->totalLayers > 0) meta += "  •  " + std::to_string(it->totalLayers) + " layers";
    meta += "  •  " + fmtEpoch(it->endEpoch);
    lv_obj_t* m = label(r, meta.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_align_to(m, c, LV_ALIGN_OUT_RIGHT_MID, 10, 0);
    lv_obj_t* rp = button(r, LV_SYMBOL_REFRESH "  Reprint", cBlue(), 130, 48, &lv_font_montserrat_14);
    lv_obj_align(rp, LV_ALIGN_RIGHT_MID, 0, 0);
    setEnabled(rp, false);
    HistRow row;
    row.candidates = jobFileCandidates(it->file, it->gcodeFile);
    row.img = img;
    row.ph = ph;
    row.reprint = rp;
    histRows.push_back(row);
    size_t idx = histRows.size() - 1;
    onClick(rp, [idx] {
      if (idx < histRows.size() && !histRows[idx].found.empty()) openFilePath(histRows[idx].found);
    });
    for (const std::string& cand : row.candidates) want.push_back({cand, 0});
  }
  files().requestThumbs(want);
  histFill();
}

// ---------------------------------------------------------- logs
lv_obj_t *logList, *logSeg;
int logFilter = 0;          // 0 all, 1 problems, 2 prints, 3 AMS & tools
size_t logShown = (size_t)-1;

bool logMatch(const Event& e) {
  switch (logFilter) {
    case 1: return e.severity == Severity::Error || e.severity == Severity::Warning;
    case 2: return e.kind == EventKind::JobStarted || e.kind == EventKind::JobPaused || e.kind == EventKind::JobResumed ||
                   e.kind == EventKind::JobFinished || e.kind == EventKind::JobFailed || e.kind == EventKind::LayerPause;
    case 3: return e.kind == EventKind::AmsChange || e.kind == EventKind::Info || e.kind == EventKind::MaintenanceDue ||
                   e.kind == EventKind::BedCool;
    default: return true;
  }
}

void buildLogs(lv_obj_t* sec) {
  static const char* fmap[] = {"All", "Problems", "Prints", "AMS & tools", ""};
  logSeg = segmented(sec, fmap, kContentW - 140, 44);
  onEvent(logSeg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    logFilter = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    logShown = (size_t)-1;
  });
  lv_obj_t* clr = button(sec, LV_SYMBOL_TRASH "  Clear", cCard2(), 128, 44);
  lv_obj_align(clr, LV_ALIGN_TOP_RIGHT, 0, 0);
  onClick(clr, [] {
    confirm("Clear log?", "Removes the event log of this printer. Print history and stats are kept.", "Clear", cRed(), [] {
      act().clearEvents();
      logShown = (size_t)-1;
    });
  });
  logList = card(sec, kContentW, kContentH - 60 - 54);
  lv_obj_align(logList, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_add_flag(logList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(logList, LV_DIR_VER);
  lv_obj_set_flex_flow(logList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(logList, 2, 0);
}

void refreshLogs() {
  const auto& ev = act().events();
  size_t sig = ev.size() * 100 + logFilter * 10 + (size_t)printers().activeIndex() + (ev.empty() ? 0 : ev.back().uptime) * 7;
  if (sig == logShown) return;
  logShown = sig;
  lv_obj_clean(logList);
  int n = 0;
  for (auto it = ev.rbegin(); it != ev.rend(); ++it) {
    if (!logMatch(*it)) continue;
    lv_obj_t* r = box(logList, kContentW - 28, 34);
    lv_obj_t* ic = label(r, eventSymbol(it->kind), &lv_font_montserrat_16, severityColor(it->severity));
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* when = label(r, fmtWhen(*it).c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(when, 110);
    lv_obj_align(when, LV_ALIGN_LEFT_MID, 28, 0);
    lv_obj_t* t = label(r, it->text.c_str(), &lv_font_montserrat_14, cText());
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_width(t, kContentW - 28 - 150);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 142, 0);
    n++;
  }
  if (!n) label(logList, logFilter ? "Nothing in this filter yet." : "Events from this printer appear here.", &lv_font_montserrat_16, cMuted());
}

// ---------------------------------------------------------- care (maintenance)
struct CareRow { lv_obj_t *bar, *hours, *state; size_t item; };
std::vector<CareRow> careRows;

// Which items apply to this printer, and how to do them (per model family).
bool careApplies(const std::string& n) {
  if (n.find("carbon") != std::string::npos) return !prof->openFrame;        // enclosed printers have a filter
  if (n.find("Lubricate") != std::string::npos) return true;
  return true;
}
std::string careGuide(const std::string& n) {
  std::string m = prof->model;
  bool a = m.rfind("A1", 0) == 0 || m == "A2L";
  bool h2 = m.rfind("H2", 0) == 0;
  if (n == "Clean build plate")
    return "Wash the plate with warm water and dish soap, rinse, dry. No touching the print surface with fingers. "
           "Smooth PEI / textured plates: IPA between prints is fine.";
  if (n == "Clean nozzle and wiper")
    return "Heat the nozzle, wipe it with a brass brush. Remove filament stuck on the silicone wiper " +
           std::string(h2 ? "and the nozzle cleaning brush at the back of the bed." : "next to the purge chute.");
  if (n.find("Lubricate") != std::string::npos)
    return a ? "Wipe the linear rails (X, Y, Z) and apply a thin film of the supplied grease; move each axis by hand to spread it."
             : h2 ? "Clean the linear rails and Z lead screws, then apply a little grease to the Z screws only."
                  : "Carbon rods need no oil: wipe them with a dry cloth. Grease the Z lead screws lightly.";
  if (n == "Check belt tension")
    return a ? "Run the belt tension check from the printer screen (A1 has auto tensioning on the Y axis)."
             : "Loosen the motor screws, let the springs set tension, tighten again; then run vibration compensation.";
  if (n == "Check the filament cutter")
    return "Unload filament, check the cutter lever on the toolhead moves freely and cuts cleanly; replace the blade if "
           "filament is not cut through.";
  if (n == "Replace AMS desiccant")
    return "Swap or dry the desiccant packs in every AMS when humidity stays high. AMS 2 Pro / HT can dry themselves.";
  if (n.find("carbon") != std::string::npos)
    return h2 ? "Replace the activated carbon / HEPA filter at the back of the H2 when prints with ABS / ASA smell more."
              : "Replace the activated carbon filter at the back (X1 / P1S) about every 3 months of regular use.";
  return "Follow the Bambu Lab wiki for your model.";
}
std::string careWikiUrl() {
  std::string m = prof->model;
  if (m == "A1 mini") return "https://wiki.bambulab.com/en/a1-mini";
  if (m.rfind("A1", 0) == 0 || m == "A2L") return "https://wiki.bambulab.com/en/a1";
  if (m.rfind("H2", 0) == 0) return "https://wiki.bambulab.com/en/h2";
  if (m.rfind("P1", 0) == 0 || m == "P2S") return "https://wiki.bambulab.com/en/p1";
  return "https://wiki.bambulab.com/en/x1";
}
void careHow(size_t i) {
  const MaintItem& it = act().maintenance()[i];
  std::string g = careGuide(it.name);
  lv_obj_t* bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(bg, 800, 480);
  lv_obj_set_style_bg_color(bg, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(bg, LV_OPA_70, 0);
  lv_obj_set_style_border_width(bg, 0, 0);
  lv_obj_set_style_radius(bg, 0, 0);
  lv_obj_remove_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* c = card(bg, 640, 300);
  lv_obj_center(c);
  fadeIn(c, 160);
  label(c, it.name.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_t* t = label(c, g.c_str(), &lv_font_montserrat_16, cText());
  lv_obj_set_width(t, 440);
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 40);
  std::string url = careWikiUrl();
  lv_obj_t* qb = lv_obj_create(c);
  lv_obj_set_size(qb, 132, 132);
  lv_obj_set_style_bg_color(qb, lv_color_white(), 0);
  lv_obj_set_style_border_width(qb, 0, 0);
  lv_obj_set_style_radius(qb, 8, 0);
  lv_obj_remove_flag(qb, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* q = lv_qrcode_create(qb);
  lv_qrcode_set_size(q, 116);
  lv_qrcode_set_dark_color(q, lv_color_black());
  lv_qrcode_set_light_color(q, lv_color_white());
  lv_qrcode_update(q, url.c_str(), (uint32_t)url.size());
  lv_obj_center(q);
  lv_obj_align(qb, LV_ALIGN_TOP_RIGHT, 0, 36);
  lv_obj_t* ql = label(c, "Wiki for this model", &lv_font_montserrat_14, cMuted());
  lv_obj_align(ql, LV_ALIGN_TOP_RIGHT, -4, 172);
  lv_obj_t* ok = button(c, "Close", cCard2(), 140, 48);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(ok, [bg] { lv_obj_delete_async(bg); });
  lv_obj_t* dn = button(c, LV_SYMBOL_OK "  Done now", cGreen(), 170, 48);
  lv_obj_align(dn, LV_ALIGN_BOTTOM_RIGHT, -150, 0);
  onClick(dn, [bg, i] {
    act().markDone(i);
    toast("Reminder reset", cGreen());
    lv_obj_delete_async(bg);
  });
}

void buildCare(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 6, 0);
  lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(c, LV_DIR_VER);
  auto& items = act().maintenance();
  for (size_t i = 0; i < items.size(); i++) {
    if (!careApplies(items[i].name)) continue;
    lv_obj_t* r = box(c, kContentW - 28, 62);
    lv_obj_t* n = label(r, items[i].name.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 4);
    lv_obj_t* bar = lv_bar_create(r);
    lv_obj_set_size(bar, 280, 10);
    lv_bar_set_range(bar, 0, 100);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 0, -10);
    lv_obj_set_style_bg_color(bar, cCard2(), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_t* hrs = label(r, "", &lv_font_montserrat_14, cMuted());
    lv_obj_align(hrs, LV_ALIGN_LEFT_MID, 296, 8);
    lv_obj_t* stt = label(r, "", &lv_font_montserrat_14, cMuted());
    lv_obj_align(stt, LV_ALIGN_LEFT_MID, 296, -12);
    lv_obj_t* how = button(r, LV_SYMBOL_EYE_OPEN "  How", cCard2(), 100, 48, &lv_font_montserrat_14);
    lv_obj_align(how, LV_ALIGN_RIGHT_MID, -112, 0);
    onClick(how, [i] { careHow(i); });
    lv_obj_t* done = button(r, LV_SYMBOL_OK "  Done", cCard2(), 104, 48, &lv_font_montserrat_14);
    lv_obj_align(done, LV_ALIGN_RIGHT_MID, 0, 0);
    onClick(done, [i] {
      std::string msg = "Mark \"" + act().maintenance()[i].name + "\" as done now?";
      confirm("Maintenance done", msg.c_str(), "Mark done", cGreen(), [i] {
        act().markDone(i);
        toast("Reminder reset", cGreen());
      });
    });
    careRows.push_back({bar, hrs, stt, i});
  }
  lv_obj_t* note = label(c, "Intervals are suggestions in print hours; tap How for the steps on this model.",
                         &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(note, kContentW - 28);
}

void refreshCare() {
  auto& items = act().maintenance();
  for (size_t r = 0; r < careRows.size(); r++) {
    size_t i = careRows[r].item;
    if (i >= items.size()) continue;
    CareRow& row = careRows[r];
    float since = act().hoursSince(items[i]);
    int pct = items[i].intervalH > 0 ? (int)(since * 100 / items[i].intervalH) : 0;
    bool due = act().isDue(items[i]);
    lv_bar_set_value(row.bar, pct > 100 ? 100 : pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(row.bar, due ? cRed() : pct > 80 ? cAmber() : cGreen(), LV_PART_INDICATOR);
    char b[48];
    snprintf(b, sizeof b, "%.1f / %.0f h", since, items[i].intervalH);
    lv_label_set_text(row.hours, b);
    lv_label_set_text(row.state, due ? "Due now" : pct > 80 ? "Due soon" : "OK");
    lv_obj_set_style_text_color(row.state, due ? cRed() : pct > 80 ? cAmber() : cGreen(), 0);
  }
}

}  // namespace

void machineBuild(lv_obj_t* page) {
  fans.clear();
  careRows.clear();
  histShown = (size_t)-1;
  swChamber = swWork = nullptr;
  logShown = (size_t)-1;
  histRows.clear();
  static const char* map[] = {"Fans", "Speed", "Graph", "History", "Logs", "Care", "Info", "Health", ""};
  lv_obj_t* seg = segmented(page, map, kContentW);
  segMachine = seg;
  for (int i = 0; i < kSecs; i++) {
    secs[i] = box(page, kContentW, kContentH - 60);
    lv_obj_align(secs[i], LV_ALIGN_TOP_LEFT, 0, 60);
  }
  buildFans(secs[0]);
  buildSpeed(secs[1]);
  buildGraph(secs[2]);
  buildHistory(secs[3]);
  buildLogs(secs[4]);
  buildCare(secs[5]);
  buildInfo(secs[6]);
  buildHealth(secs[7]);
  auto show = [] { for (int i = 0; i < kSecs; i++) setVisible(secs[i], i == section); };
  show();
  onEvent(seg, LV_EVENT_VALUE_CHANGED, [show](lv_event_t* e) {
    section = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    show();
    machineRefresh();
  });
}

void machineRefresh() {
  switch (section) {
    case 0: refreshFans(); break;
    case 1: refreshSpeed(); break;
    case 2: refreshGraph(); break;
    case 3: refreshHistory(); break;
    case 4: refreshLogs(); break;
    case 5: refreshCare(); break;
    case 6: refreshInfo(); break;
    default: refreshHealth(); break;
  }
}

void machineShow(int sec) {
  if (sec < 0 || sec >= kSecs) sec = 0;
  section = sec;
  lv_buttonmatrix_set_button_ctrl(segMachine, sec, LV_BUTTONMATRIX_CTRL_CHECKED);
  for (int i = 0; i < kSecs; i++) setVisible(secs[i], i == section);
  goTo(Page::Machine);
  machineRefresh();
}

}  // namespace ui
