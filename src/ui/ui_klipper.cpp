// Klipper screen: a full touch UI for Klipper printers (KlipperScreen / HelixScreen
// style), with extra pages when the printer runs Fused OS. It opens by itself when
// a Klipper printer becomes the active one; the printer chip in its top bar
// switches to any printer (Bambu ones return to the Bambu screens).
//
//  Home     job (thumbnail, progress ring, time, layer), pause / resume / cancel,
//           skip objects, temperature tiles, fan, light, speed, flow, Z offset, alerts
//  Move     XY pad, Z, steps, homing, levelling (QGL / Z tilt), motors off, extruder, tools
//  Temp     presets and every heater with -/+ and numpad
//  Files    G-code list with thumbnails, details, print, delete
//  Macros   every macro with its description, optional parameters
//  Console  live G-code replies, keyboard input, quick commands
//  Tune     calibrations (Fused or standard Klipper), bed mesh height map, live output
//  Fused    AI Guard controls, health, maintenance, dryer, lights, phone link, power loss
//  System   restart / reboot / shutdown / e-stop, updates, panel (switch printer, settings, farm)
#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdio>
#include <cstring>
#include <strings.h>

#include "file_service.h"
#include "moonraker.h"
#include "platform.h"
#include "thumbnail.h"
#include "settings.h"
#include "ui_internal.h"

namespace ui {
namespace {
enum P { kHome, kMove, kTemp, kFiles, kMacros, kConsole, kTune, kFused, kSystem, kPages };
const char* kIcons[kPages] = {LV_SYMBOL_HOME, LV_SYMBOL_GPS, LV_SYMBOL_CHARGE, LV_SYMBOL_DIRECTORY, LV_SYMBOL_LIST,
                               LV_SYMBOL_KEYBOARD, LV_SYMBOL_SETTINGS, LV_SYMBOL_EYE_OPEN, LV_SYMBOL_POWER};
const char* kNames[kPages] = {"Home", "Move", "Temp", "Files", "Macros", "Console", "Tune", "Fused", "System"};
constexpr int kTopH = 52, kRailW = 86, kW = 800 - kRailW, kH = 480 - kTopH;

struct KS {
  lv_obj_t *root = nullptr, *page = nullptr, *rail = nullptr, *chipName = nullptr, *chipState = nullptr,
           *topTemps = nullptr, *clock = nullptr;
  lv_obj_t* railBtn[kPages] = {};
  lv_timer_t* timer = nullptr;
  int printer = -1, cur = kHome;
  uint32_t sig = 0;
  bool suppressed = false;   // user went back to the panel screens for this printer
  int suppressedFor = -1;
  // live widgets
  lv_obj_t *alert = nullptr, *alertLbl = nullptr, *jobName = nullptr, *jobState = nullptr, *ring = nullptr,
           *ringLbl = nullptr, *jobTime = nullptr, *jobLayer = nullptr, *pauseBtn = nullptr, *thumb = nullptr,
           *art = nullptr, *zoff = nullptr, *posLbl = nullptr, *consoleList = nullptr;
  std::vector<std::pair<lv_obj_t*, int>> heatLbls;   // label, heater (0..n tools, 100 bed, 101 chamber)
  lv_obj_t *fanLbl = nullptr, *speedLbl = nullptr, *flowLbl = nullptr, *lightLbl = nullptr, *mmuLbl = nullptr;
  uint32_t thumbVer = 0, consoleVer = 0;
  float step = 10;
  int extLen = 10;
  std::string dir = "/";
  uint32_t listVer = 0, thumbsVer = 0;
  uint32_t helpAskedAt = 0;
  bool powerAsked = false;
} K;

PrinterSlot* slotP() { return K.printer >= 0 && K.printer < printers().count() ? &printers().slot(K.printer) : nullptr; }
const PrinterState& S() { return slotP()->link.state(); }
const KlipperInfo& KI() { return slotP()->link.state().klipper; }

bool has(const std::string& obj) {
  const auto& o = KI().objects;
  return std::find(o.begin(), o.end(), obj) != o.end();
}
bool hasMacro(const char* m) { return std::find(KI().macros.begin(), KI().macros.end(), m) != KI().macros.end(); }
bool hasPrefix(const char* p) {
  for (const auto& o : KI().objects)
    if (o.rfind(p, 0) == 0) return true;
  return false;
}
// "a b"   = all of them;  "a|b" = any of them;  macro:NAME, tools (2+), webcam, tmc (any TMC driver),
// kin:corexy / kin:cartesian / kin:delta, otherwise a Klipper object or its prefix ("heater_bed")
bool needOne(const std::string& n) {
  if (n.empty()) return true;
  if (n.rfind("macro:", 0) == 0) {
    std::string m = n.substr(6);
    for (const auto& x : KI().macros)
      if (strcasecmp(x.c_str(), m.c_str()) == 0) return true;
    return false;
  }
  if (n == "tools") return KI().tools.size() >= 2;
  if (n == "webcam") return !KI().webcamSnapshot.empty() || !KI().webcamStream.empty();
  if (n == "tmc") return hasPrefix("tmc");
  if (n.rfind("kin:", 0) == 0) return KI().kinematics.find(n.substr(4)) != std::string::npos;
  return has(n) || hasPrefix((n + " ").c_str());
}
bool needsOk(const char* spec) {
  std::string all = spec ? spec : "", word;
  size_t i = 0;
  while (i <= all.size()) {
    size_t sp = all.find(' ', i);
    word = all.substr(i, sp == std::string::npos ? std::string::npos : sp - i);
    if (!word.empty()) {
      bool any = false;
      size_t j = 0;
      while (j <= word.size()) {
        size_t bar = word.find('|', j);
        if (needOne(word.substr(j, bar == std::string::npos ? std::string::npos : bar - j))) any = true;
        if (bar == std::string::npos) break;
        j = bar + 1;
      }
      if (!any) return false;
    }
    if (sp == std::string::npos) break;
    i = sp + 1;
  }
  return true;
}

void calStart(const std::string& gcode);
bool run(const std::string& gcode, const char* ok = nullptr) {
  PrinterSlot* s = slotP();
  if (!s) return false;
  bool sent = s->link.send(Commands().gcode(gcode));
  if (sent) calStart(gcode);
  if (sent && ok) toast(ok, cGreen());
  if (!sent) toast(s->link.lastError().empty() ? "Printer not reachable" : s->link.lastError().c_str(), cRed());
  return sent;
}
bool post(const std::string& path, const char* ok = nullptr) {
  PrinterSlot* s = slotP();
  if (!s || !s->link.klipperPost(path)) return false;
  if (ok) toast(ok, cBlue());
  return true;
}
void sendCmd(const std::string& json) {
  PrinterSlot* s = slotP();
  if (s && !s->link.send(json)) toast(s->link.lastError().empty() ? "Printer not reachable" : s->link.lastError().c_str(), cRed());
}

std::string pretty(std::string n) {
  for (char& c : n) if (c == '_') c = ' ';
  if (!n.empty()) n[0] = (char)toupper((unsigned char)n[0]);
  return n;
}

std::string tStr(float v) { return std::isnan(v) ? "--" : std::to_string((int)lroundf(v)); }

lv_obj_t* tile(lv_obj_t* parent, int w, int h) {
  lv_obj_t* c = card(parent, w, h);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}
lv_obj_t* tapTile(lv_obj_t* parent, int w, int h, std::function<void()> fn) {
  lv_obj_t* c = tile(parent, w, h);
  lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
  pressFeedback(c);
  onClick(c, fn);
  return c;
}
lv_obj_t* btn(lv_obj_t* parent, const char* text, lv_color_t bg, int w, int h, std::function<void()> fn) {
  lv_obj_t* b = button(parent, text, bg, w, h, &lv_font_montserrat_14);
  onClick(b, fn);
  return b;
}

// ------------------------------------------------------------------ live progress for calibrations and macros
// Started by run(); follows the printer's console and idle_timeout ("Printing" while a command runs).
enum class CalKind { Generic, Mesh, Shaper, Pid, Level, Home, Probe, SelfTest, Heat };
struct CalRun {
  bool on = false, done = false, failed = false, sawBusy = false;
  CalKind kind = CalKind::Generic;
  std::string title, cmd, last;
  double since = 0;              // console time when started
  uint32_t startTick = 0, doneTick = 0;
  float pct = -1;                // -1 = unknown (animated bar)
  int axes = 1, axisDone = 0;
  float lastFreq = 0;
  lv_obj_t *card = nullptr, *anim = nullptr, *ttl = nullptr, *msg = nullptr, *bar = nullptr, *time = nullptr, *btn = nullptr;
  lv_obj_t *mini = nullptr, *miniLbl = nullptr;   // collapsed: a small pill in the top bar
  bool collapsed = false;
  std::vector<lv_obj_t*> parts;
  lv_obj_t* line = nullptr;
  lv_point_precise_t pts[24];
  int frame = 0;
} C;

CalKind kindOf(const std::string& up, std::string& title) {
  auto has = [&](const char* w) { return up.find(w) != std::string::npos; };
  if (has("BED_MESH_CALIBRATE") || has("FUSED_MESH")) { title = "Bed mesh"; return CalKind::Mesh; }
  if (has("SHAPER_CALIBRATE") || has("FUSED_RESONANCE") || has("FUSED_BELT") || has("TEST_RESONANCES")) {
    title = has("BELT") ? "Belt tension test" : "Input shaper"; return CalKind::Shaper; }
  if (has("PID_CALIBRATE") || has("MPC_CALIBRATE")) { title = "PID tuning"; return CalKind::Pid; }
  if (has("QUAD_GANTRY_LEVEL")) { title = "Quad gantry level"; return CalKind::Level; }
  if (has("Z_TILT_ADJUST")) { title = "Z tilt adjust"; return CalKind::Level; }
  if (has("SCREWS_TILT")) { title = "Screws tilt"; return CalKind::Probe; }
  if (has("PROBE_ACCURACY") || has("PROBE_CALIBRATE")) { title = "Probe"; return CalKind::Probe; }
  if (has("FUSED_SELFTEST") || has("FUSED_SETUP") || has("FUSED_STEP_CHECK") || has("FUSED_MOTOR_NOISE") || has("FUSED_TOOL_CAL") || has("FUSED_PA_SCAN")) {
    title = has("SETUP") ? "Setup wizard" : has("SELFTEST") ? "Self-test" : has("MOTOR") ? "Motor noise tuning" : has("TOOL_CAL") ? "Tool offsets" : has("PA_SCAN") ? "PA scan" : "Step check";
    return CalKind::SelfTest; }
  if (up.rfind("G28", 0) == 0) { title = "Homing"; return CalKind::Home; }
  if (has("M109") || has("M190") || has("TEMPERATURE_WAIT") || has("HEAT_SOAK")) { title = "Heating"; return CalKind::Heat; }
  title = "";
  return CalKind::Generic;
}

void calClose() {
  if (C.card) lv_obj_delete(C.card);
  if (C.mini) lv_obj_delete(C.mini);
  C = CalRun();
}

void calBuildAnim() {
  lv_obj_t* a = C.anim;
  C.parts.clear();
  C.line = nullptr;
  lv_color_t or_ = lv_color_hex(0xFF7A18);
  switch (C.kind) {
    case CalKind::Mesh: case CalKind::Probe: {   // grid of probe points lighting up
      for (int y = 0; y < 5; y++)
        for (int x = 0; x < 5; x++) {
          lv_obj_t* d = lv_obj_create(a);
          lv_obj_set_size(d, 10, 10);
          lv_obj_set_style_radius(d, 5, 0);
          lv_obj_set_style_border_width(d, 0, 0);
          lv_obj_set_style_bg_color(d, cCard2(), 0);
          lv_obj_set_pos(d, 6 + x * 16, 6 + y * 16);
          C.parts.push_back(d);
        }
      break;
    }
    case CalKind::Shaper: case CalKind::Pid: {   // moving wave / temperature curve
      C.line = lv_line_create(a);
      lv_obj_set_style_line_width(C.line, 3, 0);
      lv_obj_set_style_line_color(C.line, C.kind == CalKind::Pid ? cRed() : or_, 0);
      lv_obj_set_style_line_rounded(C.line, true, 0);
      break;
    }
    case CalKind::Level: {   // gantry bar tilting into level
      lv_obj_t* b = lv_obj_create(a);
      lv_obj_set_size(b, 76, 8);
      lv_obj_set_style_radius(b, 4, 0);
      lv_obj_set_style_border_width(b, 0, 0);
      lv_obj_set_style_bg_color(b, or_, 0);
      lv_obj_align(b, LV_ALIGN_CENTER, 0, -6);
      lv_obj_set_style_transform_pivot_x(b, 38, 0);
      lv_obj_set_style_transform_pivot_y(b, 4, 0);
      C.parts.push_back(b);
      for (int i = 0; i < 2; i++) {
        lv_obj_t* l = lv_obj_create(a);
        lv_obj_set_size(l, 4, 30);
        lv_obj_set_style_border_width(l, 0, 0);
        lv_obj_set_style_bg_color(l, cCard2(), 0);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, i ? 30 : -30, -4);
      }
      break;
    }
    case CalKind::Home: {
      for (const char* t : {"X", "Y", "Z"}) {
        lv_obj_t* l = label(a, t, &lv_font_montserrat_20, cMuted());
        C.parts.push_back(l);
      }
      lv_obj_align(C.parts[0], LV_ALIGN_LEFT_MID, 8, 0);
      lv_obj_align(C.parts[1], LV_ALIGN_CENTER, 0, 0);
      lv_obj_align(C.parts[2], LV_ALIGN_RIGHT_MID, -8, 0);
      break;
    }
    default: {   // spinner (self-test, heating, any macro)
      lv_obj_t* sp = lv_spinner_create(a);
      lv_obj_set_size(sp, 60, 60);
      lv_obj_center(sp);
      lv_obj_set_style_arc_width(sp, 6, 0);
      lv_obj_set_style_arc_width(sp, 6, LV_PART_INDICATOR);
      lv_obj_set_style_arc_color(sp, C.kind == CalKind::Heat ? cRed() : or_, LV_PART_INDICATOR);
      lv_obj_t* ic = label(a, C.kind == CalKind::Heat ? LV_SYMBOL_CHARGE : C.kind == CalKind::SelfTest ? LV_SYMBOL_OK : LV_SYMBOL_PLAY,
                           &lv_font_montserrat_20, cText());
      lv_obj_center(ic);
    }
  }
}

void calAnimate() {
  if (!C.card || !C.anim) return;
  C.frame++;
  float p = C.pct < 0 ? 0 : C.pct;
  switch (C.kind) {
    case CalKind::Mesh: case CalKind::Probe: {
      int lit = (int)(p * C.parts.size() + 0.001f), n = (int)C.parts.size();
      for (int i = 0; i < n; i++) {
        int r = i / 5, c = i % 5, idx = r * 5 + ((r & 1) ? 4 - c : c);   // snake order, like a probe run
        lv_color_t col = idx < lit ? cGreen() : (idx == lit && !C.done && (C.frame & 2)) ? lv_color_hex(0xFF7A18) : cCard2();
        lv_obj_set_style_bg_color(C.parts[i], col, 0);
      }
      break;
    }
    case CalKind::Shaper: case CalKind::Pid: {
      float ph = C.frame * 0.5f, f = C.kind == CalKind::Shaper ? 0.25f + p * 0.9f : 0.35f;
      for (int i = 0; i < 24; i++) {
        float x = i * 3.6f, amp = C.kind == CalKind::Pid ? 18.f * (1.f - i / 30.f) : 22.f;
        C.pts[i].x = (lv_value_precise_t)(4 + x);
        C.pts[i].y = (lv_value_precise_t)(45 + amp * sinf(i * f + ph) * (C.done ? 0.1f : 1.f));
      }
      lv_line_set_points(C.line, C.pts, 24);
      break;
    }
    case CalKind::Level: {
      float ang = C.done ? 0 : 120.f * (1.f - p) * sinf(C.frame * 0.4f);
      lv_obj_set_style_transform_rotation(C.parts[0], (int32_t)ang, 0);
      break;
    }
    case CalKind::Home: {
      for (size_t i = 0; i < C.parts.size(); i++)
        lv_obj_set_style_text_color(C.parts[i], (C.done || (int)i < C.frame / 4 % 4) ? cGreen() : cMuted(), 0);
      break;
    }
    default: break;
  }
}

void calCollapse(bool on) {
  if (!C.card) return;
  C.collapsed = on;
  setVisible(C.card, !on);
  if (on && !C.mini) {   // pill in the top bar: tap to open the card again
    C.mini = lv_obj_create(K.root);
    lv_obj_set_size(C.mini, 184, 34);
    lv_obj_align(C.mini, LV_ALIGN_TOP_LEFT, 228, 9);
    lv_obj_set_style_radius(C.mini, 17, 0);
    lv_obj_set_style_bg_color(C.mini, lv_color_hex(0x3a2410), 0);
    lv_obj_set_style_border_color(C.mini, lv_color_hex(0xFF7A18), 0);
    lv_obj_set_style_border_width(C.mini, 1, 0);
    lv_obj_set_style_pad_hor(C.mini, 10, 0);
    lv_obj_set_style_pad_ver(C.mini, 0, 0);
    lv_obj_remove_flag(C.mini, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(C.mini, LV_OBJ_FLAG_CLICKABLE);
    C.miniLbl = label(C.mini, "", &lv_font_montserrat_14, lv_color_hex(0xFFB347));
    lv_obj_set_width(C.miniLbl, 164);
    lv_label_set_long_mode(C.miniLbl, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(C.miniLbl, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_center(C.miniLbl);
    onClick(C.mini, [] { calCollapse(false); });
  }
  if (C.mini) setVisible(C.mini, on);
}

void calStart(const std::string& gcode) {
  std::string up = gcode;
  for (char& c : up) c = toupper((unsigned char)c);
  std::string title;
  CalKind kd = kindOf(up, title);
  std::string first = up.substr(0, up.find_first_of(" \n"));
  bool macro = false;
  for (const auto& m : KI().macros)
    if (KlipperInfo::eqNoCase(m, first)) macro = true;
  if (kd == CalKind::Generic && !macro) return;   // plain one-line G-code: no card
  if (title.empty()) title = pretty(first);
  calClose();
  C.on = true;
  C.kind = kd;
  C.title = title;
  C.cmd = gcode;
  C.since = KI().consoleLast;
  C.startTick = lv_tick_get();
  C.axes = (kd == CalKind::Shaper && up.find("AXIS=") == std::string::npos) ? 2 : 1;
  C.card = lv_obj_create(K.root);
  lv_obj_set_size(C.card, 540, 112);
  lv_obj_align(C.card, LV_ALIGN_BOTTOM_MID, kRailW / 2, -10);
  lv_obj_set_style_bg_color(C.card, cCard(), 0);
  lv_obj_set_style_border_color(C.card, lv_color_hex(0xFF7A18), 0);
  lv_obj_set_style_border_width(C.card, 2, 0);
  lv_obj_set_style_radius(C.card, 16, 0);
  lv_obj_set_style_shadow_width(C.card, 0 /* no shadows: costly to draw */, 0);
  lv_obj_set_style_shadow_opa(C.card, LV_OPA_50, 0);
  lv_obj_set_style_pad_all(C.card, 8, 0);
  lv_obj_remove_flag(C.card, LV_OBJ_FLAG_SCROLLABLE);
  C.anim = lv_obj_create(C.card);
  lv_obj_set_size(C.anim, 92, 92);
  lv_obj_set_style_bg_color(C.anim, lv_color_hex(0x0b0d10), 0);
  lv_obj_set_style_border_width(C.anim, 0, 0);
  lv_obj_set_style_radius(C.anim, 12, 0);
  lv_obj_set_style_pad_all(C.anim, 0, 0);
  lv_obj_remove_flag(C.anim, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_align(C.anim, LV_ALIGN_LEFT_MID, 0, 0);
  calBuildAnim();
  C.ttl = label(C.card, C.title.c_str(), &lv_font_montserrat_16, cText());
  lv_obj_align(C.ttl, LV_ALIGN_TOP_LEFT, 104, 0);
  C.time = label(C.card, "0:00", &lv_font_montserrat_14, cMuted());
  lv_obj_align(C.time, LV_ALIGN_TOP_RIGHT, -84, 2);
  C.msg = label(C.card, "Starting...", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(C.msg, 330);
  lv_label_set_long_mode(C.msg, LV_LABEL_LONG_DOT);
  lv_obj_align(C.msg, LV_ALIGN_TOP_LEFT, 104, 26);
  C.bar = lv_bar_create(C.card);
  lv_obj_set_size(C.bar, 330, 10);
  lv_bar_set_range(C.bar, 0, 1000);
  lv_obj_set_style_bg_color(C.bar, cCard2(), 0);
  lv_obj_set_style_bg_color(C.bar, lv_color_hex(0xFF7A18), LV_PART_INDICATOR);
  lv_obj_align(C.bar, LV_ALIGN_TOP_LEFT, 104, 56);
  C.btn = btn(C.card, "Hide", cCard2(), 76, 40, [] {
    if (C.done) calClose();
    else calCollapse(true);
  });
  lv_obj_align(C.btn, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_t* hint = label(C.card, "Keeps running on the printer if you hide this.", &lv_font_montserrat_14, cMuted());
  lv_obj_align(hint, LV_ALIGN_TOP_LEFT, 104, 74);
  calAnimate();
}

void calTick() {
  if (!C.on || !C.card) return;
  const KlipperInfo& k = KI();
  uint32_t el = lv_tick_elaps(C.startTick) / 1000;
  lv_label_set_text_fmt(C.time, "%u:%02u", (unsigned)(el / 60), (unsigned)(el % 60));
  if (!C.done) {
    int probes = 0;
    for (const auto& l : k.console) {
      if (l.t <= C.since || l.cmd) continue;
      const std::string& t = l.text;
      if (t.rfind("!!", 0) == 0 || t.find("Error") != std::string::npos || t.find("error:") != std::string::npos) {
        C.failed = true;
        C.last = t.rfind("!! ", 0) == 0 ? t.substr(3) : t;
      } else if (!t.empty()) {
        C.last = t.rfind("// ", 0) == 0 ? t.substr(3) : t;
      }
      if (t.find("probe at") != std::string::npos) probes++;
      size_t f = t.find("Testing frequency");
      if (f != std::string::npos) {
        float hz = atof(t.c_str() + f + 18);
        if (hz < C.lastFreq - 20) C.axisDone++;   // second axis started
        C.lastFreq = hz;
      }
      size_t rt = t.find("Retries:");
      if (rt != std::string::npos) {
        int a = 0, b = 0;
        if (sscanf(t.c_str() + rt + 8, "%d/%d", &a, &b) == 2 && b > 0) C.pct = std::max(C.pct, (float)a / b);
      }
      if (t.find("sample:") != std::string::npos && C.kind == CalKind::Pid) C.pct = std::min(0.95f, C.pct < 0 ? 0.08f : C.pct + 0.08f);
    }
    if (C.kind == CalKind::Mesh && k.meshPoints > 0) C.pct = std::min(0.99f, (float)probes / k.meshPoints);
    if (C.kind == CalKind::Probe) C.pct = std::min(0.99f, probes / 10.f);
    if (C.kind == CalKind::Shaper && C.lastFreq > 0)
      C.pct = std::min(0.99f, (C.axisDone + (C.lastFreq - 5.f) / 128.f) / C.axes);
    bool busy = k.idleState == "Printing";
    if (busy) C.sawBusy = true;
    bool finished = (C.sawBusy && !busy) || (!C.sawBusy && el > 4 && !C.last.empty() && k.idleState != "Printing" && C.kind == CalKind::Generic);
    if (C.failed || finished) {
      C.done = true;
      C.doneTick = lv_tick_get();
      C.pct = 1;
      lv_label_set_text(C.ttl, (C.title + (C.failed ? "  -  failed" : "  -  done")).c_str());
      lv_obj_set_style_text_color(C.ttl, C.failed ? cRed() : cGreen(), 0);
      lv_obj_set_style_border_color(C.card, C.failed ? cRed() : cGreen(), 0);
      lv_obj_set_style_bg_color(C.bar, C.failed ? cRed() : cGreen(), LV_PART_INDICATOR);
      lv_label_set_text(lv_obj_get_child(C.btn, 0), "OK");
      if (settings().sound) beep(C.failed ? 3 : 1);
    }
  }
  lv_label_set_text(C.msg, C.last.empty() ? (C.done ? "Finished" : "Working...") : C.last.c_str());
  if (!C.done && !C.collapsed && el >= 5) calCollapse(true);   // after a few seconds: out of the way, in the top bar
  if (C.done && C.collapsed && (C.failed || C.kind != CalKind::Generic)) calCollapse(false);   // show the result
  if (C.miniLbl) {
    std::string t = (C.done ? (C.failed ? LV_SYMBOL_WARNING " " : LV_SYMBOL_OK " ") : LV_SYMBOL_REFRESH " ") + C.title;
    if (!C.done && C.pct >= 0) t += "  " + std::to_string((int)(C.pct * 100)) + "%";
    lv_label_set_text(C.miniLbl, t.c_str());
  }
  if (C.pct >= 0) lv_bar_set_value(C.bar, (int)(C.pct * 1000), LV_ANIM_ON);
  else lv_bar_set_value(C.bar, (C.frame * 37) % 1000, LV_ANIM_OFF);   // unknown length: moving bar
  calAnimate();
  if (C.done && !C.failed && lv_tick_elaps(C.doneTick) > (C.kind == CalKind::Generic ? 3000u : 8000u)) calClose();   // success goes away by itself
}
lv_obj_t* row(lv_obj_t* parent, int w, int h) {
  lv_obj_t* r = box(parent, w, h);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(r, 8, 0);
  return r;
}
lv_obj_t* column(lv_obj_t* parent, int w, int h) {
  lv_obj_t* c = box(parent, w, h);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 10, 0);
  lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(c, LV_DIR_VER);
  return c;
}
lv_obj_t* flexTile(lv_obj_t* parent, int w) {   // card that grows with its content (column)
  lv_obj_t* t = tile(parent, w, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(t, 6, 0);
  return t;
}
lv_obj_t* wrapLabel(lv_obj_t* parent, const std::string& t, int w, const lv_font_t* f, lv_color_t c) {
  lv_obj_t* l = label(parent, t.c_str(), f, c);
  lv_obj_set_width(l, w);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  return l;
}
lv_obj_t* overlay(lv_opa_t opa) {
  lv_obj_t* bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(bg, 800, 480);
  lv_obj_set_style_bg_color(bg, opa == LV_OPA_COVER ? cBg() : lv_color_black(), 0);
  lv_obj_set_style_bg_opa(bg, opa, 0);
  lv_obj_set_style_border_width(bg, 0, 0);
  lv_obj_set_style_radius(bg, 0, 0);
  lv_obj_remove_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
  return bg;
}

// scale an image's source to fit its box (LVGL 9.2 has no "contain" alignment)
void fit(lv_obj_t* img) {
  lv_obj_update_layout(img);
  const lv_image_dsc_t* d = (const lv_image_dsc_t*)lv_image_get_src(img);   // we only pass descriptors
  if (!d) return;
  int32_t sw = d->header.w, sh = d->header.h;
  int32_t bw = lv_obj_get_width(img), bh = lv_obj_get_height(img);
  if (sw <= 0 || sh <= 0 || bw <= 0 || bh <= 0) return;
  int32_t sc = std::min(256 * bw / sw, 256 * bh / sh);
  lv_image_set_scale(img, (uint32_t)std::max<int32_t>(16, sc));
}

// heaters: 0..n-1 tools, 100 bed, 101 chamber
std::string heaterName(int h) {
  if (h == 100) return "Bed";
  if (h == 101) return "Chamber";
  return KI().tools.size() > 1 ? "T" + std::to_string(h) : "Nozzle";
}
void heaterVals(int h, float& t, float& g) {
  const PrinterState& s = S();
  t = g = NAN;
  if (h == 100) { t = s.bed; g = s.bedTarget; return; }
  if (h == 101) { t = s.chamber; return; }
  if (h < (int)KI().tools.size()) { t = KI().tools[h].temp; g = KI().tools[h].target; }
}
void setHeater(int h, int v) {
  if (h == 100) run("M140 S" + std::to_string(v));
  else if (h == 101) run("SET_HEATER_TEMPERATURE HEATER=chamber TARGET=" + std::to_string(v));
  else run("SET_HEATER_TEMPERATURE HEATER=" + std::string(h ? "extruder" + std::to_string(h) : "extruder") +
           " TARGET=" + std::to_string(v));
}
void editHeaterK(int h) {
  if (h == 101 && !has("heater_generic chamber")) {
    toast("Chamber is a sensor only on this printer", cAmber());
    return;
  }
  float t, g;
  heaterVals(h, t, g);
  int maxV = h == 100 ? 120 : h == 101 ? 70 : 300;
  numpadDialog((heaterName(h) + " target").c_str(), "°C", std::isnan(g) ? 0 : (int)lroundf(g), 0, maxV,
               h == 100 ? std::vector<int>{60, 80, 100} : h == 101 ? std::vector<int>{40, 50, 60}
                        : std::vector<int>{200, 220, 240, 260},
               [h](int v) { setHeater(h, v); });
}
std::vector<int> heaters() {
  std::vector<int> v;
  for (size_t i = 0; i < KI().tools.size(); i++) v.push_back((int)i);
  v.push_back(100);
  if (!std::isnan(S().chamber)) v.push_back(101);
  return v;
}

// skip objects (Klipper exclude_object, by name)

// ------------------------------------------------------------------ multi-material (any unit) and tool changers
// Commands per backend; lanes / gates / tools come normalised from moonraker.cpp.
std::string mmuCmd(const char* what, int i) {
  const KlipperInfo& k = KI();
  const auto& l = k.mmuLanes[i];
  std::string t = l.tool >= 0 ? std::to_string(l.tool) : std::to_string(i);
  std::string w = what;
  if (k.mmu == "happy_hare") {
    if (w == "use") return "MMU_CHANGE_TOOL TOOL=" + t;
    if (w == "load") return "MMU_SELECT GATE=" + std::to_string(i) + "\nMMU_LOAD";
    if (w == "unload") return "MMU_UNLOAD";
    if (w == "eject") return "MMU_EJECT GATE=" + std::to_string(i);
    if (w == "home") return "MMU_HOME";
    if (w == "check") return "MMU_CHECK_GATE ALL=1";
  } else if (k.mmu == "afc") {
    if (w == "use") return "CHANGE_TOOL LANE=" + l.name;
    if (w == "load") return "CHANGE_TOOL LANE=" + l.name;
    if (w == "unload") return "TOOL_UNLOAD";
    if (w == "eject") return "LANE_UNLOAD LANE=" + l.name;
    if (w == "home") return "AFC_STATUS";
    if (w == "check") return "AFC_STATUS";
  } else if (k.mmu == "toolchanger") {
    if (w == "use") return "T" + t;
    if (w == "unload") return "UNSELECT_TOOL";
    if (w == "home") return "INITIALIZE_TOOLCHANGER";
    if (w == "check") return "VERIFY_TOOL_DETECTED";
  }
  if (w == "use" || w == "load") return "T" + t;   // SMuFF, BMCU, 3DChameleon, KCM ... map to tool changes
  if (w == "unload") return "UNLOAD_FILAMENT";
  return "";
}

lv_color_t laneColor(const std::string& hex) {
  return hex.size() == 6 ? lv_color_hex((uint32_t)strtoul(hex.c_str(), nullptr, 16)) : lv_color_hex(0x3a3f4b);
}

void mmuDialog() {
  const KlipperInfo& k = KI();
  lv_obj_t* bg = overlay(LV_OPA_COVER);
  lv_obj_set_style_pad_all(bg, 12, 0);
  std::string title = k.mmuModel.empty() ? std::string("Filament") : k.mmuModel;
  label(bg, title.c_str(), &lv_font_montserrat_20, cText());
  std::string sub = std::to_string(k.mmuLanes.size()) + (k.mmu == "toolchanger" ? " tools" : " lanes");
  if (!k.mmuUnits.empty()) sub += "  •  " + std::to_string(k.mmuUnits.size()) + (k.mmuUnits.size() == 1 ? " unit" : " units");
  if (!k.mmuAction.empty()) sub += "  •  " + k.mmuAction;
  lv_obj_align(label(bg, sub.c_str(), &lv_font_montserrat_14, cMuted()), LV_ALIGN_TOP_LEFT, 0, 28);
  lv_obj_t* cl = btn(bg, "Close", cCard2(), 110, 42, [bg] { lv_obj_delete_async(bg); });
  lv_obj_align(cl, LV_ALIGN_TOP_RIGHT, 0, 0);
  std::string hm = mmuCmd("home", 0), ck = mmuCmd("check", 0);
  if (!k.mmuLanes.empty() && !ck.empty()) {
    lv_obj_t* b = btn(bg, k.mmu == "toolchanger" ? "Check tool" : "Check lanes", cCard2(), 130, 42, [ck] { run(ck); });
    lv_obj_align(b, LV_ALIGN_TOP_RIGHT, -120, 0);
  }
  if (!k.mmuLanes.empty() && !hm.empty() && hm != ck) {
    lv_obj_t* b = btn(bg, "Home / init", cCard2(), 130, 42, [hm] { run(hm); });
    lv_obj_align(b, LV_ALIGN_TOP_RIGHT, -260, 0);
  }
  lv_obj_t* g = row(bg, 776, 390);
  lv_obj_align(g, LV_ALIGN_TOP_LEFT, 0, 56);
  lv_obj_add_flag(g, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(g, LV_DIR_VER);
  if (k.mmuLanes.empty()) {
    wrapLabel(g, k.mmu.empty() ? "No multi-material unit found on this printer." :
                 "The unit is there but reports no lanes yet. Check it is homed / initialised.", 700, &lv_font_montserrat_16, cMuted());
    return;
  }
  std::string unit;
  for (size_t i = 0; i < k.mmuLanes.size(); i++) {
    const auto& l = k.mmuLanes[i];
    if (l.unit != unit && k.mmuUnits.size() > 1) {   // unit heading
      unit = l.unit;
      std::string un = unit;
      for (auto& u : k.mmuUnits) if (u.name == unit) un = u.model + "  " + u.name;
      lv_obj_t* h = label(g, un.c_str(), &lv_font_montserrat_14, cMuted());
      lv_obj_set_width(h, 770);
    }
    int idx = (int)i;
    lv_obj_t* t = tapTile(g, 182, 132, [idx] {
      std::string c = mmuCmd("use", idx);
      const auto& ln = KI().mmuLanes[idx];
      if (ln.status == 0) { toast("This lane is empty", cAmber()); return; }
      confirm(("Use " + ln.name + "?").c_str(), ("Runs: " + c).c_str(), "Use", cBlue(), [c] { run(c); });
    });
    if (l.active) {
      lv_obj_set_style_border_width(t, 3, 0);
      lv_obj_set_style_border_color(t, lv_color_hex(0xFF7A18), 0);
    }
    lv_obj_t* sp = lv_obj_create(t);   // spool
    lv_obj_set_size(sp, 46, 46);
    lv_obj_set_style_radius(sp, 23, 0);
    lv_obj_set_style_bg_color(sp, laneColor(l.color), 0);
    lv_obj_set_style_border_width(sp, 6, 0);
    lv_obj_set_style_border_color(sp, lv_color_hex(0x1b1e24), 0);
    lv_obj_remove_flag(sp, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_align(sp, LV_ALIGN_TOP_LEFT, 0, 0);
    if (l.status == 0) lv_obj_set_style_bg_opa(sp, LV_OPA_20, 0);
    lv_obj_t* nm = label(t, l.name.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 54, 0);
    std::string tl = l.tool >= 0 ? "T" + std::to_string(l.tool) : "";
    if (l.active) tl += tl.empty() ? "In use" : "  in use";
    lv_obj_align(label(t, tl.c_str(), &lv_font_montserrat_14, l.active ? lv_color_hex(0xFF7A18) : cMuted()), LV_ALIGN_TOP_LEFT, 54, 22);
    std::string st = l.status == 0 ? "Empty" : l.status == 2 ? "Ready" : l.status == 1 ? "Filament in" : "?";
    std::string mat = (l.material.empty() ? std::string("-") : l.material) + "   " + st;
    if (l.weight > 0) mat += "   " + std::to_string((int)l.weight) + " g";
    lv_obj_align(label(t, mat.c_str(), &lv_font_montserrat_14, cMuted()), LV_ALIGN_TOP_LEFT, 0, 54);
    std::string ld = mmuCmd("load", idx), ul = mmuCmd(l.active ? "unload" : "eject", idx);
    lv_obj_t* r = row(t, 168, 40);
    lv_obj_align(r, LV_ALIGN_BOTTOM_LEFT, -4, 4);
    if (!ld.empty() && k.mmu != "toolchanger") btn(r, LV_SYMBOL_DOWNLOAD, cCard2(), 52, 36, [ld] { run(ld); });
    if (!ul.empty()) btn(r, LV_SYMBOL_UPLOAD, cCard2(), 52, 36, [ul] { run(ul); });
  }
}

void objectsDialog() {
  const KlipperInfo& k = KI();
  if (!S().isPrinting() || k.excludeObjects.empty()) {
    toast("No objects to skip (needs exclude_object and a running print)", cAmber());
    return;
  }
  lv_obj_t* bg = overlay(LV_OPA_70);
  lv_obj_t* c = card(bg, 520, 400);
  lv_obj_center(c);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 6, 0);
  label(c, "Skip objects", &lv_font_montserrat_20, cText());
  for (size_t i = 0; i < k.excludeObjects.size(); i++) {
    const std::string n = k.excludeObjects[i];
    bool gone = std::find(k.excluded.begin(), k.excluded.end(), n) != k.excluded.end();
    lv_obj_t* r = box(c, 488, 44);
    lv_obj_t* l = label(r, (pretty(n) + (n == k.currentObject ? "  (printing now)" : "")).c_str(), &lv_font_montserrat_16,
                        gone ? cMuted() : cText());
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    if (gone) {
      lv_obj_align(label(r, "skipped", &lv_font_montserrat_14, cMuted()), LV_ALIGN_RIGHT_MID, 0, 0);
    } else {
      lv_obj_t* b = btn(r, "Skip", cRed(), 80, 38, [i, n, bg] {
        confirm(("Skip " + pretty(n) + "?").c_str(), "It is not printed for the rest of this job.", "Skip", cRed(), [i, bg] {
          sendCmd(Commands().skipObjects({(int)i}));
          lv_obj_delete_async(bg);
        });
      });
      lv_obj_align(b, LV_ALIGN_RIGHT_MID, 0, 0);
    }
  }
  btn(c, "Close", cCard2(), 120, 44, [bg] { lv_obj_delete_async(bg); });
}

// ------------------------------------------------------------------ Home
std::vector<std::string> favs();
void runMacro(const std::string& m, const std::string& params);
void buildHome(lv_obj_t* p) {
  lv_obj_t* L = tile(p, 360, kH - 16);
  K.art = printerArt(L, 150, 140, slotP()->cfg.model.c_str());
  lv_obj_align(K.art, LV_ALIGN_TOP_LEFT, -6, 0);
  K.thumb = lv_image_create(L);
  lv_obj_set_size(K.thumb, 150, 140);
  lv_obj_align(K.thumb, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_image_set_inner_align(K.thumb, LV_IMAGE_ALIGN_CENTER);
  setVisible(K.thumb, false);
  K.thumbVer = 0;
  K.ring = lv_arc_create(L);
  lv_obj_set_size(K.ring, 132, 132);
  lv_obj_align(K.ring, LV_ALIGN_TOP_RIGHT, 0, 4);
  lv_arc_set_rotation(K.ring, 270);
  lv_arc_set_bg_angles(K.ring, 0, 360);
  lv_arc_set_range(K.ring, 0, 100);
  lv_obj_remove_style(K.ring, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(K.ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(K.ring, 12, 0);
  lv_obj_set_style_arc_width(K.ring, 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(K.ring, cCard2(), 0);
  lv_obj_set_style_arc_color(K.ring, cGreen(), LV_PART_INDICATOR);
  K.ringLbl = label(K.ring, "", &lv_font_montserrat_28, cText());
  lv_obj_center(K.ringLbl);
  K.jobName = label(L, "", &lv_font_montserrat_16, cText());
  lv_obj_set_size(K.jobName, 330, 20);
  lv_label_set_long_mode(K.jobName, LV_LABEL_LONG_DOT);
  lv_obj_align(K.jobName, LV_ALIGN_TOP_LEFT, 0, 150);
  K.jobState = label(L, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(K.jobState, LV_ALIGN_TOP_LEFT, 0, 174);
  K.jobTime = label(L, "", &lv_font_montserrat_20, cText());
  lv_obj_set_size(K.jobTime, 330, 26);
  lv_label_set_long_mode(K.jobTime, LV_LABEL_LONG_DOT);
  lv_obj_align(K.jobTime, LV_ALIGN_TOP_LEFT, 0, 198);
  K.jobLayer = label(L, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(K.jobLayer, LV_ALIGN_TOP_LEFT, 0, 228);
  lv_obj_t* r = row(L, 334, 52);
  lv_obj_align(r, LV_ALIGN_BOTTOM_LEFT, 0, -56);
  K.pauseBtn = btn(r, LV_SYMBOL_PAUSE " Pause", cAmber(), 108, 48, [] {
    sendCmd(S().job() == JobState::Paused ? Commands().resume() : Commands().pause());
  });
  btn(r, LV_SYMBOL_STOP " Cancel", cRed(), 108, 48, [] {
    confirm("Cancel the print?", "The print stops and the printer runs its end macro.", "Cancel print", cRed(),
            [] { sendCmd(Commands().stop()); });
  });
  btn(r, LV_SYMBOL_CLOSE " Objects", cCard2(), 100, 48, [] { objectsDialog(); });
  lv_obj_t* r2 = row(L, 334, 48);
  lv_obj_align(r2, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  btn(r2, LV_SYMBOL_VIDEO " Camera", cCard2(), 108, 44, [] { cameraOpen(K.printer); });
  btn(r2, LV_SYMBOL_DIRECTORY " Print a file", cBlue(), 150, 44, [] { kmodeGoTo(kFiles); });
  btn(r2, LV_SYMBOL_BELL, cCard2(), 58, 44, [] { showNotifications(); });

  lv_obj_t* R = box(p, kW - 16 - 370, kH - 16);
  lv_obj_align(R, LV_ALIGN_TOP_RIGHT, 0, 0);
  int rw = kW - 16 - 370;
  K.alert = lv_obj_create(R);
  lv_obj_set_size(K.alert, rw, 46);
  lv_obj_set_style_radius(K.alert, 12, 0);
  lv_obj_set_style_border_width(K.alert, 0, 0);
  lv_obj_set_style_pad_hor(K.alert, 10, 0);
  lv_obj_remove_flag(K.alert, LV_OBJ_FLAG_SCROLLABLE);
  K.alertLbl = label(K.alert, "", &lv_font_montserrat_14, lv_color_white());
  lv_obj_set_size(K.alertLbl, rw - 20, 36);
  lv_label_set_long_mode(K.alertLbl, LV_LABEL_LONG_WRAP);
  lv_obj_align(K.alertLbl, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_add_flag(K.alert, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(K.alertLbl, LV_OBJ_FLAG_EVENT_BUBBLE);
  onClick(K.alert, [] { kmodeGoTo(KI().fused ? kFused : kSystem); });
  setVisible(K.alert, false);

  lv_obj_t* g = row(R, rw, 300);
  lv_obj_align(g, LV_ALIGN_TOP_LEFT, 0, 54);
  K.heatLbls.clear();
  int tw = (rw - 8) / 2;
  auto small = [&](lv_obj_t* t, const char* title) {
    label(t, title, &lv_font_montserrat_14, cMuted());
    lv_obj_t* v = label(t, "", &lv_font_montserrat_16, cText());
    lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 4);
    return v;
  };
  for (int h : heaters()) K.heatLbls.push_back({small(tapTile(g, tw, 62, [h] { editHeaterK(h); }), heaterName(h).c_str()), h});
  K.fanLbl = small(tapTile(g, tw, 62, [] {
    numpadDialog("Part fan", "%", S().fanPartPct < 0 ? 0 : S().fanPartPct, 0, 100, {30, 60, 100},
                 [](int v) { run("M106 S" + std::to_string(v * 255 / 100)); });
  }), LV_SYMBOL_REFRESH " Part fan");
  K.lightLbl = small(tapTile(g, tw, 62, [] { sendCmd(Commands().light(S().chamberLight != 1, "chamber_light")); }),
                     LV_SYMBOL_IMAGE " Light");
  if (!favs().empty()) {   // favourite macros, one tap away
    std::string f0 = favs().front();
    small(tapTile(g, tw, 62, [] {
      lv_obj_t* bg = overlay(LV_OPA_70);
      lv_obj_t* c = card(bg, 420, 60 + 56 * (int)std::min<size_t>(6, favs().size()));
      lv_obj_center(c);
      lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_style_pad_gap(c, 6, 0);
      label(c, "Favourite macros", &lv_font_montserrat_16, cText());
      int n = 0;
      for (const std::string& m : favs()) {
        if (n++ >= 6) break;
        btn(c, (LV_SYMBOL_PLAY "  " + m).c_str(), cCard2(), 390, 48, [bg, m] {
          lv_obj_delete_async(bg);
          runMacro(m, "");
        });
      }
      onClick(bg, [bg] { lv_obj_delete_async(bg); });
    }), LV_SYMBOL_PLAY " Favourites");
    lv_obj_t* fl = lv_obj_get_child(lv_obj_get_child(g, (int32_t)lv_obj_get_child_count(g) - 1), 1);
    if (fl) lv_label_set_text(fl, (f0 + (favs().size() > 1 ? "  +" + std::to_string(favs().size() - 1) : "")).c_str());
  }
  if (!KI().mmu.empty() || !KI().mmuLanes.empty()) {   // any multi-material unit or tool changer
    std::string t = std::string(LV_SYMBOL_SHUFFLE " ") + (KI().mmuModel.empty() ? "Filament" : KI().mmuModel);
    K.mmuLbl = small(tapTile(g, tw, 62, [] { mmuDialog(); }), t.c_str());
  } else {
    K.mmuLbl = nullptr;
  }
  K.speedLbl = small(tapTile(g, tw, 62, [] {
    numpadDialog("Speed", "%", (int)lroundf(KI().speedFactor * 100), 10, 300, {50, 100, 150},
                 [](int v) { run("M220 S" + std::to_string(v)); });
  }), LV_SYMBOL_RIGHT " Speed");
  K.flowLbl = small(tapTile(g, tw, 62, [] {
    numpadDialog("Flow", "%", (int)lroundf(KI().flowFactor * 100), 50, 150, {95, 100, 105},
                 [](int v) { run("M221 S" + std::to_string(v)); });
  }), LV_SYMBOL_DOWNLOAD " Flow");
  lv_obj_t* z = tile(R, rw, 70);
  lv_obj_align(z, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  label(z, "Z offset", &lv_font_montserrat_14, cMuted());
  K.zoff = label(z, "", &lv_font_montserrat_16, cText());
  lv_obj_align(K.zoff, LV_ALIGN_BOTTOM_LEFT, 0, 4);
  lv_obj_t* zr = row(z, rw - 104, 44);
  lv_obj_align(zr, LV_ALIGN_RIGHT_MID, 8, 0);
  lv_obj_set_flex_align(zr, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(zr, 4, 0);
  for (float d : {-0.05f, -0.01f, 0.01f, 0.05f}) {
    char b[16];
    snprintf(b, sizeof b, "%+.2f", d);
    btn(zr, b, cCard2(), 52, 40, [d] {
      char g2[64];
      snprintf(g2, sizeof g2, "SET_GCODE_OFFSET Z_ADJUST=%.3f MOVE=1", d);
      run(g2);
    });
  }
}

void refreshHome() {
  if (!K.jobName) return;
  const PrinterState& s = S();
  const KlipperInfo& k = KI();
  if (K.mmuLbl) {
    std::string t;
    if (k.mmuCurrent >= 0 && k.mmuCurrent < (int)k.mmuLanes.size()) {
      const auto& l = k.mmuLanes[k.mmuCurrent];
      t = l.name + (l.material.empty() ? "" : "  " + l.material);
    } else {
      t = std::to_string(k.mmuLanes.size()) + (k.mmu == "toolchanger" ? " tools" : " lanes");
    }
    lv_label_set_text(K.mmuLbl, t.c_str());
  }
  bool active = s.isPrinting();
  std::string f = s.file;
  size_t sl = f.find_last_of('/');
  if (sl != std::string::npos) f = f.substr(sl + 1);
  lv_label_set_text(K.jobName, (active || s.job() == JobState::Finished) && !f.empty() ? f.c_str() : slotP()->cfg.name.c_str());
  const char* st = s.job() == JobState::Running ? "Printing" : s.job() == JobState::Paused ? "Paused"
                 : s.job() == JobState::Finished ? "Finished" : s.job() == JobState::Failed ? "Stopped"
                 : k.klippyState == "ready" ? "Ready" : k.klippyState.empty() ? "Connecting" : k.klippyState.c_str();
  lv_label_set_text(K.jobState, st);
  int pr = active ? std::max(0, s.progress) : s.job() == JobState::Finished ? 100 : 0;
  lv_arc_set_value(K.ring, pr);
  lv_obj_set_style_arc_color(K.ring, s.job() == JobState::Paused ? cAmber() : cGreen(), LV_PART_INDICATOR);
  lv_label_set_text_fmt(K.ringLbl, "%d%%", pr);
  if (active && s.remainingMin >= 0) {
    char hm[8];
    std::string t = fmtDuration(s.remainingMin) + " left";
    if (localTimeHM(s.remainingMin, hm, sizeof hm)) t += std::string("  •  ") + hm;
    lv_label_set_text(K.jobTime, t.c_str());
  } else {
    lv_label_set_text(K.jobTime, active ? "" : k.lastMessage.empty() ? "Idle" : k.lastMessage.c_str());
  }
  std::string ly = active && s.totalLayers > 0 ? "Layer " + std::to_string(s.layer) + " / " + std::to_string(s.totalLayers) : "";
  lv_label_set_text(K.jobLayer, ly.c_str());
  setEnabled(K.pauseBtn, active);
  lv_label_set_text(lv_obj_get_child(K.pauseBtn, 0), s.job() == JobState::Paused ? LV_SYMBOL_PLAY " Resume" : LV_SYMBOL_PAUSE " Pause");
  lv_obj_set_style_bg_color(K.pauseBtn, s.job() == JobState::Paused ? cGreen() : cAmber(), 0);
  bool pic = active && thumbnailSrc();
  if (pic && thumbnailVersion() != K.thumbVer) {
    K.thumbVer = thumbnailVersion();
    lv_image_set_src(K.thumb, thumbnailSrc());
    fit(K.thumb);
  }
  setVisible(K.thumb, pic);
  setVisible(K.art, !pic);
  if (!pic) printerArtSet(K.art, s);
  for (auto& hl : K.heatLbls) {
    float t, g;
    heaterVals(hl.second, t, g);
    std::string v = tStr(t) + (std::isnan(g) ? "°C" : " / " + tStr(g) + "°C");
    lv_label_set_text(hl.first, v.c_str());
    lv_obj_set_style_text_color(hl.first, !std::isnan(g) && g > 0 ? tempColor(t) : cText(), 0);
  }
  lv_label_set_text_fmt(K.fanLbl, "%d%%", std::max(0, s.fanPartPct));
  lv_label_set_text(K.lightLbl, s.chamberLight == 1 ? "On" : s.chamberLight == 0 ? "Off" : "--");
  lv_label_set_text_fmt(K.speedLbl, "%d%%", (int)lroundf(k.speedFactor * 100));
  lv_label_set_text_fmt(K.flowLbl, "%d%%", (int)lroundf(k.flowFactor * 100));
  char b[32];
  snprintf(b, sizeof b, "%+.3f mm", k.zOffset);
  lv_label_set_text(K.zoff, b);
  bool severe = false;
  std::string a = klipperAlertText(s, severe);
  setVisible(K.alert, !a.empty());
  if (!a.empty()) {
    lv_label_set_text(K.alertLbl, (LV_SYMBOL_WARNING "  " + a).c_str());
    lv_obj_set_style_bg_color(K.alert, severe ? cRed() : cAmber(), 0);
  }
}

// ------------------------------------------------------------------ Move
void jog(char axis, float dir) {
  if (!(S().homedX() && S().homedY() && S().homedZ())) {
    toast("Home the printer first", cAmber());
    return;
  }
  char g[64];
  snprintf(g, sizeof g, "G91\nG1 %c%.2f F%d\nG90", axis, dir * K.step, axis == 'Z' ? 600 : 6000);
  run(g);
}

void buildMove(lv_obj_t* p) {
  lv_obj_t* L = tile(p, 360, kH - 16);
  label(L, "Move  (mm per tap)", &lv_font_montserrat_14, cMuted());
  static const char* steps[] = {"0.1", "1", "10", "50", ""};
  lv_obj_t* seg = segmented(L, steps, 330, 40);
  lv_obj_align(seg, LV_ALIGN_TOP_LEFT, 0, 22);
  int si = K.step < 0.5f ? 0 : K.step < 5 ? 1 : K.step < 25 ? 2 : 3;
  lv_buttonmatrix_set_button_ctrl(seg, si, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(seg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    static const float v[] = {0.1f, 1, 10, 50};
    K.step = v[lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e))];
  });
  struct B { const char* t; int x, y; char ax; float d; };
  for (B b : {B{LV_SYMBOL_UP " Y+", 1, 0, 'Y', 1}, B{LV_SYMBOL_LEFT " X-", 0, 1, 'X', -1}, B{"X+ " LV_SYMBOL_RIGHT, 2, 1, 'X', 1},
              B{LV_SYMBOL_DOWN " Y-", 1, 2, 'Y', -1}}) {
    lv_obj_t* o = btn(L, b.t, cCard2(), 72, 60, [b] { jog(b.ax, b.d); });
    lv_obj_align(o, LV_ALIGN_TOP_LEFT, b.x * 80, 74 + b.y * 66);
  }
  lv_obj_t* hm = btn(L, LV_SYMBOL_HOME, cBlue(), 72, 60, [] { run("G28", "Homing"); });
  lv_obj_align(hm, LV_ALIGN_TOP_LEFT, 80, 140);
  lv_obj_t* zu = btn(L, LV_SYMBOL_UP " Z", cCard2(), 70, 60, [] { jog('Z', 1); });
  lv_obj_align(zu, LV_ALIGN_TOP_LEFT, 260, 74);
  lv_obj_t* zd = btn(L, LV_SYMBOL_DOWN " Z", cCard2(), 70, 60, [] { jog('Z', -1); });
  lv_obj_align(zd, LV_ALIGN_TOP_LEFT, 260, 206);
  K.posLbl = label(L, "", &lv_font_montserrat_14, cText());
  lv_obj_align(K.posLbl, LV_ALIGN_TOP_LEFT, 0, 274);
  lv_obj_t* r = row(L, 334, LV_SIZE_CONTENT);
  lv_obj_align(r, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  btn(r, "Home X", cCard2(), 74, 40, [] { run("G28 X"); });
  btn(r, "Home Y", cCard2(), 74, 40, [] { run("G28 Y"); });
  btn(r, "Home Z", cCard2(), 74, 40, [] { run("G28 Z"); });
  btn(r, "Motors off", cCard2(), 88, 40, [] { run("M84", "Motors off"); });
  if (has("quad_gantry_level")) btn(r, "QGL", cCard2(), 74, 40, [] { run("QUAD_GANTRY_LEVEL", "Levelling the gantry"); });
  if (has("z_tilt")) btn(r, "Z tilt", cCard2(), 74, 40, [] { run("Z_TILT_ADJUST", "Z tilt adjust"); });

  lv_obj_t* R = tile(p, kW - 16 - 370, kH - 16);
  lv_obj_align(R, LV_ALIGN_TOP_RIGHT, 0, 0);
  int rw = kW - 16 - 370 - 28;
  label(R, "Extruder  (mm)", &lv_font_montserrat_14, cMuted());
  static const char* lens[] = {"5", "10", "25", "50", ""};
  lv_obj_t* ls = segmented(R, lens, rw, 40);
  lv_obj_align(ls, LV_ALIGN_TOP_LEFT, 0, 22);
  lv_buttonmatrix_set_button_ctrl(ls, K.extLen == 5 ? 0 : K.extLen == 10 ? 1 : K.extLen == 25 ? 2 : 3, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(ls, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    static const int v[] = {5, 10, 25, 50};
    K.extLen = v[lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e))];
  });
  lv_obj_t* er = row(R, rw, 60);
  lv_obj_align(er, LV_ALIGN_TOP_LEFT, 0, 74);
  auto extrude = [](int sign) {
    float t = KI().activeTool < (int)KI().tools.size() ? KI().tools[KI().activeTool].temp : NAN;
    if (std::isnan(t) || t < 170) {
      toast("Heat the nozzle to 170°C or more first", cAmber());
      return;
    }
    run("M83\nG1 E" + std::to_string(sign * K.extLen) + " F300");
  };
  btn(er, LV_SYMBOL_DOWN " Extrude", cBlue(), (rw - 8) / 2, 54, [extrude] { extrude(1); });
  btn(er, LV_SYMBOL_UP " Retract", cCard2(), (rw - 8) / 2, 54, [extrude] { extrude(-1); });
  lv_obj_t* lr = row(R, rw, 60);
  lv_obj_align(lr, LV_ALIGN_TOP_LEFT, 0, 140);
  if (hasMacro("LOAD_FILAMENT")) btn(lr, "Load filament", cCard2(), (rw - 8) / 2, 50, [] { run("LOAD_FILAMENT", "Loading filament"); });
  if (hasMacro("UNLOAD_FILAMENT")) btn(lr, "Unload filament", cCard2(), (rw - 8) / 2, 50, [] { run("UNLOAD_FILAMENT", "Unloading"); });
  if (KI().tools.size() > 1) {   // toolchanger / IDEX: pick a tool
    lv_obj_t* tl = label(R, "Tools", &lv_font_montserrat_14, cMuted());
    lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 0, 206);
    lv_obj_t* tr = row(R, rw, 120);
    lv_obj_align(tr, LV_ALIGN_TOP_LEFT, 0, 230);
    for (size_t i = 0; i < KI().tools.size(); i++) {
      std::string n = "T" + std::to_string(i) + (KI().tools[i].type.empty() ? "" : "\n" + KI().tools[i].type);
      lv_obj_t* b = btn(tr, n.c_str(), (int)i == KI().activeTool ? cGreen() : cCard2(), 70, 54, [i] {
        run(KI().fused ? "FUSED_T T=" + std::to_string(i) : "T" + std::to_string(i), ("Tool T" + std::to_string(i)).c_str());
      });
      const std::string& c = KI().tools[i].color;
      if (!c.empty()) {
        lv_obj_set_style_border_width(b, 4, 0);
        lv_obj_set_style_border_side(b, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(strtoul(c.c_str(), nullptr, 16)), 0);
      }
    }
  }
}
void refreshMove() {
  if (!K.posLbl) return;
  const KlipperInfo& k = KI();
  char b[96];
  snprintf(b, sizeof b, "X %.1f   Y %.1f   Z %.2f   %s", std::isnan(k.pos[0]) ? 0.f : k.pos[0],
           std::isnan(k.pos[1]) ? 0.f : k.pos[1], std::isnan(k.pos[2]) ? 0.f : k.pos[2],
           S().homedX() && S().homedY() && S().homedZ() ? LV_SYMBOL_OK " homed" : LV_SYMBOL_WARNING " not homed");
  lv_label_set_text(K.posLbl, b);
}

// ------------------------------------------------------------------ Temp
void tempSample();
void buildTempChart(lv_obj_t* g);
void buildTemp(lv_obj_t* p) {
  lv_obj_t* pr = row(p, kW - 16, 56);
  struct Pre { const char* n; int e, b; };
  for (Pre x : {Pre{"PLA", 210, 60}, Pre{"PETG", 240, 80}, Pre{"ABS / ASA", 255, 100}, Pre{"TPU", 225, 50}, Pre{"Cooldown", 0, 0}}) {
    btn(pr, x.n, x.e ? cCard2() : cBlue(), (kW - 16 - 32) / 5, 50, [x] {
      if (!x.e) {
        run("TURN_OFF_HEATERS", "Heaters off");
        return;
      }
      setHeater(KI().activeTool, x.e);
      setHeater(100, x.b);
      toast((std::string(x.n) + " preheat").c_str(), cGreen());
    });
  }
  lv_obj_t* g = row(p, kW - 16, kH - 80);
  lv_obj_align(g, LV_ALIGN_TOP_LEFT, 0, 66);
  lv_obj_add_flag(g, LV_OBJ_FLAG_SCROLLABLE);
  K.heatLbls.clear();
  int tw = (kW - 16 - 8) / 2;
  for (int h : heaters()) {
    lv_obj_t* t = tile(g, tw, 92);
    label(t, heaterName(h).c_str(), &lv_font_montserrat_16, cMuted());
    lv_obj_t* v = label(t, "", &lv_font_montserrat_20, cText());
    lv_obj_align(v, LV_ALIGN_TOP_LEFT, 0, 26);
    K.heatLbls.push_back({v, h});
    if (h == 101 && !has("heater_generic chamber")) continue;   // sensor only
    lv_obj_t* r = row(t, 164, 44);
    lv_obj_align(r, LV_ALIGN_BOTTOM_RIGHT, 8, 4);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    btn(r, LV_SYMBOL_MINUS, cCard2(), 48, 40, [h] {
      float a, b;
      heaterVals(h, a, b);
      setHeater(h, std::max(0, (std::isnan(b) ? 0 : (int)b) - 5));
    });
    btn(r, LV_SYMBOL_PLUS, cCard2(), 48, 40, [h] {
      float a, b;
      heaterVals(h, a, b);
      setHeater(h, (std::isnan(b) ? 0 : (int)b) + 5);
    });
    btn(r, LV_SYMBOL_KEYBOARD, cBlue(), 48, 40, [h] { editHeaterK(h); });
  }
  tempSample();
  buildTempChart(g);
}
// temperature history for the graph (last 5 minutes, every 2 s), kept while the screen is open
struct THist { int printer = -1; std::vector<int> heaters; std::vector<std::vector<int16_t>> v; uint32_t last = 0; } TH;
constexpr int kTHPoints = 150;
lv_obj_t* tChart = nullptr;
std::vector<lv_chart_series_t*> tSeries;
void tempSample() {
  if (!slotP()) return;
  if (TH.printer != K.printer) { TH = THist(); TH.printer = K.printer; }
  if (TH.last && lv_tick_elaps(TH.last) < 2000) return;
  TH.last = lv_tick_get();
  std::vector<int> hs = heaters();
  if (hs != TH.heaters) { TH.heaters = hs; TH.v.assign(hs.size(), {}); }
  for (size_t i = 0; i < hs.size(); i++) {
    float t, g;
    heaterVals(hs[i], t, g);
    TH.v[i].push_back(std::isnan(t) ? (int16_t)0 : (int16_t)lroundf(t));
    if ((int)TH.v[i].size() > kTHPoints) TH.v[i].erase(TH.v[i].begin());
  }
}
lv_color_t heatColor(int h, int i) {
  static const uint32_t pal[] = {0xFF7A18, 0xF59E0B, 0xEC4899, 0xA855F7, 0x22D3EE, 0x84CC16};
  return h == 100 ? lv_color_hex(0x3B82F6) : h == 101 ? lv_color_hex(0x10B981) : lv_color_hex(pal[i % 6]);
}
void tempChartFill() {
  if (!tChart) return;
  int maxT = 50;
  for (size_t i = 0; i < TH.v.size() && i < tSeries.size(); i++) {
    int n = (int)TH.v[i].size();
    for (int k = 0; k < kTHPoints; k++) {
      int src = n - kTHPoints + k;
      int32_t v = src >= 0 ? TH.v[i][src] : LV_CHART_POINT_NONE;
      lv_chart_set_value_by_id(tChart, tSeries[i], k, v);
      if (src >= 0 && TH.v[i][src] > maxT) maxT = TH.v[i][src];
    }
  }
  lv_chart_set_range(tChart, LV_CHART_AXIS_PRIMARY_Y, 0, ((maxT + 24) / 25) * 25);
  lv_chart_refresh(tChart);
}
void buildTempChart(lv_obj_t* g) {
  lv_obj_t* t = tile(g, kW - 16 - 4, 186);
  lv_obj_t* hdr = label(t, "Temperatures - last 5 minutes", &lv_font_montserrat_14, cMuted());
  (void)hdr;
  tChart = lv_chart_create(t);
  lv_obj_set_size(tChart, kW - 60, 138);
  lv_obj_align(tChart, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_chart_set_type(tChart, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(tChart, kTHPoints);
  lv_chart_set_div_line_count(tChart, 4, 6);
  lv_obj_set_style_bg_opa(tChart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(tChart, 0, 0);
  lv_obj_set_style_line_color(tChart, lv_color_hex(0x2a2f3a), LV_PART_MAIN);
  lv_obj_set_style_size(tChart, 0, 0, LV_PART_INDICATOR);   // no dots, just lines
  lv_obj_set_style_line_width(tChart, 2, LV_PART_ITEMS);
  tSeries.clear();
  std::string legend;
  for (size_t i = 0; i < TH.heaters.size(); i++) {
    tSeries.push_back(lv_chart_add_series(tChart, heatColor(TH.heaters[i], (int)i), LV_CHART_AXIS_PRIMARY_Y));
  }
  lv_obj_t* lg = row(t, 520, 20);
  lv_obj_align(lg, LV_ALIGN_TOP_RIGHT, 0, -4);
  lv_obj_set_flex_align(lg, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  for (size_t i = 0; i < TH.heaters.size(); i++)
    label(lg, (LV_SYMBOL_MINUS " " + heaterName(TH.heaters[i])).c_str(), &lv_font_montserrat_14, heatColor(TH.heaters[i], (int)i));
  tempChartFill();
}

void refreshTemp() {
  static uint32_t lastFill = 0;
  if (tChart && lv_tick_elaps(lastFill) > 2000) { lastFill = lv_tick_get(); tempChartFill(); }
  for (auto& hl : K.heatLbls) {
    float t, g;
    heaterVals(hl.second, t, g);
    std::string v = tStr(t) + "°" + (std::isnan(g) ? "" : "  / " + tStr(g) + "°");
    lv_label_set_text(hl.first, v.c_str());
    lv_obj_set_style_text_color(hl.first, !std::isnan(g) && g > 0 ? tempColor(t) : cText(), 0);
  }
}

// ------------------------------------------------------------------ Files
struct Pic { std::vector<uint8_t> png; lv_image_dsc_t dsc; };
std::vector<Pic*> pics;
void clearPics() {
  for (Pic* p : pics) {
    lv_image_cache_drop(&p->dsc);
    delete p;
  }
  pics.clear();
}
const void* picFor(const std::vector<uint8_t>& png) {
  if (png.size() < 33) return nullptr;
  Pic* p = new Pic();
  p->png = png;
  memset(&p->dsc, 0, sizeof p->dsc);
  p->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  p->dsc.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
  const uint8_t* d = p->png.data();
  p->dsc.header.w = (uint32_t)d[16] << 24 | (uint32_t)d[17] << 16 | (uint32_t)d[18] << 8 | d[19];
  p->dsc.header.h = (uint32_t)d[20] << 24 | (uint32_t)d[21] << 16 | (uint32_t)d[22] << 8 | d[23];
  p->dsc.data = p->png.data();
  p->dsc.data_size = p->png.size();
  if (!p->dsc.header.w || !p->dsc.header.h || p->dsc.header.w > 2048 || p->dsc.header.h > 2048) {
    delete p;
    return nullptr;
  }
  pics.push_back(p);
  return &p->dsc;
}

void fileDialog(const RemoteFile& f, const std::string& path) {
  lv_obj_t* bg = overlay(LV_OPA_70);
  lv_obj_t* c = card(bg, 620, 340);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 150);
  FileThumb t;
  bool th = files().thumb(path, t);
  lv_obj_t* img = lv_image_create(c);
  lv_obj_set_size(img, 230, 230);
  lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CENTER);
  if (th) {
    const void* src = picFor(t.png);
    if (src) {
      lv_image_set_src(img, src);
      fit(img);
    }
  }
  lv_obj_t* n = wrapLabel(c, f.name, 320, &lv_font_montserrat_20, cText());
  lv_obj_align(n, LV_ALIGN_TOP_LEFT, 250, 0);
  std::string info;
  if (th && t.predictionSec) info += LV_SYMBOL_LOOP "  " + fmtDuration(t.predictionSec / 60) + "\n";
  if (th && t.weightG > 0) {
    char b[32];
    snprintf(b, sizeof b, "%.1f g filament", t.weightG);
    info += LV_SYMBOL_SHUFFLE "  " + std::string(b) + "\n";
  }
  char sz[32];
  snprintf(sz, sizeof sz, "%.1f MB", f.size / 1048576.0);
  info += LV_SYMBOL_SAVE "  " + std::string(sz);
  lv_obj_t* il = label(c, info.c_str(), &lv_font_montserrat_16, cMuted());
  lv_obj_set_style_text_line_space(il, 8, 0);
  lv_obj_align(il, LV_ALIGN_TOP_LEFT, 250, 80);
  lv_obj_t* r = row(c, 340, 52);
  lv_obj_align(r, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  btn(r, LV_SYMBOL_TRASH, cRed(), 56, 48, [bg, path] {
    confirm("Delete this file?", path.c_str(), "Delete", cRed(), [bg, path] {
      files().requestDelete(path);
      lv_obj_delete_async(bg);
    });
  });
  btn(r, "Close", cCard2(), 100, 48, [bg] { lv_obj_delete_async(bg); });
  btn(r, LV_SYMBOL_PLAY "  Print", cGreen(), 140, 48, [bg, path] {
    if (S().isPrinting()) {
      toast("A print is running", cAmber());
      return;
    }
    sendCmd(Commands().startFile(path, 1, false));
    lv_obj_delete_async(bg);
    toast("Starting print", cGreen());
    kmodeGoTo(kHome);
  });
}

lv_obj_t* fileGrid = nullptr;
void fillFiles() {
  if (!fileGrid) return;
  lv_obj_clean(fileGrid);
  clearPics();
  FileListing l = files().listing();
  K.listVer = l.version;
  K.thumbsVer = files().thumbsVersion();
  if (!l.ok && (l.busy || l.error.empty())) {
    label(fileGrid, "Loading...", &lv_font_montserrat_16, cMuted());
    return;
  }
  if (!l.ok) {
    label(fileGrid, l.error.c_str(), &lv_font_montserrat_16, cRed());
    return;
  }
  std::vector<std::pair<std::string, uint64_t>> want;
  std::string dir = K.dir == "/" ? "" : K.dir;
  for (const RemoteFile& f : l.files) {
    std::string path = dir + "/" + f.name;
    lv_obj_t* t = tapTile(fileGrid, 166, f.isDir ? 64 : 176, [f, path] {
      if (f.isDir) {
        K.dir = path;
        files().requestList(path);
        fillFiles();
      } else {
        fileDialog(f, path);
      }
    });
    if (f.isDir) {
      lv_obj_align(label(t, (LV_SYMBOL_DIRECTORY "  " + f.name).c_str(), &lv_font_montserrat_16, cText()), LV_ALIGN_LEFT_MID, 0, 0);
      continue;
    }
    want.push_back({path, f.size});
    FileThumb th;
    bool got = files().thumb(path, th);
    lv_obj_t* img = lv_image_create(t);
    lv_obj_set_size(img, 138, 110);
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CENTER);
    lv_obj_align(img, LV_ALIGN_TOP_MID, 0, -4);
    lv_obj_add_flag(img, LV_OBJ_FLAG_EVENT_BUBBLE);
    if (got) {
      const void* src = picFor(th.png);
      if (src) {
        lv_image_set_src(img, src);
        fit(img);
      }
    }
    lv_obj_t* nl = label(t, f.name.c_str(), &lv_font_montserrat_14, cText());
    lv_obj_set_size(nl, 138, 18);
    lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);
    lv_obj_align(nl, LV_ALIGN_BOTTOM_LEFT, 0, -18);
    std::string meta = got && th.predictionSec ? fmtDuration(th.predictionSec / 60) : "";
    if (got && th.weightG > 0) meta += (meta.empty() ? "" : "  •  ") + std::to_string((int)lroundf(th.weightG)) + " g";
    lv_obj_align(label(t, meta.c_str(), &lv_font_montserrat_14, cMuted()), LV_ALIGN_BOTTOM_LEFT, 0, 2);
  }
  if (!want.empty()) files().requestThumbs(want);
}
void buildFiles(lv_obj_t* p) {
  lv_obj_t* top = box(p, kW - 16, 48);
  btn(top, LV_SYMBOL_UP, cCard2(), 56, 44, [] {
    if (K.dir == "/") return;
    K.dir = K.dir.substr(0, K.dir.find_last_of('/'));
    if (K.dir.empty()) K.dir = "/";
    files().requestList(K.dir);
    kmodeGoTo(kFiles);
  });
  lv_obj_align(label(top, ("G-code  " + K.dir).c_str(), &lv_font_montserrat_16, cText()), LV_ALIGN_LEFT_MID, 68, 0);
  lv_obj_t* rf = btn(top, LV_SYMBOL_REFRESH, cCard2(), 56, 44, [] {
    files().requestList(K.dir);
    fillFiles();
  });
  lv_obj_align(rf, LV_ALIGN_RIGHT_MID, 0, 0);
  fileGrid = row(p, kW - 16, kH - 72);
  lv_obj_align(fileGrid, LV_ALIGN_TOP_LEFT, 0, 56);
  lv_obj_add_flag(fileGrid, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(fileGrid, LV_DIR_VER);
  files().requestList(K.dir);
  fillFiles();
}
void refreshFiles() {
  if (!fileGrid) return;
  if (files().listing().version != K.listVer || files().thumbsVersion() != K.thumbsVer) {
    lv_coord_t y = lv_obj_get_scroll_y(fileGrid);
    fillFiles();
    lv_obj_scroll_to_y(fileGrid, y, LV_ANIM_OFF);
  }
}

// ------------------------------------------------------------------ Macros
// favourites: per printer (by host / printer ID), shown first and on Home
std::string favKey() {
  const PrinterEntry& e = slotP()->cfg;
  std::string id = e.fusedPaired() ? e.serial : e.host;
  uint32_t h = 2166136261u;
  for (char c : id) h = (h ^ (uint8_t)c) * 16777619u;
  char b[16];
  snprintf(b, sizeof b, "mfav%08x", (unsigned)h);   // NVS keys are short
  return b;
}
std::string favCacheKey, favCache;   // NVS read once per printer
const std::string& favRaw() {
  std::string k = favKey();
  if (k != favCacheKey) { favCacheKey = k; favCache = storeLoad(k.c_str()); }
  return favCache;
}
std::vector<std::string> favs() {
  std::vector<std::string> v;
  std::string all = favRaw(), w;
  for (char c : all) {
    if (c == ',') { if (!w.empty()) v.push_back(w); w.clear(); }
    else w += c;
  }
  if (!w.empty()) v.push_back(w);
  return v;
}
bool isFav(const std::string& m) {
  for (auto& f : favs()) if (KlipperInfo::eqNoCase(f, m)) return true;
  return false;
}
void toggleFav(const std::string& m) {
  std::vector<std::string> v = favs(), out;
  bool was = false;
  for (auto& f : v) {
    if (KlipperInfo::eqNoCase(f, m)) was = true;
    else out.push_back(f);
  }
  if (!was) out.push_back(m);
  if (out.size() > 12) out.erase(out.begin());
  std::string all;
  for (auto& f : out) all += (all.empty() ? "" : ",") + f;
  storeSave(favKey().c_str(), all);
  favCache = all;
}
std::string macroSearch;
std::vector<std::pair<lv_obj_t*, std::string>> macroTiles;   // tile, upper-case "NAME help" for the search
void filterMacros() {
  std::string q = macroSearch;
  for (char& c : q) c = toupper((unsigned char)c);
  for (auto& t : macroTiles) setVisible(t.first, q.empty() || t.second.find(q) != std::string::npos);
}

void runMacro(const std::string& m, const std::string& params) {
  std::string g = m + (params.empty() ? "" : " " + params);
  auto go = [g, m] { run(g, ("Running " + m).c_str()); };
  if (S().isPrinting()) confirm(("Run " + m + " while printing?").c_str(), "Macros can move the toolhead or change temperatures.", "Run", cAmber(), go);
  else go();
}

void macroDialog(const std::string& m) {
  std::string help = KI().helpFor(m);
  const auto* ps = KI().paramsFor(m);
  lv_obj_t* bg = overlay(LV_OPA_COVER);
  lv_obj_set_style_pad_all(bg, 12, 0);
  label(bg, m.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_t* hl = wrapLabel(bg, help.empty() ? "Runs the printer's macro." : help, 560, &lv_font_montserrat_14, cMuted());
  lv_obj_align(hl, LV_ALIGN_TOP_LEFT, 0, 30);
  lv_obj_t* fav = btn(bg, isFav(m) ? LV_SYMBOL_OK " Favourite" : "+ Favourite", cCard2(), 140, 40, [m] {
    toggleFav(m);
    toast(isFav(m) ? "Added to favourites (also on Home)" : "Removed from favourites", cBlue());
  });
  lv_obj_align(fav, LV_ALIGN_TOP_RIGHT, -132, 0);
  lv_obj_t* cl = btn(bg, "Close", cCard2(), 120, 40, [bg] { lv_obj_delete_async(bg); });
  lv_obj_align(cl, LV_ALIGN_TOP_RIGHT, 0, 0);
  // one field per parameter found in the macro (pre-filled with its default), else a free field
  auto fields = std::make_shared<std::vector<std::pair<std::string, lv_obj_t*>>>();
  lv_obj_t* form = lv_obj_create(bg);
  lv_obj_set_size(form, 640, 120);
  lv_obj_align(form, LV_ALIGN_TOP_LEFT, 0, 66);
  lv_obj_set_style_bg_opa(form, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(form, 0, 0);
  lv_obj_set_style_pad_all(form, 0, 0);
  lv_obj_set_flex_flow(form, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(form, 8, 0);
  lv_obj_t* kb = keyboard(bg);
  lv_obj_set_size(kb, 776, 250);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  auto addField = [&](const std::string& name, const std::string& def, int w) {
    lv_obj_t* box = lv_obj_create(form);
    lv_obj_set_size(box, w, 56);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    label(box, name.empty() ? "Parameters" : name.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_t* ta = lv_textarea_create(box);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_text(ta, def.c_str());
    lv_textarea_set_placeholder_text(ta, name.empty() ? "e.g. TEMP=220" : "default");
    lv_obj_set_size(ta, w, 38);
    lv_obj_align(ta, LV_ALIGN_TOP_LEFT, 0, 18);
    lv_obj_add_event_cb(ta, [](lv_event_t* e) {
      lv_keyboard_set_textarea((lv_obj_t*)lv_event_get_user_data(e), (lv_obj_t*)lv_event_get_target(e));
    }, LV_EVENT_FOCUSED, kb);
    fields->push_back({name, ta});
  };
  if (ps && !ps->empty())
    for (auto& p : *ps) addField(p.name, p.def, ps->size() > 3 ? 150 : 200);
  else
    addField("", "", 560);
  if (!fields->empty()) lv_keyboard_set_textarea(kb, fields->front().second);
  lv_obj_t* runB = btn(bg, LV_SYMBOL_PLAY "  Run", cGreen(), 120, 48, [bg, fields, m] {
    std::string p;
    for (auto& f : *fields) {
      std::string v = lv_textarea_get_text(f.second);
      if (v.empty()) continue;
      if (f.first.empty()) p += (p.empty() ? "" : " ") + v;
      else p += (p.empty() ? "" : " ") + f.first + "=" + (v.find(' ') != std::string::npos ? "\"" + v + "\"" : v);
    }
    lv_obj_delete_async(bg);
    runMacro(m, p);
  });
  lv_obj_align(runB, LV_ALIGN_TOP_RIGHT, 0, 66);
}

void macroTile(lv_obj_t* g, const std::string& m, bool fused) {
  bool hasParams = KI().paramsFor(m) && !KI().paramsFor(m)->empty();
  lv_obj_t* t = tapTile(g, 226, 80, [m, hasParams] {
    if (hasParams) macroDialog(m);   // something to fill in
    else macroDialog(m);
  });
  lv_obj_t* n = label(t, ((isFav(m) ? LV_SYMBOL_OK " " : "") + m).c_str(), &lv_font_montserrat_14, fused ? lv_color_hex(0xF97316) : cText());
  lv_obj_set_size(n, 170, 18);
  lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
  std::string sub = KI().helpFor(m);
  if (hasParams) {
    std::string pl;
    for (auto& p : *KI().paramsFor(m)) pl += (pl.empty() ? "" : " ") + p.name;
    sub = (sub.empty() ? "" : sub + "  ") + "[" + pl + "]";
  }
  lv_obj_t* hl = label(t, sub.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_set_size(hl, 200, 36);
  lv_label_set_long_mode(hl, LV_LABEL_LONG_DOT);
  lv_obj_align(hl, LV_ALIGN_TOP_LEFT, 0, 22);
  // quick run without the dialog
  lv_obj_t* q = btn(t, LV_SYMBOL_PLAY, cCard2(), 36, 30, [m] { runMacro(m, ""); });
  lv_obj_align(q, LV_ALIGN_TOP_RIGHT, 6, -6);
  std::string key = m + " " + KI().helpFor(m);
  for (char& c : key) c = toupper((unsigned char)c);
  macroTiles.push_back({t, key});
}

void buildMacros(lv_obj_t* p) {
  if (KI().help.empty() && (!K.helpAskedAt || lv_tick_elaps(K.helpAskedAt) > 10000)) {
    K.helpAskedAt = lv_tick_get() | 1;
    slotP()->link.klipperGet("/printer/gcode/help");
  }
  lv_obj_t* top = row(p, kW - 16, 48);
  lv_obj_t* ta = lv_textarea_create(top);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_placeholder_text(ta, LV_SYMBOL_EYE_OPEN "  Search macros");
  lv_textarea_set_text(ta, macroSearch.c_str());
  lv_obj_set_size(ta, 340, 44);
  onEvent(ta, LV_EVENT_FOCUSED, [ta](lv_event_t*) {
    lv_obj_t* kb = keyboard(K.root);
    lv_obj_set_size(kb, kW, 240);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, [](lv_event_t* e) { lv_obj_delete_async((lv_obj_t*)lv_event_get_target(e)); }, LV_EVENT_READY, nullptr);
    lv_obj_add_event_cb(kb, [](lv_event_t* e) { lv_obj_delete_async((lv_obj_t*)lv_event_get_target(e)); }, LV_EVENT_CANCEL, nullptr);
  });
  onEvent(ta, LV_EVENT_VALUE_CHANGED, [ta](lv_event_t*) {
    macroSearch = lv_textarea_get_text(ta);
    filterMacros();
  });
  const KlipperInfo& k = KI();
  std::string cnt = std::to_string(k.macros.size()) + " macros  •  tap for options, " LV_SYMBOL_PLAY " runs now";
  label(top, cnt.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_t* g = row(p, kW - 16, kH - 16 - 56);
  lv_obj_align(g, LV_ALIGN_TOP_LEFT, 0, 56);
  lv_obj_add_flag(g, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(g, LV_DIR_VER);
  macroTiles.clear();
  auto match = [](const std::string&) { return true; };
  int shown = 0;
  for (const std::string& m : k.macros)   // favourites first
    if (isFav(m) && match(m)) { macroTile(g, m, m.rfind("FUSED_", 0) == 0); shown++; }
  for (int pass = 0; pass < 2; pass++)
    for (const std::string& m : k.macros) {
      bool f = m.rfind("FUSED_", 0) == 0;
      if (f != (pass == 1) || isFav(m) || !match(m)) continue;
      if (f && !k.fused) continue;
      macroTile(g, m, f);
      shown++;
    }
  if (!shown) label(g, "No macros on this printer.", &lv_font_montserrat_16, cMuted());
  filterMacros();
}

// ------------------------------------------------------------------ Console
void fillConsole() {
  if (!K.consoleList) return;
  lv_obj_clean(K.consoleList);
  const auto& c = KI().console;
  size_t from = c.size() > 40 ? c.size() - 40 : 0;
  for (size_t i = from; i < c.size(); i++) {
    const auto& l = c[i];
    bool err = l.text.rfind("!!", 0) == 0 || l.text.find("Error") != std::string::npos;
    wrapLabel(K.consoleList, (l.cmd ? "> " : "") + l.text, kW - 48, &lv_font_montserrat_14,
              l.cmd ? cBlue() : err ? cRed() : cText());
  }
  if (c.empty()) label(K.consoleList, "Replies from the printer appear here.", &lv_font_montserrat_14, cMuted());
  K.consoleVer = KI().consoleVersion;
  lv_obj_update_layout(K.consoleList);
  lv_obj_scroll_to_y(K.consoleList, LV_COORD_MAX, LV_ANIM_OFF);
}
void buildConsole(lv_obj_t* p) {
  K.consoleList = lv_obj_create(p);
  lv_obj_set_size(K.consoleList, kW - 16, kH - 132);
  lv_obj_set_style_bg_color(K.consoleList, lv_color_hex(0x0b0d10), 0);
  lv_obj_set_style_border_width(K.consoleList, 0, 0);
  lv_obj_set_style_radius(K.consoleList, 12, 0);
  lv_obj_set_flex_flow(K.consoleList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(K.consoleList, 2, 0);
  lv_obj_set_scroll_dir(K.consoleList, LV_DIR_VER);
  lv_obj_t* qr = row(p, kW - 16, 44);
  lv_obj_align(qr, LV_ALIGN_TOP_LEFT, 0, kH - 124);
  for (const char* q : {"G28", "M114", "QUERY_ENDSTOPS", "QUERY_PROBE", "TURN_OFF_HEATERS", "STATUS"}) {
    lv_obj_t* b = btn(qr, q, cCard2(), LV_SIZE_CONTENT, 40, [q] { run(q); });
    lv_obj_set_style_pad_hor(b, 10, 0);
  }
  lv_obj_t* ta = lv_textarea_create(p);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_placeholder_text(ta, "Type G-code ...");
  lv_obj_set_size(ta, kW - 16 - 110, 48);
  lv_obj_align(ta, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t* sb = btn(p, LV_SYMBOL_RIGHT "  Send", cBlue(), 100, 48, [ta] {
    std::string g = lv_textarea_get_text(ta);
    if (g.empty()) return;
    run(g);
    lv_textarea_set_text(ta, "");
  });
  lv_obj_align(sb, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onEvent(ta, LV_EVENT_FOCUSED, [ta](lv_event_t*) {
    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_set_size(scrim, 800, 480);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_40, 0);
    lv_obj_set_style_border_width(scrim, 0, 0);
    lv_obj_set_style_radius(scrim, 0, 0);
    lv_obj_set_style_pad_all(scrim, 0, 0);
    lv_obj_remove_flag(scrim, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(scrim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* kbw = lv_obj_create(scrim);
    lv_obj_set_size(kbw, 800, 260);
    lv_obj_align(kbw, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(kbw, cCard(), 0);
    lv_obj_set_style_pad_all(kbw, 6, 0);
    lv_obj_set_style_border_width(kbw, 0, 0);
    lv_obj_remove_flag(kbw, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* ta2 = lv_textarea_create(kbw);
    lv_textarea_set_one_line(ta2, true);
    lv_textarea_set_placeholder_text(ta2, "Type G-code ...");
    lv_textarea_set_text(ta2, lv_textarea_get_text(ta));
    lv_obj_set_size(ta2, 570, 44);
    lv_obj_align(ta2, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t* send2 = btn(kbw, LV_SYMBOL_RIGHT "  Send", cBlue(), 104, 44, [scrim, ta, ta2] {
      std::string g = lv_textarea_get_text(ta2);
      if (!g.empty()) run(g);
      lv_textarea_set_text(ta, "");
      lv_obj_delete_async(scrim);
    });
    lv_obj_align(send2, LV_ALIGN_TOP_RIGHT, -110, 0);
    lv_obj_t* close2 = btn(kbw, "Close", cCard2(), 100, 44, [scrim, ta, ta2] {
      lv_textarea_set_text(ta, lv_textarea_get_text(ta2));
      lv_obj_delete_async(scrim);
    });
    lv_obj_align(close2, LV_ALIGN_TOP_RIGHT, 0, 0);
    onClick(scrim, [scrim, ta, ta2] {
      lv_textarea_set_text(ta, lv_textarea_get_text(ta2));
      lv_obj_delete_async(scrim);
    });
    lv_obj_t* kb = keyboard(kbw);
    lv_obj_set_size(kb, 788, 200);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, ta2);
    onEvent(kb, LV_EVENT_READY, [scrim, ta, ta2](lv_event_t*) {
      std::string g = lv_textarea_get_text(ta2);
      if (!g.empty()) run(g);
      lv_textarea_set_text(ta, "");
      lv_obj_delete_async(scrim);
    });
    onEvent(kb, LV_EVENT_CANCEL, [scrim, ta, ta2](lv_event_t*) {
      lv_textarea_set_text(ta, lv_textarea_get_text(ta2));
      lv_obj_delete_async(scrim);
    });
  });
  fillConsole();
}

// ------------------------------------------------------------------ Tune
struct Cal { const char* t; const char* w; const char* g; const char* needs; };
lv_obj_t* tuneOut = nullptr;
void buildTune(lv_obj_t* p) {
  const KlipperInfo& k = KI();
  std::vector<Cal> items;
  if (k.fused)
    items = {{"Self-test", "Heaters, fans, motors, probe, camera", "FUSED_SELFTEST", "macro:FUSED_SELFTEST"},
             {"Setup wizard", "Homing, PID, mesh, shaper, belts", "FUSED_SETUP", "macro:FUSED_SETUP"},
             {"Resonance lab", "Input shaper, easy results", "FUSED_RESONANCE_TEST", "macro:FUSED_RESONANCE_TEST resonance_tester"},
             {"Belt tension", "Which belt to tighten", "FUSED_BELT_TEST", "macro:FUSED_BELT_TEST resonance_tester"},
             {"Motor noise", "Quieter steppers (TMC)", "FUSED_MOTOR_NOISE", "macro:FUSED_MOTOR_NOISE tmc"},
             {"Bed mesh", "Heats the bed and probes", "FUSED_MESH", "macro:FUSED_MESH bed_mesh"},
             {"PA scan", "Camera-checked pressure advance", "FUSED_PA_SCAN", "macro:FUSED_PA_SCAN webcam"},
             {"Tool offsets", "Toolchanger XY / Z", "FUSED_TOOL_CAL", "macro:FUSED_TOOL_CAL tools"},
             {"Step check", "Skipped-step reference", "FUSED_STEP_CHECK", "macro:FUSED_STEP_CHECK"},
             {"PID hotend", "PID_CALIBRATE 220°C", "PID_CALIBRATE HEATER=extruder TARGET=220", ""},
             {"PID bed", "PID_CALIBRATE 60°C", "PID_CALIBRATE HEATER=heater_bed TARGET=60", "heater_bed"},
             {"Save config", "Store the results", "SAVE_CONFIG", ""}};
  else
    items = {{"Bed mesh", "BED_MESH_CALIBRATE", "BED_MESH_CALIBRATE", "bed_mesh"},
             {"Quad gantry level", "QUAD_GANTRY_LEVEL", "G28\nQUAD_GANTRY_LEVEL", "quad_gantry_level"},
             {"Z tilt", "Z_TILT_ADJUST", "G28\nZ_TILT_ADJUST", "z_tilt"},
             {"Input shaper", "SHAPER_CALIBRATE", "SHAPER_CALIBRATE", "resonance_tester"},
             {"Screws tilt", "SCREWS_TILT_CALCULATE", "SCREWS_TILT_CALCULATE", "screws_tilt_adjust"},
             {"Probe accuracy", "PROBE_ACCURACY", "G28\nPROBE_ACCURACY", "probe|bltouch|probe_eddy_current|beacon|cartographer"},
             {"PID hotend", "PID_CALIBRATE 220°C", "PID_CALIBRATE HEATER=extruder TARGET=220", ""},
             {"PID bed", "PID_CALIBRATE 60°C", "PID_CALIBRATE HEATER=heater_bed TARGET=60", "heater_bed"},
             {"Save config", "Store the results", "SAVE_CONFIG", ""}};
  lv_obj_t* L = row(p, 444, kH - 16);
  lv_obj_add_flag(L, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(L, LV_DIR_VER);
  bool busy = S().isPrinting();
  for (const Cal& c : items) {
    if (!needsOk(c.needs)) continue;   // only what this printer really has
    std::string g = c.g, t = c.t;
    lv_obj_t* tl = tapTile(L, 216, 84, [g, t, busy] {
      if (busy) {
        toast("Not while printing", cAmber());
        return;
      }
      confirm((t + "?").c_str(), "Clear the bed. The printer moves and heats during this.", "Start", cBlue(),
              [g, t] { run(g, (t + " started").c_str()); });
    });
    label(tl, c.t, &lv_font_montserrat_16, busy ? cMuted() : cText());
    lv_obj_align(wrapLabel(tl, c.w, 190, &lv_font_montserrat_14, cMuted()), LV_ALIGN_TOP_LEFT, 0, 24);
  }
  lv_obj_t* R = tile(p, kW - 16 - 454, kH - 16);
  lv_obj_align(R, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_set_flex_flow(R, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(R, 8, 0);
  int rw = kW - 16 - 454 - 28;
  label(R, "Bed mesh", &lv_font_montserrat_14, cMuted());
  if (k.mesh.empty() || k.mesh[0].empty()) {
    wrapLabel(R, has("bed_mesh") ? "No mesh loaded yet. Run Bed mesh." : "This printer has no [bed_mesh].", rw,
              &lv_font_montserrat_14, cText());
  } else {
    float mn = 1e9f, mx = -1e9f;
    for (auto& r : k.mesh) for (float v : r) { mn = std::min(mn, v); mx = std::max(mx, v); }
    float amp = std::max(0.02f, std::max(std::fabs(mn), std::fabs(mx)));
    int rows = (int)k.mesh.size(), cols = (int)k.mesh[0].size();
    int cell = std::max(8, std::min(rw / cols, 150 / rows));
    lv_obj_t* grid = box(R, cell * cols, cell * rows);
    for (int y = 0; y < rows; y++)
      for (int x = 0; x < cols && x < (int)k.mesh[y].size(); x++) {
        float f = k.mesh[y][x] / amp;   // -1 blue, 0 green, +1 red
        lv_color_t c = f < 0 ? lv_color_mix(lv_color_hex(0x3b82f6), lv_color_hex(0x22c55e), (uint8_t)(255 * -f))
                             : lv_color_mix(lv_color_hex(0xef4444), lv_color_hex(0x22c55e), (uint8_t)(255 * f));
        lv_obj_t* o = lv_obj_create(grid);
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, cell - 2, cell - 2);
        lv_obj_set_pos(o, x * cell, (rows - 1 - y) * cell);   // front row at the bottom
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(o, c, 0);
        lv_obj_set_style_radius(o, 3, 0);
      }
    char b[96];
    snprintf(b, sizeof b, "Range %.3f mm   (%.3f to %+.3f)", mx - mn, mn, mx);
    label(R, b, &lv_font_montserrat_14, mx - mn > 0.25f ? cAmber() : cText());
    if (k.meshProfile.size()) label(R, ("Profile: " + k.meshProfile).c_str(), &lv_font_montserrat_14, cMuted());
  }
  label(R, "Latest output", &lv_font_montserrat_14, cMuted());
  tuneOut = wrapLabel(R, "", rw, &lv_font_montserrat_14, cText());
  if (k.fwRetraction) {   // [firmware_retraction]: G10 / G11 settings, live
    label(R, "Firmware retraction", &lv_font_montserrat_14, cMuted());
    struct RV { const char* n; const char* key; float step; float v; };
    for (RV r : {RV{"Length", "RETRACT_LENGTH", 0.1f, k.retractLen}, RV{"Speed", "RETRACT_SPEED", 5.f, k.retractSpeed},
                 RV{"Extra on unretract", "UNRETRACT_EXTRA_LENGTH", 0.05f, k.unretractExtra}, RV{"Unretract speed", "UNRETRACT_SPEED", 5.f, k.unretractSpeed}}) {
      lv_obj_t* rr = row(R, rw, 40);
      char b[48];
      snprintf(b, sizeof b, "%s  %.2f", r.n, r.v);
      lv_obj_t* l = label(rr, b, &lv_font_montserrat_14, cText());
      lv_obj_set_width(l, rw - 110);
      std::string key = r.key;
      float v = r.v, st = r.step;
      btn(rr, LV_SYMBOL_MINUS, cCard2(), 48, 36, [key, v, st] {
        char g[64];
        snprintf(g, sizeof g, "SET_RETRACTION %s=%.2f", key.c_str(), std::max(0.f, v - st));
        run(g);
      });
      btn(rr, LV_SYMBOL_PLUS, cCard2(), 48, 36, [key, v, st] {
        char g[64];
        snprintf(g, sizeof g, "SET_RETRACTION %s=%.2f", key.c_str(), v + st);
        run(g);
      });
    }
  }
}
void refreshTune() {
  if (!tuneOut) return;
  const auto& c = KI().console;
  std::string t;
  int n = 0;
  for (size_t i = c.size(); i-- > 0 && n < 6;)
    if (!c[i].cmd) {
      t = c[i].text + (t.empty() ? "" : "\n" + t);
      n++;
    }
  lv_label_set_text(tuneOut, t.empty() ? "Nothing yet." : t.c_str());
}

// ------------------------------------------------------------------ Fused
void setChecks(const std::vector<FusedCheck>& checks) {
  run("SET_GCODE_VARIABLE MACRO=_FUSED_GUARD VARIABLE=checks_cfg VALUE='" + fusedChecksLiteral(checks) + "'");
}
void buildFused(lv_obj_t* p) {
  const KlipperInfo& k = KI();
  int half = (kW - 16 - 10) / 2, in = half - 28;
  lv_obj_t* L = column(p, half, kH - 16);
  // AI Guard
  lv_obj_t* g = flexTile(L, half);
  lv_obj_t* gh = box(g, in, 34);
  label(gh, "AI Guard", &lv_font_montserrat_16, cText());
  lv_obj_t* sw = lv_switch_create(gh);
  lv_obj_set_size(sw, 60, 32);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
  if (k.guardEnabled) lv_obj_add_state(sw, LV_STATE_CHECKED);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw](lv_event_t*) {
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    run(std::string("SET_GCODE_VARIABLE MACRO=_FUSED_GUARD VARIABLE=enabled VALUE=") + (on ? "True" : "False"),
        on ? "AI Guard on" : "AI Guard off");
  });
  char b[96];
  snprintf(b, sizeof b, "%s  •  failure score %d%%", k.guardState.empty() ? "idle" : k.guardState.c_str(), (int)lroundf(k.guardScore * 100));
  label(g, b, &lv_font_montserrat_14, k.guardState == "alert" ? cRed() : cMuted());
  label(g, "Sensitivity", &lv_font_montserrat_14, cMuted());
  lv_obj_t* slider = lv_slider_create(g);
  lv_obj_set_size(slider, in - 20, 14);
  lv_slider_set_range(slider, 30, 90);
  lv_slider_set_value(slider, 120 - (int)lroundf(k.guardThreshold * 100), LV_ANIM_OFF);   // right = more sensitive
  onEvent(slider, LV_EVENT_RELEASED, [slider](lv_event_t*) {
    char g2[96];
    snprintf(g2, sizeof g2, "SET_GCODE_VARIABLE MACRO=_FUSED_GUARD VARIABLE=threshold VALUE=%.2f",
             (120 - lv_slider_get_value(slider)) / 100.0);
    run(g2, "Sensitivity saved");
  });
  lv_obj_t* chips = row(g, in, LV_SIZE_CONTENT);
  for (size_t i = 0; i < k.guardChecks.size(); i++) {
    const FusedCheck& c = k.guardChecks[i];
    bool bad = c.state == "alert" || c.state == "warn";
    std::string t = std::string(!c.on ? "" : bad ? LV_SYMBOL_WARNING " " : LV_SYMBOL_OK " ") + pretty(c.name) +
                    (c.on && c.action == "notify" ? " (tell)" : "");
    lv_obj_t* ch = btn(chips, t.c_str(), !c.on ? cCard2() : bad ? cRed() : lv_color_mix(cGreen(), cCard2(), 110),
                       LV_SIZE_CONTENT, 36, [i] {   // pause -> notify only -> off -> pause
                         std::vector<FusedCheck> cs = KI().guardChecks;
                         FusedCheck& x = cs[i];
                         if (x.on && x.action != "notify") x.action = "notify";
                         else if (x.on) x.on = false;
                         else { x.on = true; x.action = "pause"; }
                         setChecks(cs);
                       });
    lv_obj_set_style_pad_hor(ch, 10, 0);
    lv_obj_set_style_radius(ch, 18, 0);
  }
  label(g, "Tap a check:  pause  >  tell only  >  off", &lv_font_montserrat_14, cMuted());
  lv_obj_t* gr = row(g, in, LV_SIZE_CONTENT);
  btn(gr, "Plate reference", cCard2(), 142, 40, [] { run("FUSED_GUARD_REFERENCE", "Taking a reference photo"); });
  btn(gr, "Preflight check", cCard2(), 142, 40, [] { run("FUSED_GUARD_PREFLIGHT", "Checking the plate"); });
  btn(gr, LV_SYMBOL_VIDEO " Camera", cCard2(), 110, 40, [] { cameraOpen(K.printer); });
  if (k.guardState == "alert") {
    btn(gr, "False alarm", cAmber(), 130, 40, [] {
      run("FUSED_GUARD_FEEDBACK KIND=false CHECK=" + (KI().guardAlert.empty() ? std::string("spaghetti") : KI().guardAlert) +
          "\nFUSED_GUARD_DISMISS", "Thanks - Guard learns from this");
    });
    if (S().job() == JobState::Paused)
      btn(gr, LV_SYMBOL_PLAY " Resume", cGreen(), 120, 40, [] {
        run("FUSED_GUARD_DISMISS");
        sendCmd(Commands().resume());
      });
  }
  // health
  lv_obj_t* h = flexTile(L, half);
  std::string ht = "Health  " + (k.healthScore >= 0 ? std::to_string(k.healthScore) : std::string("--"));
  label(h, ht.c_str(), &lv_font_montserrat_16, k.healthScore >= 80 ? cGreen() : k.healthScore >= 60 ? cAmber() : cRed());
  for (const std::string& a : k.healthAlerts) wrapLabel(h, LV_SYMBOL_BELL "  " + a, in, &lv_font_montserrat_14, cAmber());
  if (k.healthAlerts.empty()) label(h, "Heaters, fans, drivers and motion look normal.", &lv_font_montserrat_14, cMuted());
  lv_obj_t* hr = row(h, in, LV_SIZE_CONTENT);
  if (!k.healthAlerts.empty()) btn(hr, "Acknowledge", cCard2(), 120, 40, [] { run("FUSED_HEALTH_ACK", "Acknowledged"); });
  btn(hr, "Relearn heaters", cCard2(), 140, 40, [] { run("FUSED_WATCH_RELEARN", "Relearning heater behaviour"); });
  // power loss
  if (k.plrAvailable && !S().isPrinting()) {
    lv_obj_t* pl = flexTile(L, half);
    char pb[160];
    snprintf(pb, sizeof pb, LV_SYMBOL_POWER "  %s stopped at layer %d (Z %.1f mm). Fused OS can continue from there.",
             k.plrFile.c_str(), k.plrLayer, std::isnan(k.plrZ) ? 0.f : k.plrZ);
    wrapLabel(pl, pb, in, &lv_font_montserrat_14, cText());
    lv_obj_t* pr = row(pl, in, LV_SIZE_CONTENT);
    btn(pr, LV_SYMBOL_PLAY " Resume print", cGreen(), 150, 40, [] {
      confirm("Resume after power loss?", "Check the part is still on the plate. The printer heats, homes X/Y and continues.",
              "Resume", cGreen(), [] { run("FUSED_PLR_RESUME", "Resuming..."); });
    });
    btn(pr, "Discard", cCard2(), 100, 40, [] { run("FUSED_PLR_CLEAR"); });
  }

  lv_obj_t* R = column(p, half, kH - 16);
  lv_obj_align(R, LV_ALIGN_TOP_RIGHT, 0, 0);
  // maintenance
  lv_obj_t* m = flexTile(R, half);
  label(m, "Maintenance", &lv_font_montserrat_16, cText());
  for (const auto& t : k.maintTasks) {
    lv_obj_t* r = box(m, in, 50);
    lv_obj_t* n = label(r, t.name.c_str(), &lv_font_montserrat_14, t.pct >= 1 ? cAmber() : cText());
    lv_obj_set_size(n, in - 84, 18);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_t* bar = lv_bar_create(r);
    lv_obj_set_size(bar, in - 84, 8);
    lv_bar_set_range(bar, 0, 100);
    lv_bar_set_value(bar, std::min(100, (int)lroundf(t.pct * 100)), LV_ANIM_OFF);
    lv_obj_set_style_bg_color(bar, cCard2(), 0);
    lv_obj_set_style_bg_color(bar, t.pct >= 1 ? cRed() : t.pct > 0.8f ? cAmber() : cGreen(), LV_PART_INDICATOR);
    lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 0, 22);
    lv_obj_align(label(r, t.label.c_str(), &lv_font_montserrat_14, cMuted()), LV_ALIGN_TOP_LEFT, 0, 32);
    std::string id = t.id;
    lv_obj_t* d = btn(r, "Done", cCard2(), 72, 36, [id] { run("FUSED_MAINT_DONE TASK=" + id, "Marked done"); });
    lv_obj_align(d, LV_ALIGN_RIGHT_MID, 0, 0);
  }
  if (k.maintTasks.empty()) label(m, "No tasks reported yet.", &lv_font_montserrat_14, cMuted());
  // dryer
  if (k.dryer) {
    lv_obj_t* d = flexTile(R, half);
    char t[96];
    if (k.dryLeftMin > 0) snprintf(t, sizeof t, "Dryer  %d°C  •  %s left", k.dryTemp, fmtDuration(k.dryLeftMin).c_str());
    else snprintf(t, sizeof t, "Dryer  off");
    label(d, t, &lv_font_montserrat_16, k.dryLeftMin > 0 ? cAmber() : cText());
    lv_obj_t* r = row(d, in, LV_SIZE_CONTENT);
    if (k.dryLeftMin > 0) btn(r, "Stop", cRed(), 90, 40, [] { run("FUSED_DRY_STOP", "Dryer off"); });
    else
      for (auto x : {std::make_pair("PLA 50°", "FUSED_DRY TEMP=50 HOURS=4"), std::make_pair("PETG 60°", "FUSED_DRY TEMP=60 HOURS=4"),
                     std::make_pair("Nylon 70°", "FUSED_DRY TEMP=70 HOURS=8")})
        btn(r, x.first, cCard2(), 100, 40, [x] { run(x.second, "Drying"); });
  }
  // lights
  lv_obj_t* li = flexTile(R, half);
  label(li, "Lights", &lv_font_montserrat_16, cText());
  lv_obj_t* lr = row(li, in, LV_SIZE_CONTENT);
  btn(lr, "On", cCard2(), 80, 40, [] { run("FUSED_LIGHTS_ON"); });
  btn(lr, "Off", cCard2(), 80, 40, [] { run("FUSED_LIGHTS_OFF"); });
  if (k.ledBrightness >= 0) {
    lv_obj_t* bs = lv_slider_create(li);
    lv_obj_set_size(bs, in - 20, 14);
    lv_slider_set_range(bs, 5, 100);
    lv_slider_set_value(bs, (int)lroundf(k.ledBrightness * 100), LV_ANIM_OFF);
    onEvent(bs, LV_EVENT_RELEASED, [bs](lv_event_t*) {
      char g2[64];
      snprintf(g2, sizeof g2, "FUSED_LED_BRIGHTNESS VALUE=%.2f", lv_slider_get_value(bs) / 100.0);
      run(g2);
    });
  }
  // phone link (FusedCloud app)
  lv_obj_t* ph = flexTile(R, half);
  label(ph, ("FusedCloud app  •  " + std::to_string(k.linkDevices) + " / 3 phones").c_str(), &lv_font_montserrat_16, cText());
  if (!k.pairUrl.empty()) {
    lv_obj_t* qb = lv_obj_create(ph);
    lv_obj_set_size(qb, 176, 176);
    lv_obj_set_style_bg_color(qb, lv_color_white(), 0);
    lv_obj_set_style_border_width(qb, 0, 0);
    lv_obj_remove_flag(qb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* q = lv_qrcode_create(qb);
    lv_qrcode_set_size(q, 156);
    lv_qrcode_set_dark_color(q, lv_color_black());
    lv_qrcode_set_light_color(q, lv_color_white());
    lv_qrcode_update(q, k.pairUrl.c_str(), (uint32_t)k.pairUrl.size());
    lv_obj_center(q);
    label(ph, "Scan with the phone camera (valid 5 minutes).", &lv_font_montserrat_14, cMuted());
  } else if (k.linkDevices >= 3) {
    label(ph, "3 phones connected (maximum). Remove one in the app first.", &lv_font_montserrat_14, cMuted());
  } else {
    btn(ph, LV_SYMBOL_PLUS "  Connect a phone", cBlue(), 200, 44, [] { run("FUSED_LINK_PAIR", "Making a pairing code..."); });
  }
}

// ------------------------------------------------------------------ System
void buildSystem(lv_obj_t* p) {
  const KlipperInfo& k = KI();
  if (k.updates.empty()) slotP()->link.klipperGet("/machine/update/status?refresh=false");
  int half = (kW - 16 - 10) / 2, in = half - 28;
  lv_obj_t* L = column(p, half, kH - 16);
  lv_obj_t* info = flexTile(L, half);
  std::string t = "Klipper: " + (k.klippyState.empty() ? std::string("connecting") : k.klippyState) +
                  (k.klippyMessage.empty() || k.klippyState == "ready" ? "" : "\n" + k.klippyMessage) +
                  (k.softwareVersion.empty() ? "" : "\nVersion: " + k.softwareVersion) +
                  (k.hostname.empty() ? "" : "\nHost: " + k.hostname) + "\nKinematics: " +
                  (k.kinematics.empty() ? "--" : k.kinematics) + (k.fused ? "\nFused OS: yes" : "") +
                  "\nAddress: " + slotP()->cfg.host + ":" + std::to_string(slotP()->cfg.port ? slotP()->cfg.port : 7125);
  lv_obj_set_style_text_line_space(wrapLabel(info, t, in, &lv_font_montserrat_14, cText()), 4, 0);
  lv_obj_t* a = flexTile(L, half);
  lv_obj_t* ar = row(a, in, LV_SIZE_CONTENT);
  auto act = [&](const char* name, lv_color_t col, const char* what, const char* path) {
    std::string n = name, w = what, pa = path;
    btn(ar, name, col, (in - 8) / 2, 48, [n, w, pa] {
      confirm((n + "?").c_str(), w.c_str(), n.c_str(), cRed(), [pa, n] { post(pa, (n + "...").c_str()); });
    });
  };
  act("Restart Klipper", cCard2(), "Reloads printer.cfg. A running print stops.", "/printer/restart");
  act("Firmware restart", cCard2(), "Restarts the printer's boards. A running print stops.", "/printer/firmware_restart");
  act("Restart Moonraker", cCard2(), "The panel reconnects by itself.", "/server/restart");
  act("Reboot host", cAmber(), "The Raspberry Pi restarts (about a minute).", "/machine/reboot");
  act("Shut down host", cRed(), "Turns the Raspberry Pi off. Power it on again by hand.", "/machine/shutdown");
  btn(ar, LV_SYMBOL_WARNING " EMERGENCY STOP", cRed(), in, 52, [] { post("/printer/emergency_stop", "Emergency stop"); });
  // power devices (Moonraker [power] sections): printer PSU, lights, enclosure fan ...
  if (!K.powerAsked) {
    K.powerAsked = true;
    slotP()->link.klipperGet("/machine/device_power/devices");
    slotP()->link.klipperGet("/server/history/list?limit=10&order=desc");
    slotP()->link.klipperGet(moonrakerBoardsPath(k));
    slotP()->link.klipperGet("/machine/system_info");
  }
  // boards: mainboard, toolhead / CAN boards, host computer
  {
    lv_obj_t* bt = flexTile(L, half);
    label(bt, LV_SYMBOL_SETTINGS "  Boards", &lv_font_montserrat_16, cText());
    std::string b;
    for (const auto& m : k.mcus) {
      b += m.name + ": " + (m.chip.empty() ? std::string("?") : m.chip);
      if (m.freqMhz > 0) b += "  " + std::to_string((int)lroundf(m.freqMhz)) + " MHz";
      if (m.loadPct >= 0) b += "  load " + std::to_string(m.loadPct) + "%";
      if (!m.version.empty()) b += "\n   fw " + m.version;
      b += "\n";
    }
    if (!k.hostCpu.empty() || !k.hostOs.empty())
      b += "Host: " + k.hostCpu + (k.hostMemMb ? "  " + std::to_string(k.hostMemMb) + " MB" : "") +
           (k.hostOs.empty() ? "" : "\n   " + k.hostOs);
    if (b.empty()) b = k.klippyState == "ready" ? "Reading..." : "Shown when Klipper is ready";
    while (!b.empty() && b.back() == '\n') b.pop_back();
    lv_obj_set_style_text_line_space(wrapLabel(bt, b, in, &lv_font_montserrat_14, cMuted()), 3, 0);
    btn(bt, LV_SYMBOL_REFRESH " Refresh", cCard2(), 120, 38, [] {
      slotP()->link.klipperGet(moonrakerBoardsPath(KI()));
      slotP()->link.klipperGet("/machine/system_info");
    });
  }
  if (!k.power.empty()) {
    lv_obj_t* pw = flexTile(L, half);
    label(pw, LV_SYMBOL_POWER "  Power devices", &lv_font_montserrat_16, cText());
    for (const auto& d : k.power) {
      lv_obj_t* r = row(pw, in, 40);
      label(r, d.first.c_str(), &lv_font_montserrat_14, cText());
      lv_obj_t* sw = lv_switch_create(r);
      if (d.second) lv_obj_add_state(sw, LV_STATE_CHECKED);
      std::string name = d.first;
      onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw, name](lv_event_t*) {
        bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
        auto go = [name, on] {
          slotP()->link.klipperPost("/machine/device_power/device?device=" + urlEncode(name) + "&action=" + (on ? "on" : "off"));
          slotP()->link.klipperGet("/machine/device_power/devices");
        };
        if (!on && (name == "printer" || name.find("psu") != std::string::npos) && S().isPrinting())
          confirm(("Turn off " + name + "?").c_str(), "A print is running. It will stop.", "Turn off", cRed(), go);
        else go();
      });
    }
  }

  lv_obj_t* R = column(p, half, kH - 16);
  lv_obj_align(R, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_t* u = flexTile(R, half);
  label(u, "Updates", &lv_font_montserrat_16, cText());
  bool any = false;
  for (const auto& up : k.updates) {
    std::string l = up.name + "  " + up.version + (up.available && up.name != "system" ? "  >  " + up.remote : "");
    label(u, (std::string(up.available ? LV_SYMBOL_DOWNLOAD " " : LV_SYMBOL_OK " ") + l).c_str(), &lv_font_montserrat_14,
          up.available ? cAmber() : cMuted());
    any |= up.available;
  }
  if (k.updates.empty()) label(u, "Checking...", &lv_font_montserrat_14, cMuted());
  lv_obj_t* ur = row(u, in, LV_SIZE_CONTENT);
  btn(ur, LV_SYMBOL_REFRESH " Check", cCard2(), 110, 40, [] {
    slotP()->link.klipperGet("/machine/update/status?refresh=false");
    toast("Checking for updates", cBlue());
  });
  if (any)
    btn(ur, LV_SYMBOL_DOWNLOAD " Update all", cGreen(), 140, 40, [] {
      if (S().isPrinting()) {
        toast("Not while printing", cAmber());
        return;
      }
      confirm("Update everything?", "Klipper, Moonraker, Fused OS and system packages update. Takes a few minutes; the printer restarts.",
              "Update", cGreen(), [] { post("/machine/update/full", "Updating..."); });
    });
  if (!k.history.empty()) {   // last prints (Moonraker history)
    lv_obj_t* hs = flexTile(R, half);
    label(hs, LV_SYMBOL_LIST "  Recent prints", &lv_font_montserrat_16, cText());
    int n = 0;
    for (const auto& j : k.history) {
      if (n++ >= 6) break;
      std::string f = j.file;
      size_t sl = f.find_last_of('/');
      if (sl != std::string::npos) f = f.substr(sl + 1);
      bool ok = j.status == "completed";
      std::string t = std::string(ok ? LV_SYMBOL_OK " " : j.status == "in_progress" ? LV_SYMBOL_PLAY " " : LV_SYMBOL_CLOSE " ") + f +
                      "   " + fmtDuration(j.durSec / 60) + (j.filMm > 0 ? "   " + std::to_string((int)(j.filMm / 1000)) + " m" : "");
      lv_obj_t* l = label(hs, t.c_str(), &lv_font_montserrat_14, ok ? cText() : j.status == "in_progress" ? cBlue() : cAmber());
      lv_obj_set_width(l, in);
      lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
      std::string full = j.file;
      if (ok) {
        lv_obj_add_flag(l, LV_OBJ_FLAG_CLICKABLE);
        onClick(l, [full] {
          if (S().isPrinting()) { toast("A print is running", cAmber()); return; }
          confirm(("Print " + full + " again?").c_str(), "Same file, same settings.", "Print", cGreen(),
                  [full] { post("/printer/print/start?filename=" + urlEncode(full), "Starting print"); });
        });
      }
    }
  }
  lv_obj_t* pn = flexTile(R, half);
  label(pn, "This panel", &lv_font_montserrat_16, cText());
  lv_obj_t* pr = row(pn, in, LV_SIZE_CONTENT);
  btn(pr, LV_SYMBOL_HOME " All printers", cBlue(), 170, 44, [] { launcherShow(-1); });
  btn(pr, LV_SYMBOL_COPY " Farm", cCard2(), 100, 44, [] { goToPanel(Page::Farm); });
  btn(pr, LV_SYMBOL_SETTINGS " Panel settings", cCard2(), 170, 44, [] { goToPanel(Page::Settings); });
}

// ------------------------------------------------------------------ shell
uint32_t sigOf() {
  const PrinterState& s = S();
  const KlipperInfo& k = s.klipper;
  uint32_t h = 2166136261u;
  auto mix = [&](const std::string& x) { for (char c : x) h = (h ^ (uint8_t)c) * 16777619u; h = (h ^ 0xff) * 16777619u; };
  mix(k.klippyState);
  mix(std::to_string(k.version) + "/" + std::to_string(k.tools.size()) + "/" + std::to_string(k.macros.size()));
  switch (K.cur) {
    case kHome: mix(std::to_string(std::isnan(s.chamber)) + k.mmu + k.mmuModel + favRaw()); break;
    case kMacros: mix(std::to_string(k.help.size()) + "/" + std::to_string(k.macroParams.size()) + favRaw()); break;
    case kTune:
      mix(s.gcodeState + std::to_string(k.mesh.size()) + std::to_string((int)(k.retractLen * 100)) + std::to_string((int)k.retractSpeed) +
          std::to_string((int)(k.unretractExtra * 100)) + std::to_string((int)k.unretractSpeed));
      for (auto& r : k.mesh) for (float v : r) mix(std::to_string((int)(v * 1000)));
      break;
    case kFused:
      mix(s.gcodeState + k.guardState + k.guardAlert + std::to_string(k.guardEnabled) + std::to_string((int)(k.guardThreshold * 100)) +
          std::to_string((int)(k.guardScore * 20)) + std::to_string(k.healthScore) + std::to_string(k.plrAvailable) +
          std::to_string(k.dryLeftMin > 0) + std::to_string(k.dryLeftMin / 10) + k.pairUrl + std::to_string(k.linkDevices) +
          std::to_string((int)(k.ledBrightness * 20)));
      for (auto& c : k.guardChecks) mix(c.name + c.state + c.action + std::to_string(c.on));
      for (auto& a : k.healthAlerts) mix(a);
      for (auto& t : k.maintTasks) mix(t.id + t.label);
      break;
    case kSystem: mix(std::to_string(k.updatesVersion) + k.klippyMessage + "/" + std::to_string(k.powerVersion) + "/" + std::to_string(k.historyVersion) + "/" + std::to_string(k.boardsVersion)); break;
    case kMove: mix(std::to_string(k.activeTool)); break;
    default: break;
  }
  return h;
}

void clearLive() {
  K.alert = K.alertLbl = K.jobName = K.jobState = K.ring = K.ringLbl = K.jobTime = K.jobLayer = K.pauseBtn = K.thumb =
      K.art = K.zoff = K.posLbl = K.consoleList = nullptr;
  K.fanLbl = K.speedLbl = K.flowLbl = K.lightLbl = K.mmuLbl = nullptr;
  tChart = nullptr;
  tSeries.clear();
  K.heatLbls.clear();
  fileGrid = nullptr;
  tuneOut = nullptr;
}

void buildPage() {
  if (!K.page || !slotP()) return;
  lv_obj_clean(K.page);
  clearPics();
  clearLive();
  switch (K.cur) {
    case kHome: buildHome(K.page); refreshHome(); break;
    case kMove: buildMove(K.page); refreshMove(); break;
    case kTemp: buildTemp(K.page); refreshTemp(); break;
    case kFiles: buildFiles(K.page); break;
    case kMacros: buildMacros(K.page); break;
    case kConsole: buildConsole(K.page); break;
    case kTune: buildTune(K.page); refreshTune(); break;
    case kFused: buildFused(K.page); break;
    default: buildSystem(K.page); break;
  }
  K.sig = sigOf();
  for (int i = 0; i < kPages; i++)
    if (K.railBtn[i]) {
      bool on = i == K.cur;
      lv_obj_set_style_bg_color(K.railBtn[i], on ? cBlue() : cBg(), 0);
      lv_obj_set_style_bg_opa(K.railBtn[i], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
}

void refreshTop() {
  const PrinterState& s = S();
  const KlipperInfo& k = s.klipper;
  lv_label_set_text(K.chipName, (LV_SYMBOL_HOME "  " + slotP()->cfg.name).c_str());
  const char* st = k.klippyState == "shutdown" || k.klippyState == "error" ? "Shutdown"
                 : s.job() == JobState::Running ? "Printing" : s.job() == JobState::Paused ? "Paused"
                 : k.klippyState == "ready" ? "Ready" : "Connecting";
  lv_color_t col = !strcmp(st, "Shutdown") ? cRed() : !strcmp(st, "Paused") ? cAmber() : !strcmp(st, "Printing") ? cGreen() : cBlue();
  lv_label_set_text(lv_obj_get_child(K.chipState, 0), st);
  lv_obj_set_style_bg_color(K.chipState, col, 0);
  lv_obj_align_to(K.chipState, lv_obj_get_parent(K.chipName), LV_ALIGN_OUT_RIGHT_MID, 10, 0);
  std::string t = "N " + tStr(s.nozzle) + "°   B " + tStr(s.bed) + "°";
  lv_label_set_text(K.topTemps, t.c_str());
  char hm[8];
  lv_label_set_text(K.clock, localTimeHM(0, hm, sizeof hm) ? hm : "");
}

void tick(lv_timer_t*) {
  if (!K.root) return;
  if (!slotP() || !slotP()->link.isKlipper()) {
    kmodeClose();
    return;
  }
  refreshTop();
  calTick();
  tempSample();
  if (sigOf() != K.sig) {   // structure changed: rebuild, keep the scroll position
    lv_obj_t* first = lv_obj_get_child_count(K.page) ? lv_obj_get_child(K.page, 0) : nullptr;
    lv_coord_t y = first ? lv_obj_get_scroll_y(first) : 0;
    buildPage();
    if (y && lv_obj_get_child_count(K.page)) lv_obj_scroll_to_y(lv_obj_get_child(K.page, 0), y, LV_ANIM_OFF);
  }
  switch (K.cur) {
    case kHome: refreshHome(); break;
    case kMove: refreshMove(); break;
    case kTemp: refreshTemp(); break;
    case kFiles: refreshFiles(); break;
    case kConsole:
      if (KI().consoleVersion != K.consoleVer) fillConsole();
      break;
    case kTune: refreshTune(); break;
    case kFused:
      if (!KI().linkPairTxt.empty() && KI().pairUrl.empty()) {   // pairing file appeared: read it
        static uint32_t at = 0;
        if (uptimeSec() != at) {
          at = uptimeSec();
          slotP()->link.klipperGet("/server/files/config/" + KI().linkPairTxt);
        }
      }
      break;
    default: break;
  }
}
}  // namespace

// ------------------------------------------------------------------ public
void kmodeGoTo(int page) {
  if (!K.root) return;
  if (page == kFused && !KI().fused) page = kTune;
  K.cur = page;
  buildPage();
}

void kmodeClose() {
  C = CalRun();   // its card goes with the screen
  K.powerAsked = false;
  if (K.timer) lv_timer_delete(K.timer);
  K.timer = nullptr;
  clearLive();
  clearPics();
  if (K.root) {
    lv_obj_t* o = K.root;
    K.root = nullptr;
    lv_obj_delete_async(o);
  }
}

bool kmodeOpen() { return K.root != nullptr; }

void goToPanel(Page p) {
  K.suppressed = true;
  K.suppressedFor = printers().hasAny() ? printers().activeIndex() : -1;
  kmodeClose();
  goTo(p);
}

void kmodeSwitcher() { launcherShow(1); }

void kmodeSwitcherOld() {
  lv_obj_t* bg = overlay(LV_OPA_60);
  lv_obj_add_flag(bg, LV_OBJ_FLAG_CLICKABLE);
  onClick(bg, [bg] { lv_obj_delete_async(bg); });
  lv_obj_t* c = card(bg, 430, LV_SIZE_CONTENT);
  lv_obj_align(c, LV_ALIGN_TOP_LEFT, 8, 56);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 6, 0);
  label(c, "Switch printer", &lv_font_montserrat_14, cMuted());
  for (int i = 0; i < printers().count(); i++) {
    PrinterSlot& s = printers().slot(i);
    const PrinterState& st = s.link.state();
    bool kl = s.cfg.isKlipper();
    std::string t = std::string(kl ? (st.klipper.fused ? "Fused OS" : "Klipper") : "Bambu Lab  " + s.cfg.model) + "  •  " +
                    (st.isPrinting() ? std::to_string(std::max(0, st.progress)) + "% printing" : "idle");
    lv_obj_t* r = lv_button_create(c);
    lv_obj_set_size(r, 402, 58);
    lv_obj_set_style_bg_color(r, i == printers().activeIndex() ? cBlue() : cCard2(), 0);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_radius(r, 12, 0);
    lv_obj_align(label(r, s.cfg.name.c_str(), &lv_font_montserrat_16, cText()), LV_ALIGN_TOP_LEFT, 0, -4);
    lv_obj_align(label(r, t.c_str(), &lv_font_montserrat_14, cText()), LV_ALIGN_BOTTOM_LEFT, 0, 4);
    lv_obj_align(label(r, kl ? LV_SYMBOL_DRIVE : LV_SYMBOL_HOME, &lv_font_montserrat_20, cText()), LV_ALIGN_RIGHT_MID, 0, 0);
    onClick(r, [i, bg] {
      lv_obj_delete_async(bg);
      printers().setActive(i);
      if (printers().slot(i).cfg.isKlipper()) {
        K.suppressed = false;
        kmodeShow(i, kHome);
      } else {
        kmodeClose();
        goTo(Page::Home);
      }
    });
  }
}

void kmodeShow(int printerIndex, int page) {
  if (printerIndex < 0 || printerIndex >= printers().count() || !printers().slot(printerIndex).cfg.isKlipper()) return;
  if (K.root && K.printer == printerIndex) {
    kmodeGoTo(page);
    return;
  }
  kmodeClose();
  launcherClose();
  float step = K.step;
  int extLen = K.extLen;
  K = KS();
  K.step = step;
  K.extLen = extLen;
  K.printer = printerIndex;
  K.cur = page;
  K.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(K.root, 800, 480);
  lv_obj_set_style_bg_color(K.root, cBg(), 0);
  lv_obj_set_style_bg_opa(K.root, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(K.root, 0, 0);
  lv_obj_set_style_radius(K.root, 0, 0);
  lv_obj_set_style_pad_all(K.root, 0, 0);
  lv_obj_remove_flag(K.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(K.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == K.root || !K.root) {
      if (K.timer) lv_timer_delete(K.timer);
      K.timer = nullptr;
      K.root = nullptr;
    }
  });
  // top bar
  lv_obj_t* top = box(K.root, 800, kTopH);
  lv_obj_set_style_bg_color(top, cCard(), 0);
  lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
  lv_obj_t* chip = lv_button_create(top);
  lv_obj_set_size(chip, LV_SIZE_CONTENT, 40);
  lv_obj_align(chip, LV_ALIGN_LEFT_MID, 8, 0);
  lv_obj_set_style_bg_color(chip, cCard2(), 0);
  lv_obj_set_style_shadow_width(chip, 0, 0);
  lv_obj_set_style_radius(chip, 20, 0);
  lv_obj_set_style_pad_hor(chip, 14, 0);
  pressFeedback(chip);
  K.chipName = label(chip, "", &lv_font_montserrat_16, cText());
  lv_obj_center(K.chipName);
  onClick(chip, [] { kmodeSwitcher(); });
  K.chipState = button(top, "", cBlue(), LV_SIZE_CONTENT, 30, &lv_font_montserrat_14);
  lv_obj_set_style_pad_hor(K.chipState, 12, 0);
  lv_obj_set_style_radius(K.chipState, 15, 0);
  lv_obj_remove_flag(K.chipState, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* kl = label(top, printers().slot(printerIndex).link.state().klipper.fused ? "FUSED OS" : "KLIPPER",
                       &lv_font_montserrat_14, lv_color_hex(0xF97316));
  lv_obj_align(kl, LV_ALIGN_RIGHT_MID, -276, 0);
  K.topTemps = label(top, "", &lv_font_montserrat_14, cText());
  lv_obj_align(K.topTemps, LV_ALIGN_RIGHT_MID, -168, 0);
  lv_obj_t* es = button(top, "STOP", cRed(), 76, 38, &lv_font_montserrat_14);
  lv_obj_align(es, LV_ALIGN_RIGHT_MID, -76, 0);
  onClick(es, [] {
    confirm("Emergency stop?", "Klipper halts at once and every heater turns off. You need a firmware restart afterwards.",
            "STOP NOW", cRed(), [] { post("/printer/emergency_stop", "Emergency stop"); });
  });
  K.clock = label(top, "", &lv_font_montserrat_16, cText());
  lv_obj_align(K.clock, LV_ALIGN_RIGHT_MID, -12, 0);
  // rail
  K.rail = box(K.root, kRailW, kH);
  lv_obj_align(K.rail, LV_ALIGN_TOP_LEFT, 0, kTopH);
  lv_obj_set_flex_flow(K.rail, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(K.rail, 4, 0);
  lv_obj_set_style_pad_gap(K.rail, 2, 0);
  bool fused = printers().slot(printerIndex).link.state().klipper.fused;
  int n = fused ? kPages : kPages - 1;
  int bh = (kH - 8 - 2 * (n - 1)) / n;
  for (int i = 0; i < kPages; i++) {
    if (i == kFused && !fused) continue;
    lv_obj_t* b = lv_button_create(K.rail);
    lv_obj_set_size(b, kRailW - 8, bh);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    pressFeedback(b);
    lv_obj_align(label(b, kIcons[i], &lv_font_montserrat_16, cText()), LV_ALIGN_TOP_MID, 0, bh > 44 ? 5 : 2);
    lv_obj_align(label(b, i == kFused ? "Fused" : kNames[i], &lv_font_montserrat_14, cText()), LV_ALIGN_BOTTOM_MID, 0, -2);
    K.railBtn[i] = b;
    onClick(b, [i] { kmodeGoTo(i); });
  }
  K.page = box(K.root, kW, kH);
  lv_obj_align(K.page, LV_ALIGN_TOP_LEFT, kRailW, kTopH);
  lv_obj_set_style_pad_all(K.page, 8, 0);
  lv_obj_remove_flag(K.page, LV_OBJ_FLAG_SCROLLABLE);
  refreshTop();
  buildPage();
  K.timer = lv_timer_create(tick, 250, nullptr);
}

// The Klipper screen follows the active printer (called by the panel each refresh).
void kmodeFollowActive() {
  if (!printers().hasAny() || launcherOpen()) return;
  int a = printers().activeIndex();
  bool kl = printers().active().cfg.isKlipper();
  if (K.suppressed && K.suppressedFor != a) K.suppressed = false;
  if (kl && !K.root && !K.suppressed) kmodeShow(a, kHome);
  else if (K.root && (!kl || K.printer != a)) {
    if (kl) kmodeShow(a, kHome);
    else kmodeClose();
  }
}

void klipperCenter(int printerIndex, int tab) {
  // older entry points (alerts, Tools tile, skip parts): 0 home, 1 fused, 2 tune, 3 macros
  static const int map[] = {kHome, kFused, kTune, kMacros};
  K.suppressed = false;
  kmodeShow(printerIndex, map[std::clamp(tab, 0, 3)]);
}
bool klipperCenterOpen() { return K.root != nullptr; }

std::string klipperAlertText(const PrinterState& s, bool& severe) {
  const KlipperInfo& k = s.klipper;
  severe = true;
  if (k.klippyState == "shutdown" || k.klippyState == "error")
    return "Klipper " + k.klippyState + (k.klippyMessage.empty() ? "" : ": " + k.klippyMessage);
  if (k.guardState == "alert") return "AI Guard: " + pretty(k.guardAlert.empty() ? "problem" : k.guardAlert) + " detected";
  severe = false;
  if (k.fused && k.plrAvailable && !s.isPrinting()) return "Power cut during a print - resume available";
  if (!k.healthAlerts.empty()) return "Health: " + k.healthAlerts[0];
  return "";
}

}  // namespace ui

namespace ui {
void kmodeRun(const std::string& gcode) { run(gcode); }   // demo / tests: same path as a button
}  // namespace ui
