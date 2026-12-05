// Tools › Wizards (guided step-by-step jobs) and Tools › Auto (automations)
#include <cmath>
#include <cstdio>

#include "ui_internal.h"

namespace ui {
namespace {

// ================================================================ wizards
struct Step {
  const char* title;
  const char* body;
  std::function<void()> enter;          // commands sent when the step opens
  std::function<bool()> ready;          // Next is enabled when true
  std::function<std::string()> status;  // live line (temperatures etc.)
  const char* extraText;                // optional action button
  std::function<void()> extra;
};

struct Wizard {
  const char* icon;
  const char* name;
  const char* summary;
  bool needsMaterial;
  std::vector<Step> steps;
};

std::vector<Wizard> wizards;
int active = -1, stepIdx = 0, material = 0;
const int kMatTemp[] = {220, 250, 260, 230};

lv_obj_t *wzList, *wzRun, *wzProgress, *wzTitle, *wzBody, *wzStatus, *wzMat, *wzExtra, *wzNext, *wzBack, *wzLock;
std::vector<lv_obj_t*> wzStartBtns;

int matTemp() { return kMatTemp[material]; }
std::string nozzleLine(int target) {
  return "Nozzle " + fmtTemp(st().nozzle) + (target > 0 ? "  (target " + std::to_string(target) + "°C)" : "");
}
bool nozzleAtLeast(int t) { return !std::isnan(st().nozzle) && st().nozzle >= t - 3; }
bool nozzleAtMost(int t) { return !std::isnan(st().nozzle) && st().nozzle <= t; }

void defineWizards() {
  Commands& c = activePrinter().cmd();
  wizards = {
    {LV_SYMBOL_SHUFFLE, "Change filament", "External spool or manual change: heat, unload, insert, purge.", true, {
      {"Heat the nozzle", "Pick the material that is loaded now. The nozzle heats so the filament can be pulled out cleanly.",
       [&c] { send(c.nozzleTemp(matTemp())); }, [] { return nozzleAtLeast(matTemp()); },
       [] { return nozzleLine(matTemp()); }, nullptr, nullptr},
      {"Unload", "Tap Unload. The printer retracts the filament; when it stops, pull the old filament out of the toolhead.",
       nullptr, [] { return true; }, [] { return nozzleLine(matTemp()); },
       LV_SYMBOL_UPLOAD "  Unload", [&c] { send(c.amsUnload(matTemp()), "Unloading..."); }},
      {"Insert new filament", "Cut the new filament at an angle and push it into the toolhead until the extruder grips it.",
       nullptr, [] { return true; }, [] { return nozzleLine(matTemp()); }, nullptr, nullptr},
      {"Purge", "Extrude until the new colour comes out cleanly. Remove the purged strand with tweezers (nozzle is hot).",
       nullptr, [] { return nozzleAtLeast(170); }, [] { return nozzleLine(matTemp()); },
       LV_SYMBOL_DOWN "  Extrude 10 mm", [&c] { send(c.extrude(10), "Extruding 10 mm"); }},
      {"Done", "New filament is loaded. Tap Finish to switch the nozzle heater off, or Back to purge more.",
       nullptr, [] { return true; }, [] { return nozzleLine(0); }, nullptr, nullptr},
    }},
    {LV_SYMBOL_REFRESH, "Cold pull (clean nozzle)", "Pull out dirt and burnt plastic with a PLA cold pull.", false, {
      {"Heat to 250°C", "Load PLA (or nylon). The nozzle heats to 250°C to melt everything inside.",
       [&c] { send(c.nozzleTemp(250)); }, [] { return nozzleAtLeast(250); }, [] { return nozzleLine(250); }, nullptr, nullptr},
      {"Fill the nozzle", "Extrude a little so the nozzle is full of fresh plastic.",
       nullptr, [] { return true; }, [] { return nozzleLine(250); },
       LV_SYMBOL_DOWN "  Extrude 20 mm", [&c] { send(c.extrude(20), "Extruding 20 mm"); }},
      {"Cool to 90°C", "The heater is switched off. Keep light pressure on the filament while it cools. Wait for 90°C.",
       [&c] { send(c.nozzleTemp(0)); }, [] { return nozzleAtMost(90); }, [] { return nozzleLine(0) + " (pull at 90°C)"; },
       nullptr, nullptr},
      {"Pull", "Release the extruder (lever or unload) and pull the filament out in one firm move. A clean cone shaped tip "
               "with dark specks means it worked. Back repeats from heating.",
       nullptr, [] { return true; }, [] { return nozzleLine(0); }, nullptr, nullptr},
    }},
    {LV_SYMBOL_SETTINGS, "Swap nozzle / hotend", "Unload, cool down safely, swap, then update the nozzle size.", false, {
      {"Unload filament", "Tap Unload and wait until the filament is fully retracted.",
       nullptr, [] { return true; }, [] { return nozzleLine(0); },
       LV_SYMBOL_UPLOAD "  Unload", [&c] { send(c.amsUnload(250), "Unloading..."); }},
      {"Cool below 50°C", "The heater is switched off. Never touch the hotend until it is below 50°C.",
       [&c] { send(c.nozzleTemp(0)); }, [] { return nozzleAtMost(50); }, [] { return nozzleLine(0) + " (safe below 50°C)"; },
       nullptr, nullptr},
      {"Swap", "Swap the nozzle / hotend as shown in Bambu's wiki for your model (A1 and H2 hotends are quick-swap).",
       nullptr, [] { return true; }, [] { return nozzleLine(0); }, nullptr, nullptr},
      {"Update settings", "Set the new nozzle diameter and type on the printer screen and in Bambu Studio, then load filament.",
       nullptr, [] { return true; }, [] { return nozzleLine(0); }, nullptr, nullptr},
    }},
  };
}

void showStep() {
  const Wizard& w = wizards[active];
  const Step& s = w.steps[stepIdx];
  lv_label_set_text_fmt(wzProgress, "%s  •  Step %d of %d", w.name, stepIdx + 1, (int)w.steps.size());
  lv_label_set_text(wzTitle, s.title);
  lv_label_set_text(wzBody, s.body);
  setVisible(wzMat, w.needsMaterial && stepIdx == 0);
  setVisible(wzExtra, s.extraText != nullptr);
  if (s.extraText) lv_label_set_text(lv_obj_get_child(wzExtra, 0), s.extraText);
  bool last = stepIdx == (int)w.steps.size() - 1;
  lv_label_set_text(lv_obj_get_child(wzNext, 0), last ? LV_SYMBOL_OK "  Finish" : "Next  " LV_SYMBOL_RIGHT);
  lv_label_set_text(lv_obj_get_child(wzBack, 0), stepIdx == 0 ? LV_SYMBOL_CLOSE "  Cancel" : LV_SYMBOL_LEFT "  Back");
  if (s.enter) s.enter();
}

void startWizard(int i) {
  active = i;
  stepIdx = 0;
  setVisible(wzList, false);
  setVisible(wzRun, true);
  showStep();
}

void endWizard() {
  active = -1;
  setVisible(wzRun, false);
  setVisible(wzList, true);
  toolsShowLauncher();  // wizards are opened from the Tools grid
}

}  // namespace

void toolsWizardStart(int i) {
  if (i < 0 || i >= (int)wizards.size()) return;
  startWizard(i);
}

void toolsWizardCancel() {
  if (active >= 0) {
    active = -1;
    setVisible(wzRun, false);
    setVisible(wzList, true);
  }
}

void toolsWizardsBuild(lv_obj_t* sec) {
  wzStartBtns.clear();
  active = -1;
  defineWizards();
  // list of wizards
  wzList = box(sec, kContentW, kContentH - 60);
  lv_obj_set_flex_flow(wzList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(wzList, 12, 0);
  for (size_t i = 0; i < wizards.size(); i++) {
    lv_obj_t* b = lv_button_create(wzList);
    lv_obj_set_size(b, kContentW, 96);
    lv_obj_set_style_bg_color(b, cCard(), 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_opa(b, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_t* ic = label(b, wizards[i].icon, &lv_font_montserrat_28, cBlue());
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t* n = label(b, wizards[i].name, &lv_font_montserrat_20, cText());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 56, 8);
    lv_obj_t* d = label(b, wizards[i].summary, &lv_font_montserrat_14, cMuted());
    lv_obj_align(d, LV_ALIGN_BOTTOM_LEFT, 56, -10);
    lv_obj_t* go = label(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_20, cMuted());
    lv_obj_align(go, LV_ALIGN_RIGHT_MID, -8, 0);
    onClick(b, [i] { startWizard((int)i); });
    wzStartBtns.push_back(b);
  }
  wzLock = label(wzList, LV_SYMBOL_WARNING "  Wizards are locked while a print is running", &lv_font_montserrat_16, cAmber());

  // running wizard
  wzRun = card(sec, kContentW, kContentH - 60);
  wzProgress = label(wzRun, "", &lv_font_montserrat_14, cMuted());
  wzTitle = label(wzRun, "", &lv_font_montserrat_28, cText());
  lv_obj_align(wzTitle, LV_ALIGN_TOP_LEFT, 0, 24);
  wzBody = label(wzRun, "", &lv_font_montserrat_16, cText());
  lv_obj_set_width(wzBody, kContentW - 28);
  lv_label_set_long_mode(wzBody, LV_LABEL_LONG_WRAP);
  lv_obj_align(wzBody, LV_ALIGN_TOP_LEFT, 0, 66);
  static const char* matMap[] = {"PLA", "PETG", "ABS/ASA", "TPU", ""};
  wzMat = segmented(wzRun, matMap, 440, 48);
  lv_obj_align(wzMat, LV_ALIGN_TOP_LEFT, 0, 124);
  onEvent(wzMat, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    material = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    if (active >= 0 && stepIdx == 0) showStep();  // re-send new target temperature
  });
  wzStatus = label(wzRun, "", &lv_font_montserrat_20, cAmber());
  lv_obj_align(wzStatus, LV_ALIGN_TOP_LEFT, 0, 186);
  wzExtra = button(wzRun, "", cBlue(), 220, 60);
  lv_obj_align(wzExtra, LV_ALIGN_BOTTOM_MID, 0, 0);
  onClick(wzExtra, [] {
    const Step& s = wizards[active].steps[stepIdx];
    if (s.extra) s.extra();
  });
  wzBack = button(wzRun, "", cCard2(), 200, 60, &lv_font_montserrat_20);
  lv_obj_align(wzBack, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(wzBack, [] {
    if (stepIdx == 0) {
      endWizard();
      return;
    }
    // cold pull: back from the last step restarts the cycle
    stepIdx = (wizards[active].name[0] == 'C' && wizards[active].name[1] == 'o' && stepIdx == 3) ? 0 : stepIdx - 1;
    showStep();
  });
  wzNext = button(wzRun, "", cGreen(), 200, 60, &lv_font_montserrat_20);
  lv_obj_align(wzNext, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(wzNext, [] {
    if (stepIdx + 1 >= (int)wizards[active].steps.size()) {
      if (wizards[active].needsMaterial) send(activePrinter().cmd().nozzleTemp(0));
      toast(LV_SYMBOL_OK "  Wizard finished", cGreen());
      endWizard();
      return;
    }
    stepIdx++;
    showStep();
  });
  setVisible(wzRun, false);
}

void toolsWizardsRefresh() {
  bool printing = st().isPrinting();
  for (lv_obj_t* b : wzStartBtns) setEnabled(b, online() && !printing);
  setVisible(wzLock, printing);
  if (active < 0) return;
  const Step& s = wizards[active].steps[stepIdx];
  bool ready = s.ready ? s.ready() : true;
  std::string line = s.status ? s.status() : "";
  if (!ready) line = LV_SYMBOL_REFRESH "  " + line;
  else line = LV_SYMBOL_OK "  " + line;
  lv_label_set_text(wzStatus, line.c_str());
  lv_obj_set_style_text_color(wzStatus, ready ? cGreen() : cAmber(), 0);
  setEnabled(wzNext, ready && online());
  setEnabled(wzExtra, online());
}

// ================================================================ automations
namespace {
lv_obj_t *apLayer, *apInfo, *apArm, *apMinus, *apPlus;
int apValue = 0;
std::vector<lv_obj_t*> apSwitches;

lv_obj_t* autoSwitch(lv_obj_t* parent, const char* name, const char* hint, std::function<bool&()> ref) {
  lv_obj_t* row = box(parent, 300, 62);
  lv_obj_t* n = label(row, name, &lv_font_montserrat_16, cText());
  lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 6);
  lv_obj_t* h = label(row, hint, &lv_font_montserrat_14, cMuted());
  lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 0, -8);
  lv_obj_t* sw = lv_switch_create(row);
  lv_obj_set_size(sw, 68, 36);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
  if (ref()) lv_obj_add_state(sw, LV_STATE_CHECKED);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw, ref](lv_event_t*) {
    ref() = lv_obj_has_state(sw, LV_STATE_CHECKED);
    act().touch();  // automation settings are saved with the activity data
  });
  apSwitches.push_back(sw);
  return sw;
}
}  // namespace

void toolsAutoBuild(lv_obj_t* sec) {
  apSwitches.clear();
  apValue = 0;
  // pause at layer
  lv_obj_t* l = card(sec, 330, kContentH - 60);
  label(l, "Pause at layer", &lv_font_montserrat_20, cText());
  lv_obj_t* h = label(l, "Pauses the print once the layer is reached - for magnets, nuts or a colour change.",
                      &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(h, 300);
  lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
  lv_obj_align(h, LV_ALIGN_TOP_LEFT, 0, 32);
  apMinus = button(l, LV_SYMBOL_MINUS, cCard2(), 64, 60, &lv_font_montserrat_20);
  lv_obj_align(apMinus, LV_ALIGN_TOP_LEFT, 0, 100);
  apLayer = label(l, "--", &lv_font_montserrat_40, cText());
  lv_obj_set_width(apLayer, 150);
  lv_obj_set_style_text_align(apLayer, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(apLayer, LV_ALIGN_TOP_LEFT, 76, 108);
  apPlus = button(l, LV_SYMBOL_PLUS, cCard2(), 64, 60, &lv_font_montserrat_20);
  lv_obj_align(apPlus, LV_ALIGN_TOP_LEFT, 238, 100);
  auto bump = [](int d) {
    int total = st().totalLayers > 0 ? st().totalLayers : 9999;
    int minL = st().layer > 0 ? st().layer + 1 : 1;
    if (apValue <= 0) apValue = minL;
    apValue += d;
    if (apValue < minL) apValue = minL;
    if (apValue > total) apValue = total;
  };
  onClick(apMinus, [bump] { bump(-1); });
  onClick(apPlus, [bump] { bump(+1); });
  onEvent(apMinus, LV_EVENT_LONG_PRESSED_REPEAT, [bump](lv_event_t*) { bump(-5); });
  onEvent(apPlus, LV_EVENT_LONG_PRESSED_REPEAT, [bump](lv_event_t*) { bump(+5); });
  apInfo = label(l, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(apInfo, 300);
  lv_label_set_long_mode(apInfo, LV_LABEL_LONG_WRAP);
  lv_obj_align(apInfo, LV_ALIGN_TOP_LEFT, 0, 176);
  apArm = button(l, "", cBlue(), 302, 60, &lv_font_montserrat_20);
  lv_obj_align(apArm, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(apArm, [] {
    Automation& a = act().automation();
    if (a.pauseAtLayer > 0) {
      a.pauseAtLayer = -1;
      toast("Layer pause cancelled", cBlue());
    } else if (apValue > 0) {
      a.pauseAtLayer = apValue;
      char b[48];
      snprintf(b, sizeof b, "Will pause at layer %d", apValue);
      toast(b, cGreen());
    }
  });

  // after print
  lv_obj_t* r = card(sec, kContentW - 342, kContentH - 60);
  lv_obj_align(r, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(r, "When a print finishes", &lv_font_montserrat_20, cText());
  lv_obj_t* list = box(r, kContentW - 370, 270);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 34);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(list, 4, 0);
  autoSwitch(list, "Turn fans off", "Part, aux and chamber fans", [] () -> bool& { return act().automation().fansOffAfterPrint; });
  autoSwitch(list, "Light off after 10 min", "Saves the LED strip", [] () -> bool& { return act().automation().lightOffAfterPrint; });
  autoSwitch(list, "Beep when done", "3 beeps (needs a buzzer)", [] () -> bool& { return act().automation().beepOnFinish; });
  static bool bedAlert = true;
  bedAlert = act().automation().bedCoolAlertC > 0;
  lv_obj_t* sw = autoSwitch(list, "Alert when bed is cool", "Below 35°C: part pops off", [] () -> bool& { return bedAlert; });
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [](lv_event_t*) {
    act().automation().bedCoolAlertC = bedAlert ? 35 : 0;
    act().touch();
  });
}

void toolsAutoRefresh() {
  const PrinterState& s = st();
  Automation& a = act().automation();
  bool printing = s.job() == JobState::Running || s.job() == JobState::Paused || s.job() == JobState::Prepare;
  if (apValue <= 0 && s.layer >= 0) apValue = s.layer + 10 < (s.totalLayers > 0 ? s.totalLayers : 10) ? s.layer + 10 : s.layer + 1;
  int shown = a.pauseAtLayer > 0 ? a.pauseAtLayer : apValue;
  if (shown > 0) lv_label_set_text_fmt(apLayer, "%d", shown);
  else lv_label_set_text(apLayer, "--");
  if (!printing)
    lv_label_set_text(apInfo, "Start a print first, then pick the layer.");
  else if (s.totalLayers > 0)
    lv_label_set_text_fmt(apInfo, "Now at layer %d of %d.", s.layer < 0 ? 0 : s.layer, s.totalLayers);
  else
    lv_label_set_text(apInfo, "");
  bool armed = a.pauseAtLayer > 0;
  lv_label_set_text(lv_obj_get_child(apArm, 0), armed ? LV_SYMBOL_CLOSE "  Cancel layer pause" : LV_SYMBOL_PAUSE "  Arm layer pause");
  lv_obj_set_style_bg_color(apArm, armed ? cAmber() : cBlue(), 0);
  setEnabled(apArm, printing || armed);
  setEnabled(apMinus, printing && !armed);
  setEnabled(apPlus, printing && !armed);
}

}  // namespace ui
