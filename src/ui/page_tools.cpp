// Tools: Move | Extruder | Macros | Console
// Safety rules:
//  * all motion, extrusion and motion macros are locked while a job is active
//  * extrude/retract need the nozzle at >= 170°C (cold-extrusion guard)
//  * Home, motors off, G-code and big moves ask for confirmation
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>

#include "terminal.h"
#include "profiles.h"
#include "ui_internal.h"

LV_FONT_DECLARE(font_mono_15)  // DejaVu Sans Mono 15 px (src/fonts)

namespace ui {
namespace {



// ---------------------------------------------------------- move
lv_obj_t *moveLock, *movePad, *moveStepSeg, *moveZLabelUp, *moveZLabelDown;
std::vector<lv_obj_t*> motionButtons;
const float kSteps[] = {1, 10, 50};
int stepIdx = 1;
bool bedSlinger() { return prof->openFrame && (prof->model[0] == 'A'); }

void jog(char axis, int dir) {
  float mm = kSteps[stepIdx] * dir;
  if (axis == 'Z' && std::fabs(mm) > 10) mm = 10.0f * dir;  // Z capped at 10 mm per tap
  int feed = axis == 'Z' ? 600 : 3000;
  char t[32];
  snprintf(t, sizeof t, "%c %+g mm", axis, mm);
  send(activePrinter().cmd().move(axis, mm, feed), t);
}

lv_obj_t* padBtn(lv_obj_t* parent, const char* text, int x, int y, int w = 96, int h = 80) {
  lv_obj_t* b = button(parent, text, cCard2(), w, h, &lv_font_montserrat_20);
  lv_obj_set_pos(b, x, y);
  motionButtons.push_back(b);
  return b;
}

void buildMove(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);

  // XY pad: 3x3 grid, 96x80 buttons, 8 px gaps
  movePad = box(c, 304, 256);
  lv_obj_align(movePad, LV_ALIGN_TOP_LEFT, 0, 22);
  lv_obj_t* yp = padBtn(movePad, "Y+", 104, 0);
  lv_obj_t* xm = padBtn(movePad, "X-", 0, 88);
  lv_obj_t* hxy = padBtn(movePad, LV_SYMBOL_HOME, 104, 88);
  lv_obj_t* xp = padBtn(movePad, "X+", 208, 88);
  lv_obj_t* ym = padBtn(movePad, "Y-", 104, 176);
  onClick(yp, [] { jog('Y', +1); });
  onClick(ym, [] { jog('Y', -1); });
  onClick(xm, [] { jog('X', -1); });
  onClick(xp, [] { jog('X', +1); });
  onClick(hxy, [] {
    confirm("Home X and Y?", "The toolhead moves to its home corner.", "Home XY", cBlue(),
            [] { send(activePrinter().cmd().home("XY"), "Homing XY"); });
  });
  label(c, bedSlinger() ? "XY  (Y moves the bed)" : "XY", &lv_font_montserrat_14, cMuted());

  // Z column
  lv_obj_t* z = box(c, 112, 256);
  lv_obj_align(z, LV_ALIGN_TOP_LEFT, 328, 22);
  lv_obj_t* zp = padBtn(z, "Z+", 8, 0);
  lv_obj_t* hz = padBtn(z, LV_SYMBOL_HOME, 8, 88);
  lv_obj_t* zm = padBtn(z, "Z-", 8, 176);
  onClick(zp, [] { jog('Z', +1); });
  onClick(zm, [] { jog('Z', -1); });
  onClick(hz, [] {
    confirm("Home Z?", "Make sure the bed is clear before homing Z.", "Home Z", cBlue(),
            [] { send(activePrinter().cmd().home("Z"), "Homing Z"); });
  });
  lv_obj_t* zl = label(c, "Z", &lv_font_montserrat_14, cMuted());
  lv_obj_align(zl, LV_ALIGN_TOP_LEFT, 336, 0);
  // right column: step size + home all + motors off
  const int rx = 452, rw = kContentW - 28 - rx;
  moveZLabelUp = label(c, bedSlinger() ? "Z+ moves the head up." : "Z+ moves the bed down.", &lv_font_montserrat_14, cMuted());
  lv_obj_align(moveZLabelUp, LV_ALIGN_TOP_LEFT, rx, 256);
  moveZLabelDown = label(c, "Z: max 10 mm per tap.", &lv_font_montserrat_14, cMuted());
  lv_obj_align(moveZLabelDown, LV_ALIGN_TOP_LEFT, rx, 278);
  lv_obj_t* sl = label(c, "Step (mm)", &lv_font_montserrat_14, cMuted());
  lv_obj_align(sl, LV_ALIGN_TOP_LEFT, rx, 0);
  static const char* stepMap[] = {"1", "10", "50", ""};
  moveStepSeg = segmented(c, stepMap, rw, 52);
  lv_obj_align(moveStepSeg, LV_ALIGN_TOP_LEFT, rx, 22);
  lv_buttonmatrix_set_button_ctrl(moveStepSeg, 1, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(moveStepSeg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    stepIdx = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
  });
  lv_obj_t* hall = button(c, LV_SYMBOL_HOME "  Home all", cBlue(), rw, 60);
  lv_obj_align(hall, LV_ALIGN_TOP_LEFT, rx, 110);
  motionButtons.push_back(hall);
  onClick(hall, [] {
    homeAll();
  });
  lv_obj_t* moff = button(c, LV_SYMBOL_POWER "  Motors off", cCard2(), rw, 60);
  lv_obj_align(moff, LV_ALIGN_TOP_LEFT, rx, 182);
  motionButtons.push_back(moff);
  onClick(moff, [] {
    confirm("Turn motors off?", "Axes can then be moved by hand. You will need to home before the next move.",
            "Motors off", cAmber(), [] { send(activePrinter().cmd().motorsOff(), "Motors off"); });
  });

  moveLock = lv_obj_create(c);
  lv_obj_add_flag(moveLock, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_size(moveLock, kContentW - 28, 40);
  lv_obj_align(moveLock, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_style_bg_color(moveLock, cAmber(), 0);
  lv_obj_set_style_border_width(moveLock, 0, 0);
  lv_obj_set_style_radius(moveLock, 10, 0);
  lv_obj_remove_flag(moveLock, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_center(label(moveLock, LV_SYMBOL_WARNING "  Movement is locked while a print is running",
                      &lv_font_montserrat_16, lv_color_hex(0x111111)));
}

void refreshMove() {
  bool allowed = online() && !st().isPrinting();
  for (lv_obj_t* b : motionButtons) setEnabled(b, allowed);
  setVisible(moveLock, st().isPrinting());
}

// ---------------------------------------------------------- extruder
lv_obj_t *exGauge, *exState, *exHeat1, *exHeat2, *exStepSeg, *exPush, *exPull, *exLock;
const float kExSteps[] = {5, 10, 20};
int exStep = 1;

void buildExtruder(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  exGauge = heatGauge(c, 140, true);
  lv_obj_align(exGauge, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_t* nl = label(c, "Nozzle", &lv_font_montserrat_16, cText());
  lv_obj_align(nl, LV_ALIGN_TOP_LEFT, 156, 8);
  exState = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(exState, 150);
  lv_label_set_long_mode(exState, LV_LABEL_LONG_WRAP);
  lv_obj_align(exState, LV_ALIGN_TOP_LEFT, 156, 34);

  exHeat1 = button(c, "Heat 220°C", cAmber(), 146, 56);
  lv_obj_align(exHeat1, LV_ALIGN_TOP_LEFT, 0, 150);
  exHeat2 = button(c, "Heat 250°C", cAmber(), 146, 56);
  lv_obj_align(exHeat2, LV_ALIGN_TOP_LEFT, 158, 150);
  onClick(exHeat1, [] { send(activePrinter().cmd().nozzleTemp(220), "Heating nozzle to 220°C"); });
  onClick(exHeat2, [] { send(activePrinter().cmd().nozzleTemp(250), "Heating nozzle to 250°C"); });
  lv_obj_t* cool = button(c, LV_SYMBOL_POWER "  Nozzle off", cCard2(), 304, 52);
  lv_obj_align(cool, LV_ALIGN_TOP_LEFT, 0, 218);
  onClick(cool, [] { send(activePrinter().cmd().nozzleTemp(0), "Nozzle heater off"); });

  const int rx = 340, rw = kContentW - 28 - rx;
  lv_obj_t* sl = label(c, "Length", &lv_font_montserrat_14, cMuted());
  lv_obj_align(sl, LV_ALIGN_TOP_LEFT, rx, 0);
  static const char* map[] = {"5 mm", "10 mm", "20 mm", ""};
  exStepSeg = segmented(c, map, rw, 52);
  lv_obj_align(exStepSeg, LV_ALIGN_TOP_LEFT, rx, 22);
  lv_buttonmatrix_set_button_ctrl(exStepSeg, 1, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(exStepSeg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    exStep = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
  });
  exPush = button(c, LV_SYMBOL_DOWN "  Extrude", cBlue(), rw, 72, &lv_font_montserrat_20);
  lv_obj_align(exPush, LV_ALIGN_TOP_LEFT, rx, 90);
  exPull = button(c, LV_SYMBOL_UP "  Retract", cCard2(), rw, 72, &lv_font_montserrat_20);
  lv_obj_align(exPull, LV_ALIGN_TOP_LEFT, rx, 174);
  onClick(exPush, [] {
    char t[32];
    snprintf(t, sizeof t, "Extruding %g mm", kExSteps[exStep]);
    send(activePrinter().cmd().extrude(kExSteps[exStep]), t);
  });
  onClick(exPull, [] {
    char t[32];
    snprintf(t, sizeof t, "Retracting %g mm", kExSteps[exStep]);
    send(activePrinter().cmd().extrude(-kExSteps[exStep]), t);
  });

  exLock = label(c, "", &lv_font_montserrat_14, cAmber());
  lv_obj_align(exLock, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void refreshExtruder() {
  const PrinterState& s = st();
  heatGaugeSet(exGauge, s.nozzle, s.nozzleTarget, prof->maxNozzleC);
  bool hot = !std::isnan(s.nozzle) && s.nozzle >= kMinExtrudeTempC;
  bool heating = !std::isnan(s.nozzleTarget) && s.nozzleTarget >= kMinExtrudeTempC;
  bool printing = s.isPrinting();
  if (printing) {
    lv_label_set_text(exState, "Locked while printing.");
  } else if (hot) {
    lv_label_set_text(exState, "Hot enough to extrude.");
  } else if (heating) {
    lv_label_set_text_fmt(exState, "Heating to %d°C... extrude unlocks at %d°C.", (int)lroundf(s.nozzleTarget), kMinExtrudeTempC);
  } else {
    lv_label_set_text_fmt(exState, "Too cold to extrude. Heat to at least %d°C first.", kMinExtrudeTempC);
  }
  lv_obj_set_style_text_color(exState, printing ? cAmber() : hot ? cGreen() : cMuted(), 0);
  bool ok = online() && !printing;
  setEnabled(exPush, ok && hot);
  setEnabled(exPull, ok && hot);
  setEnabled(exHeat1, ok);
  setEnabled(exHeat2, ok);
  lv_label_set_text(exLock, printing ? LV_SYMBOL_WARNING "  Extruder controls are locked while a print is running" : "");
}

// ---------------------------------------------------------- macros
struct Macro {
  const char* icon;
  const char* name;
  bool motion;        // locked while printing
  bool askFirst;
  std::function<std::vector<std::string>()> build;
};
std::vector<Macro> macros;
std::vector<lv_obj_t*> macroBtns;

void buildMacros(lv_obj_t* sec) {
  Commands& c = activePrinter().cmd();
  macros = {
    {LV_SYMBOL_HOME, "Home all", true, true, [&c] {
       int h = homeHeatC(prof->model);
       float t = st().nozzleTarget;
       return std::vector<std::string>{c.homeHeated(h, std::isnan(t) ? 0 : (int)t)};
     }},
    {LV_SYMBOL_UP, bedSlinger() ? "Head up 10 mm" : "Bed down 10 mm", true, false,
     [&c] { return std::vector<std::string>{c.move('Z', 10, 600)}; }},
    {LV_SYMBOL_POWER, "Motors off", true, true, [&c] { return std::vector<std::string>{c.motorsOff()}; }},
    {LV_SYMBOL_CHARGE, "Preheat PLA", true, false,
     [&c] { return std::vector<std::string>{c.nozzleTemp(220), c.bedTemp(60)}; }},
    {LV_SYMBOL_CHARGE, "Preheat PETG", true, false,
     [&c] { return std::vector<std::string>{c.nozzleTemp(250), c.bedTemp(80)}; }},
    {LV_SYMBOL_CLOSE, "Cool down", false, false,
     [&c] { return std::vector<std::string>{c.nozzleTemp(0), c.bedTemp(0)}; }},
    {LV_SYMBOL_REFRESH, "Fans off", false, false, [&c] {
       std::vector<std::string> v{c.fan(Fan::Part, 0)};
       if (prof->auxFan) v.push_back(c.fan(Fan::Aux, 0));
       if (prof->chamberFan) v.push_back(c.fan(Fan::Chamber, 0));
       return v;
     }},
    {LV_SYMBOL_REFRESH, "Fans 100%", false, false, [&c] {
       std::vector<std::string> v{c.fan(Fan::Part, 100)};
       if (prof->auxFan) v.push_back(c.fan(Fan::Aux, 100));
       if (prof->chamberFan) v.push_back(c.fan(Fan::Chamber, 100));
       return v;
     }},
    {LV_SYMBOL_EYE_OPEN, "Light on/off", false, false,
     [&c] { return std::vector<std::string>{c.light(st().chamberLight != 1)}; }},
  };
  lv_obj_t* grid = box(sec, kContentW, kContentH - 60);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(grid, 12, 0);
  const int w = (kContentW - 24) / 3, h = (kContentH - 60 - 24) / 3;
  for (size_t i = 0; i < macros.size(); i++) {
    lv_obj_t* b = lv_button_create(grid);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, cCard(), 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, cCard(), LV_STATE_DISABLED);
    lv_obj_set_style_opa(b, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_t* ic = label(b, macros[i].icon, &lv_font_montserrat_28, cBlue());
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t* nm = label(b, macros[i].name, &lv_font_montserrat_16, cText());
    lv_obj_set_width(nm, w - 80);
    lv_label_set_long_mode(nm, LV_LABEL_LONG_WRAP);
    lv_obj_align(nm, LV_ALIGN_LEFT_MID, 48, 0);
    macroBtns.push_back(b);
    onClick(b, [i] {
      const Macro& m = macros[i];
      auto run = [i] {
        const Macro& mm = macros[i];
        bool ok = true;
        for (const std::string& cmd : mm.build()) ok = send(cmd) && ok;
        if (ok) toast((std::string(LV_SYMBOL_OK "  ") + mm.name).c_str(), cGreen());
      };
      if (m.askFirst) confirm(m.name, "Run this macro now?", "Run", cBlue(), run);
      else run();
    });
  }
}

void refreshMacros() {
  bool printing = st().isPrinting();
  for (size_t i = 0; i < macroBtns.size(); i++) setEnabled(macroBtns[i], online() && !(printing && macros[i].motion));
}

// ---------------------------------------------------------- terminal
lv_obj_t *termLog, *termInput, *termSend, *termKb, *termChips, *termUp;
uint32_t termShown = 0;
std::deque<std::string> history;  // last sent lines, for the up-arrow chip

const char* termColor(TermKind k) {
  switch (k) {
    case TermKind::Sent: return "60A5FA";
    case TermKind::Ok: return "22C55E";
    case TermKind::Fail: return "EF4444";
    case TermKind::State: return "F59E0B";
    default: return "8F9AA8";
  }
}
const char* termPrefix(TermKind k) {
  switch (k) {
    case TermKind::Sent: return "> ";
    case TermKind::Ok: return "< ";
    case TermKind::Fail: return "! ";
    case TermKind::State: return "# ";
    default: return "  ";
  }
}

void renderTerminal() {
  lv_obj_clean(termLog);
  const auto& lines = terminal().lines();
  auto line = [](const std::string& text, lv_color_t color) {
    lv_obj_t* l = lv_label_create(termLog);
    lv_label_set_text(l, text.c_str());
    lv_obj_set_width(l, kContentW - 22);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l, &font_mono_15, 0);
    lv_obj_set_style_text_color(l, color, 0);
  };
  if (lines.empty()) {
    line("Printer replies and state changes appear here.", cMuted());
    line("Try G28 (home) or M106 P1 S128 (part fan 50%).", cMuted());
  }
  for (const TermLine& l : lines) {
    char t[16];
    uint32_t u = l.uptime;
    snprintf(t, sizeof t, "%02u:%02u:%02u ", (unsigned)(u / 3600 % 24), (unsigned)(u / 60 % 60), (unsigned)(u % 60));
    line(std::string(t) + termPrefix(l.kind) + l.text, lv_color_hex(strtoul(termColor(l.kind), nullptr, 16)));
  }
  lv_obj_update_layout(termLog);
  lv_obj_scroll_to_y(termLog, LV_COORD_MAX, LV_ANIM_ON);
}

void sendTerminal(std::string line) {
  while (!line.empty() && (line.back() == ' ' || line.back() == '\n')) line.pop_back();
  if (line.empty()) return;
  auto doSend = [line] {
    if (send(activePrinter().cmd().gcode(line))) {
      history.push_back(line);
      if (history.size() > 10) history.pop_front();
      lv_textarea_set_text(termInput, "");
    }
  };
  if (st().isPrinting())
    confirm("Send during a print?", "Custom G-code can ruin a running print.", "Send anyway", cAmber(), doSend);
  else
    doSend();
}

void showKeyboard(bool on) {
  setVisible(termKb, on);
  // keep the input row visible just above the keyboard
  const int H = kContentH - 60;
  int y = on ? H - 190 - 60 : H - 112;
  lv_obj_align(termInput, LV_ALIGN_TOP_LEFT, 0, y);
  lv_obj_align(termUp, LV_ALIGN_TOP_RIGHT, -128, y);
  lv_obj_align(termSend, LV_ALIGN_TOP_RIGHT, 0, y);
  lv_obj_set_height(termLog, on ? y - 8 : H - 120);
  lv_obj_scroll_to_y(termLog, LV_COORD_MAX, LV_ANIM_OFF);
  if (on) lv_obj_add_state(termInput, LV_STATE_FOCUSED);
  else lv_obj_remove_state(termInput, LV_STATE_FOCUSED);
}

void buildConsole(lv_obj_t* sec) {
  const int H = kContentH - 60;
  termLog = lv_obj_create(sec);
  lv_obj_set_size(termLog, kContentW, H - 120);
  lv_obj_set_style_bg_color(termLog, lv_color_hex(0x05070A), 0);
  lv_obj_set_style_border_color(termLog, cCard2(), 0);
  lv_obj_set_style_border_width(termLog, 1, 0);
  lv_obj_set_style_radius(termLog, 12, 0);
  lv_obj_set_style_pad_all(termLog, 10, 0);
  lv_obj_set_scroll_dir(termLog, LV_DIR_VER);
  lv_obj_set_flex_flow(termLog, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(termLog, 4, 0);

  termInput = lv_textarea_create(sec);
  lv_textarea_set_one_line(termInput, true);
  lv_textarea_set_placeholder_text(termInput, "G-code...  tap to type");
  lv_obj_set_size(termInput, kContentW - 128 - 64, 52);
  lv_obj_align(termInput, LV_ALIGN_TOP_LEFT, 0, H - 112);
  lv_obj_set_style_text_font(termInput, &lv_font_montserrat_20, 0);
  lv_obj_set_style_bg_color(termInput, cCard(), 0);
  lv_obj_set_style_border_color(termInput, cCard2(), 0);
  onEvent(termInput, LV_EVENT_CLICKED, [](lv_event_t*) { showKeyboard(true); });
  termUp = button(sec, LV_SYMBOL_UP, cCard2(), 56, 52);
  lv_obj_align(termUp, LV_ALIGN_TOP_RIGHT, -128, H - 112);
  onClick(termUp, [] {  // recall previous command
    if (history.empty()) return;
    std::string last = history.back();
    history.pop_back();
    history.push_front(last);
    lv_textarea_set_text(termInput, last.c_str());
  });
  termSend = button(sec, LV_SYMBOL_RIGHT "  Send", cBlue(), 120, 52);
  lv_obj_align(termSend, LV_ALIGN_TOP_RIGHT, 0, H - 112);
  onClick(termSend, [] {
    sendTerminal(lv_textarea_get_text(termInput));
    showKeyboard(false);
  });

  termChips = box(sec, kContentW, 48);
  lv_obj_align(termChips, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_flex_flow(termChips, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(termChips, 6, 0);
  struct Chip { const char* text; const char* gcode; };
  static const Chip chips[] = {{"G28", "G28"}, {"M400", "M400"}, {"M84", "M84"}, {"Fan 50%", "M106 P1 S128"},
                               {"Fan off", "M106 P1 S0"}, {"Heat off", "M104 S0\nM140 S0"}};
  for (const Chip& c : chips) {
    lv_obj_t* b = button(termChips, c.text, cCard2(), 92, 48, &lv_font_montserrat_14);
    std::string g = c.gcode;
    onClick(b, [g] { sendTerminal(g); });
  }
  lv_obj_t* clr = button(termChips, LV_SYMBOL_TRASH, cCard2(), 52, 48);
  onClick(clr, [] { terminal().clear(); });

  termKb = lv_keyboard_create(sec);
  lv_obj_set_size(termKb, kContentW, 190);
  lv_obj_align(termKb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_mode(termKb, LV_KEYBOARD_MODE_TEXT_UPPER);
  lv_keyboard_set_textarea(termKb, termInput);
  lv_obj_set_style_bg_color(termKb, cCard(), 0);
  lv_obj_add_flag(termKb, LV_OBJ_FLAG_FLOATING);
  onEvent(termKb, LV_EVENT_READY, [](lv_event_t*) {
    sendTerminal(lv_textarea_get_text(termInput));
    showKeyboard(false);
  });
  onEvent(termKb, LV_EVENT_CANCEL, [](lv_event_t*) { showKeyboard(false); });
  showKeyboard(false);
  renderTerminal();
}

void refreshConsole() {
  setEnabled(termSend, online());
  if (terminal().version() != termShown) {
    termShown = terminal().version();
    renderTerminal();
  }
}

}  // namespace

// Tools home = Panda-style grid of tiles; each tile opens a tool screen with a back button.
namespace {
enum Tool { kMove, kExtruder, kMacros, kTerminal, kWizards, kAuto, kCalib, kDryer, kSoak, kToolCount };
lv_obj_t* toolSecs[kToolCount];
lv_obj_t *launcher, *toolHeader, *toolTitle;
int openTool = -1;
std::vector<std::pair<lv_obj_t*, std::function<bool()>>> tileRules;  // tile, enabled?

struct Tile { const char* icon; const char* name; const char* hint; int tool; int wizard; std::function<bool()> available; };

void showTool(int t, const char* title) {
  openTool = t;
  setVisible(launcher, t < 0);
  setVisible(toolHeader, t >= 0);
  for (int i = 0; i < kToolCount; i++) setVisible(toolSecs[i], i == t);
  if (t >= 0) {
    lv_label_set_text(toolTitle, title);
    fadeIn(toolSecs[t], 150);
    toolsRefresh();
  }
}
}  // namespace

void toolsShowLauncher() { showTool(-1, ""); }

lv_obj_t* klipperTile = nullptr;
void toolsBuild(lv_obj_t* page) {
  klipperTile = nullptr;
  motionButtons.clear();
  macroBtns.clear();
  termShown = 0;
  tileRules.clear();
  openTool = -1;

  // header shown inside a tool
  toolHeader = box(page, kContentW, 48);
  lv_obj_t* back = button(toolHeader, LV_SYMBOL_LEFT "  Tools", cCard2(), 140, 48);
  onClick(back, [] {
    toolsWizardCancel();
    toolsShowLauncher();
  });
  toolTitle = label(toolHeader, "", &lv_font_montserrat_20, cText());
  lv_obj_align(toolTitle, LV_ALIGN_LEFT_MID, 156, 0);

  for (int i = 0; i < kToolCount; i++) {
    toolSecs[i] = box(page, kContentW, kContentH - 60);
    lv_obj_align(toolSecs[i], LV_ALIGN_TOP_LEFT, 0, 60);
  }
  buildMove(toolSecs[kMove]);
  buildExtruder(toolSecs[kExtruder]);
  buildMacros(toolSecs[kMacros]);
  buildConsole(toolSecs[kTerminal]);
  toolsWizardsBuild(toolSecs[kWizards]);
  toolsAutoBuild(toolSecs[kAuto]);
  toolsCalibrationBuild(toolSecs[kCalib]);
  toolsDryerBuild(toolSecs[kDryer]);
  toolsSoakBuild(toolSecs[kSoak]);

  // launcher grid
  launcher = box(page, kContentW, kContentH);
  lv_obj_set_flex_flow(launcher, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(launcher, 12, 0);
  auto always = [] { return true; };
  auto idleOnly = [] { return online() && !st().isPrinting(); };
  static std::vector<Tile> tiles;
  tiles = {
    {LV_SYMBOL_GPS, "Move", "Jog axes, home", kMove, -1, always},
    {LV_SYMBOL_DOWNLOAD, "Extruder", "Extrude, retract", kExtruder, -1, always},
    {LV_SYMBOL_OK, "Calibration", "Leveling, vibration", kCalib, -1, always},
    {LV_SYMBOL_CHARGE, "Filament dryer", "Dry on the heated bed", kDryer, -1, always},
    {LV_SYMBOL_WARNING, "Heat soak", "Warm the chamber", kSoak, -1, [] { return !prof->openFrame; }},
    {LV_SYMBOL_SHUFFLE, "Change filament", "Guided", kWizards, 0, always},
    {LV_SYMBOL_REFRESH, "Cold pull", "Clean the nozzle", kWizards, 1, always},
    {LV_SYMBOL_SETTINGS, "Swap nozzle", "Guided", kWizards, 2, always},
    {LV_SYMBOL_PAUSE, "Automations", "Layer pause, after print", kAuto, -1, always},
    {LV_SYMBOL_LIST, "Macros", "One-tap actions", kMacros, -1, always},
    {LV_SYMBOL_KEYBOARD, "Terminal", "G-code + replies", kTerminal, -1, always},
    {LV_SYMBOL_DRIVE, "Klipper", "Fused OS, calibrate, macros", -2, -1, [] { return activePrinter().isKlipper(); }},
  };
  (void)idleOnly;
  const int w = (kContentW - 36) / 4, h = (kContentH - 24) / 3;
  for (size_t i = 0; i < tiles.size(); i++) {
    const Tile& t = tiles[i];
    lv_obj_t* b = lv_button_create(launcher);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, cCard(), 0);
    lv_obj_set_style_radius(b, 16, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 12, 0);
    lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_set_style_bg_color(b, cCard(), LV_STATE_DISABLED);
    lv_obj_t* ic = lv_obj_create(b);
    lv_obj_set_size(ic, 44, 44);
    lv_obj_set_style_radius(ic, 12, 0);
    lv_obj_set_style_bg_color(ic, cBlue(), 0);
    lv_obj_set_style_bg_opa(ic, LV_OPA_20, 0);
    lv_obj_set_style_border_width(ic, 0, 0);
    lv_obj_remove_flag(ic, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(label(ic, t.icon, &lv_font_montserrat_20, cBlue()));
    lv_obj_t* n = label(b, t.name, &lv_font_montserrat_16, cText());
    lv_obj_align(n, LV_ALIGN_BOTTOM_LEFT, 0, -20);
    lv_obj_t* hint = label(b, t.hint, &lv_font_montserrat_14, cMuted());
    lv_label_set_long_mode(hint, LV_LABEL_LONG_DOT);
    lv_obj_set_size(hint, w - 24, 18);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    int idx = (int)i;
    onClick(b, [idx] {
      const Tile& tt = tiles[idx];
      if (tt.tool == -2) {   // Klipper / Fused OS centre (full screen)
        klipperCenter(printers().activeIndex(), 0);
        return;
      }
      showTool(tt.tool, tt.name);
      if (tt.wizard >= 0) toolsWizardStart(tt.wizard);
    });
    tileRules.push_back({b, t.available});
    if (t.tool == -2) klipperTile = b;
  }
  showTool(-1, "");
}

void toolsRefresh() {
  if (klipperTile) {   // the Klipper tile only exists for Klipper printers
    lv_obj_t* n = lv_obj_get_child(klipperTile, 1);
    if (n) lv_label_set_text(n, st().klipper.fused ? "Fused OS" : "Klipper");
    setVisible(klipperTile, activePrinter().isKlipper());
  }
  if (openTool < 0) {
    for (auto& r : tileRules) setEnabled(r.first, r.second());
    return;
  }
  switch (openTool) {
    case kMove: refreshMove(); break;
    case kExtruder: refreshExtruder(); break;
    case kMacros: refreshMacros(); break;
    case kTerminal: refreshConsole(); break;
    case kWizards: toolsWizardsRefresh(); break;
    case kAuto: toolsAutoRefresh(); break;
    case kCalib: toolsCalibrationRefresh(); break;
    case kDryer: toolsDryerRefresh(); break;
    case kSoak: toolsSoakRefresh(); break;
    default: break;
  }
}

}  // namespace ui

namespace ui {
void homeAll() {
  int h = homeHeatC(prof->model);
  std::string why = h ? "Clear the bed first. The nozzle heats to " + std::to_string(h) +
                            "°C, then the printer homes X, Y and Z (the nozzle touches the bed to find Z)."
                      : std::string("Clear the bed first. The printer homes X, Y and Z.");
  confirm("Home all axes?", why.c_str(), "Home all", cBlue(), [h] {
    float t = st().nozzleTarget;
    if (send(activePrinter().cmd().homeHeated(h, std::isnan(t) ? 0 : (int)t), "Homing all axes")) actionMonitorHome();
  });
}
}  // namespace ui
