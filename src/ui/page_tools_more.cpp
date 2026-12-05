// Tools: Calibration, Filament dryer (heated bed), Heat soak (chamber)
#include <cmath>
#include <cstdio>
#include <cstring>

#include "platform.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {

lv_obj_t* stepper(lv_obj_t* parent, const char* name, int y, lv_obj_t** valueOut, std::function<void(int)> onStep) {
  lv_obj_t* row = box(parent, 300, 60);
  lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, y);
  lv_obj_t* n = label(row, name, &lv_font_montserrat_16, cMuted());
  lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* m = button(row, LV_SYMBOL_MINUS, cCard2(), 52, 52, &lv_font_montserrat_20);
  lv_obj_align(m, LV_ALIGN_RIGHT_MID, -148, 0);
  lv_obj_t* v = label(row, "--", &lv_font_montserrat_20, cText());
  lv_obj_set_width(v, 88);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(v, LV_ALIGN_RIGHT_MID, -56, 0);
  lv_obj_t* p = button(row, LV_SYMBOL_PLUS, cCard2(), 52, 52, &lv_font_montserrat_20);
  lv_obj_align(p, LV_ALIGN_RIGHT_MID, 0, 0);
  onClick(m, [onStep] { onStep(-1); });
  onClick(p, [onStep] { onStep(+1); });
  onEvent(m, LV_EVENT_LONG_PRESSED_REPEAT, [onStep](lv_event_t*) { onStep(-1); });
  onEvent(p, LV_EVENT_LONG_PRESSED_REPEAT, [onStep](lv_event_t*) { onStep(+1); });
  *valueOut = v;
  return row;
}

lv_obj_t* note(lv_obj_t* parent, const char* text, int w) {
  lv_obj_t* l = label(parent, text, &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(l, w);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  return l;
}

// ================================================================ calibration
struct CalItem { const char* name; const char* hint; int minutes; bool* value; };
bool calBed = true, calVib = true, calMotor = false, calLidar = false;
lv_obj_t *calStart, *calTime, *calLock;
std::vector<lv_obj_t*> calSwitches;

bool hasLidar() { return hasMicroLidar(prof->model); }

void updateCalTime() {
  int m = (calBed ? 6 : 0) + (calVib ? 5 : 0) + (calMotor ? 10 : 0) + (calLidar && hasLidar() ? 3 : 0);
  if (m) lv_label_set_text_fmt(calTime, "About %d minutes", m);
  else lv_label_set_text(calTime, "Pick at least one calibration");
}

// ================================================================ dryer
lv_obj_t *drySetup, *dryRun, *dryTempVal, *dryHoursVal, *dryRing, *dryLeft, *dryInfo, *dryGauge, *dryStart;
int dryTemp = 55, dryHours = 6, dryPreset = 0;
std::vector<lv_obj_t*> dryPresetBtns;

void selectPreset(int i) {
  dryPreset = i;
  dryTemp = kDryPresets[i].bedC > prof->maxBedC ? prof->maxBedC : kDryPresets[i].bedC;
  dryHours = kDryPresets[i].hours;
  for (size_t k = 0; k < dryPresetBtns.size(); k++)
    lv_obj_set_style_bg_color(dryPresetBtns[k], (int)k == i ? cBlue() : cCard2(), 0);
}

// ================================================================ heat soak
lv_obj_t *soakTargetVal, *soakBedVal, *soakGauge, *soakState, *soakBtn;
int soakTarget = 45, soakBed = 100;

}  // namespace

// ---------------------------------------------------------------- calibration
void toolsCalibrationBuild(lv_obj_t* sec) {
  calSwitches.clear();
  calLidar = hasLidar();
  lv_obj_t* left = card(sec, 400, kContentH - 60);
  label(left, "Run calibrations", &lv_font_montserrat_20, cText());
  lv_obj_t* list = box(left, 372, 270);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(list, 4, 0);
  CalItem items[] = {
    {"Bed leveling", "Probes the plate for a mesh", 6, &calBed},
    {"Vibration compensation", "Measures resonance (input shaping)", 5, &calVib},
    {"Motor noise cancellation", "Quieter motors, ~10 min", 10, &calMotor},
    {"Micro lidar", "X1 series only", 3, &calLidar},
  };
  for (CalItem& it : items) {
    if (it.value == &calLidar && !hasLidar()) continue;
    lv_obj_t* row = box(list, 372, 62);
    lv_obj_t* n = label(row, it.name, &lv_font_montserrat_16, cText());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 6);
    lv_obj_t* h = label(row, it.hint, &lv_font_montserrat_14, cMuted());
    lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 0, -8);
    lv_obj_t* sw = lv_switch_create(row);
    lv_obj_set_size(sw, 68, 36);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (*it.value) lv_obj_add_state(sw, LV_STATE_CHECKED);
    bool* v = it.value;
    onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw, v](lv_event_t*) {
      *v = lv_obj_has_state(sw, LV_STATE_CHECKED);
      updateCalTime();
    });
    calSwitches.push_back(sw);
  }

  lv_obj_t* right = card(sec, kContentW - 412, kContentH - 60);
  lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
  const int rw = kContentW - 412 - 28;
  label(right, LV_SYMBOL_WARNING "  Before you start", &lv_font_montserrat_16, cAmber());
  lv_obj_t* n1 = note(right, "Remove everything from the build plate, put the plate on and close the lid / door. "
                             "The printer homes and moves the bed.", rw);
  lv_obj_align(n1, LV_ALIGN_TOP_LEFT, 0, 30);
  calTime = label(right, "", &lv_font_montserrat_20, cText());
  lv_obj_align(calTime, LV_ALIGN_TOP_LEFT, 0, 140);
  calLock = label(right, "", &lv_font_montserrat_14, cAmber());
  lv_obj_set_width(calLock, rw);
  lv_label_set_long_mode(calLock, LV_LABEL_LONG_WRAP);
  lv_obj_align(calLock, LV_ALIGN_TOP_LEFT, 0, 176);
  calStart = button(right, LV_SYMBOL_PLAY "  Start", cGreen(), rw, 60, &lv_font_montserrat_20);
  lv_obj_align(calStart, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(calStart, [] {
    confirm("Start calibration?", "The build plate must be empty. The printer will move and may be loud.", "Start",
            cGreen(), [] {
              if (send(activePrinter().cmd().calibration(calLidar && hasLidar(), calVib, calBed, calMotor),
                       "Calibration started"))
                actionMonitorCalibration(calLidar && hasLidar(), calVib, calBed, calMotor);
            });
  });
  updateCalTime();
}

void toolsCalibrationRefresh() {
  // the printer reports IDLE while calibrating or homing, so also look at the stage
  bool printing = st().isPrinting() || stageIsBusy(st().stage);
  bool any = calBed || calVib || calMotor || (calLidar && hasLidar());
  setEnabled(calStart, online() && !printing && any);
  lv_label_set_text(calLock, printing ? "A job or calibration is running. Wait until the printer is idle." : "");
}

// ---------------------------------------------------------------- dryer
void toolsDryerBuild(lv_obj_t* sec) {
  dryPresetBtns.clear();
  // ---- setup view
  drySetup = box(sec, kContentW, kContentH - 60);
  lv_obj_t* left = card(drySetup, 400, kContentH - 60);
  label(left, "Material", &lv_font_montserrat_16, cMuted());
  lv_obj_t* presets = box(left, 372, 104);
  lv_obj_align(presets, LV_ALIGN_TOP_LEFT, 0, 26);
  lv_obj_set_flex_flow(presets, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(presets, 8, 0);
  for (int i = 0; i < kDryPresetCount; i++) {
    lv_obj_t* b = button(presets, kDryPresets[i].name, cCard2(), 118, 48, &lv_font_montserrat_16);
    onClick(b, [i] { selectPreset(i); });
    dryPresetBtns.push_back(b);
  }
  stepper(left, "Bed temp", 140, &dryTempVal, [](int d) {
    dryTemp += d * 5;
    if (dryTemp < 40) dryTemp = 40;
    if (dryTemp > prof->maxBedC) dryTemp = prof->maxBedC;
  });
  stepper(left, "Time", 204, &dryHoursVal, [](int d) {
    dryHours += d;
    if (dryHours < 1) dryHours = 1;
    if (dryHours > 12) dryHours = 12;
  });
  dryStart = button(left, LV_SYMBOL_PLAY "  Start drying", cGreen(), 372, 56, &lv_font_montserrat_20);
  lv_obj_align(dryStart, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(dryStart, [] {
    confirm("Start drying?", "Clear the build plate first. The printer homes, then moves the toolhead and bed out of the way "
            "before you put the spool on.", "Start", cGreen(), [] {
              dryingFlowBed(printers().activeIndex(), dryTemp, dryHours, kDryPresets[dryPreset].name);
            });
  });

  lv_obj_t* right = card(drySetup, kContentW - 412, kContentH - 60);
  lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
  const int rw = kContentW - 412 - 28;
  label(right, "How it works", &lv_font_montserrat_16, cText());
  lv_obj_t* n = note(right,
                     "1. Lay the spool flat on the build plate.\n"
                     "2. Cover it with the filament box (or any cardboard box).\n"
                     "3. Enclosed printers: leave the top lid slightly open so moisture can escape.\n"
                     "4. The bed heater switches off automatically when the time is up or if a print starts.",
                     rw);
  lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 30);
  lv_obj_t* ams = note(right, "AMS 2 Pro / AMS HT: use Prepare > Filament > tap the unit's humidity for its built-in dryer.", rw);
  lv_obj_align(ams, LV_ALIGN_BOTTOM_LEFT, 0, 0);

  // ---- running view
  dryRun = box(sec, kContentW, kContentH - 60);
  lv_obj_t* rl = card(dryRun, 400, kContentH - 60);
  dryRing = lv_arc_create(rl);
  lv_obj_set_size(dryRing, 220, 220);
  lv_obj_align(dryRing, LV_ALIGN_TOP_MID, 0, 0);
  lv_arc_set_rotation(dryRing, 270);
  lv_arc_set_bg_angles(dryRing, 0, 360);
  lv_arc_set_range(dryRing, 0, 1000);
  lv_obj_remove_style(dryRing, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(dryRing, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(dryRing, 14, LV_PART_MAIN);
  lv_obj_set_style_arc_width(dryRing, 14, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(dryRing, cCard2(), LV_PART_MAIN);
  lv_obj_set_style_arc_color(dryRing, cAmber(), LV_PART_INDICATOR);
  lv_obj_set_style_anim_duration(dryRing, 600, 0);
  dryLeft = label(rl, "", &lv_font_montserrat_28, cText());
  lv_obj_set_width(dryLeft, 200);
  lv_obj_set_style_text_align(dryLeft, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(dryLeft, LV_ALIGN_TOP_MID, 0, 88);
  lv_obj_t* lt = label(rl, "left", &lv_font_montserrat_14, cMuted());
  lv_obj_align(lt, LV_ALIGN_TOP_MID, 0, 126);
  lv_obj_t* stop = button(rl, LV_SYMBOL_STOP "  Stop drying", cRed(), 372, 56, &lv_font_montserrat_20);
  lv_obj_align(stop, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(stop, [] {
    confirm("Stop drying?", "The bed heater switches off.", "Stop", cRed(), [] {
      ToolTick t = printers().active().dryer.stop(activePrinter().cmd(), "");
      for (const std::string& c : t.cmds) send(c);
      toast("Dryer stopped", cBlue());
    });
  });
  lv_obj_t* rr = card(dryRun, kContentW - 412, kContentH - 60);
  lv_obj_align(rr, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(rr, "Bed", &lv_font_montserrat_16, cMuted());
  dryGauge = heatGauge(rr, 150, true);
  lv_obj_align(dryGauge, LV_ALIGN_TOP_MID, 0, 28);
  dryInfo = label(rr, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(dryInfo, kContentW - 440);
  lv_label_set_long_mode(dryInfo, LV_LABEL_LONG_WRAP);
  lv_obj_align(dryInfo, LV_ALIGN_BOTTOM_LEFT, 0, 0);

  selectPreset(dryPreset);
}

void toolsDryerRefresh() {
  DryerSession& d = printers().active().dryer;
  bool running = d.active();
  setVisible(drySetup, !running);
  setVisible(dryRun, running);
  if (!running) {
    lv_label_set_text_fmt(dryTempVal, "%d°C", dryTemp);
    lv_label_set_text_fmt(dryHoursVal, "%d h", dryHours);
    setEnabled(dryStart, online() && !st().isPrinting());
    return;
  }
  int left = d.remainingMin(uptimeSec());
  int done = d.totalMin() - left;
  lv_arc_set_value(dryRing, d.totalMin() ? done * 1000 / d.totalMin() : 0);
  lv_label_set_text(dryLeft, fmtDuration(left).c_str());
  heatGaugeSet(dryGauge, st().bed, (float)d.targetC(), prof->maxBedC);
  char b[120];
  char hm[8];
  snprintf(b, sizeof b, "Drying at %d°C for %s. %s", d.targetC(), fmtDuration(d.totalMin()).c_str(),
           localTimeHM(left, hm, sizeof hm) ? (std::string("Ends at ") + hm + ".").c_str() : "");
  lv_label_set_text(dryInfo, b);
}

// ---------------------------------------------------------------- heat soak
void toolsSoakBuild(lv_obj_t* sec) {
  lv_obj_t* left = card(sec, 400, kContentH - 60);
  label(left, "Heat soak", &lv_font_montserrat_20, cText());
  lv_obj_t* h = note(left, "Warms the chamber with the bed before printing ABS, ASA, PC or nylon, so parts warp less. "
                           "Fans stay low and you get an alert when the chamber is warm.", 372);
  lv_obj_align(h, LV_ALIGN_TOP_LEFT, 0, 32);
  stepper(left, "Chamber", 120, &soakTargetVal, [](int d) {
    soakTarget += d * 5;
    if (soakTarget < 30) soakTarget = 30;
    if (soakTarget > 60) soakTarget = 60;
  });
  stepper(left, "Bed", 184, &soakBedVal, [](int d) {
    soakBed += d * 5;
    if (soakBed < 80) soakBed = 80;
    if (soakBed > prof->maxBedC) soakBed = prof->maxBedC;
  });
  soakBtn = button(left, "", cGreen(), 372, 56, &lv_font_montserrat_20);
  lv_obj_align(soakBtn, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(soakBtn, [] {
    HeatSoakSession& s = printers().active().soak;
    if (s.active()) {
      ToolTick t = s.stop(activePrinter().cmd(), false);
      for (const std::string& c : t.cmds) send(c);
      toast("Heat soak stopped", cBlue());
    } else {
      s.start(soakTarget, soakBed, uptimeSec());
      toast("Heat soak started", cGreen());
    }
  });

  lv_obj_t* right = card(sec, kContentW - 412, kContentH - 60);
  lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(right, "Chamber", &lv_font_montserrat_16, cMuted());
  soakGauge = heatGauge(right, 150, true);
  lv_obj_align(soakGauge, LV_ALIGN_TOP_MID, 0, 28);
  soakState = label(right, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(soakState, kContentW - 440);
  lv_label_set_long_mode(soakState, LV_LABEL_LONG_WRAP);
  lv_obj_align(soakState, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void toolsSoakRefresh() {
  HeatSoakSession& s = printers().active().soak;
  lv_label_set_text_fmt(soakTargetVal, "%d°C", soakTarget);
  lv_label_set_text_fmt(soakBedVal, "%d°C", soakBed);
  heatGaugeSet(soakGauge, st().chamber, s.active() ? (float)s.targetC() : NAN, 65);
  lv_label_set_text(lv_obj_get_child(soakBtn, 0), s.active() ? LV_SYMBOL_STOP "  Stop heat soak" : LV_SYMBOL_PLAY "  Start heat soak");
  lv_obj_set_style_bg_color(soakBtn, s.active() ? cRed() : cGreen(), 0);
  setEnabled(soakBtn, online() && (s.active() || !st().isPrinting()));
  if (s.active())
    lv_label_set_text_fmt(soakState, "Heating for %d min. Keep the lid and door closed.", s.elapsedMin(uptimeSec()));
  else
    lv_label_set_text(soakState, "Tip: start the soak 15-30 minutes before an ABS/ASA print.");
}

}  // namespace ui
