// Prepare: Temperature | Filament | Files
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>

#include "ams_info.h"
#include "ams_mapping.h"
#include "file_service.h"
#include "settings.h"
#include "ui_internal.h"

namespace ui {
namespace {

lv_obj_t *secTemp, *secFil, *secFiles;

// ---------------------------------------------------------- temperature
struct Heater {
  const char* name;
  int step, maxC;
  std::function<std::string(int)> cmd;
  lv_obj_t *gauge, *status, *target, *minus, *plus;
  int pending = -1;          // value the user dialled, shown until the printer agrees
  uint32_t pendingAge = 0;
};
Heater heaters[3];
int heaterCount = 0;

float currentOf(int i) { return i == 0 ? st().nozzle : i == 1 ? st().bed : st().chamber; }
float targetOf(int i) { return i == 0 ? st().nozzleTarget : i == 1 ? st().bedTarget : NAN; }

void setTarget(int i, int value) {
  Heater& h = heaters[i];
  if (value < 0) value = 0;
  if (value > h.maxC) value = h.maxC;
  h.pending = value;
  h.pendingAge = 0;
  send(h.cmd(value));
}

void heaterRow(lv_obj_t* parent, int i, int y) {
  Heater& h = heaters[i];
  lv_obj_t* row = box(parent, 384, 92);
  lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, y);
  h.gauge = heatGauge(row, 88, false);
  lv_obj_align(h.gauge, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* n = label(row, h.name, &lv_font_montserrat_16, cText());
  lv_obj_align(n, LV_ALIGN_LEFT_MID, 98, -12);
  h.status = label(row, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(h.status, LV_ALIGN_LEFT_MID, 98, 12);
  h.minus = button(row, LV_SYMBOL_MINUS, cCard2(), 56, 60, &lv_font_montserrat_20);
  lv_obj_align(h.minus, LV_ALIGN_RIGHT_MID, -140, 0);
  // the target is a button: tap for the numpad
  lv_obj_t* tb = lv_button_create(row);
  lv_obj_set_size(tb, 76, 60);
  lv_obj_set_style_bg_color(tb, cCard(), 0);
  lv_obj_set_style_border_width(tb, 2, 0);
  lv_obj_set_style_border_color(tb, cCard2(), 0);
  lv_obj_set_style_shadow_width(tb, 0, 0);
  lv_obj_set_style_radius(tb, 12, 0);
  lv_obj_set_style_pad_all(tb, 0, 0);
  lv_obj_align(tb, LV_ALIGN_RIGHT_MID, -60, 0);
  h.target = label(tb, "--", &lv_font_montserrat_20, cText());
  lv_obj_center(h.target);
  onClick(tb, [i] { editHeater(i); });
  h.plus = button(row, LV_SYMBOL_PLUS, cCard2(), 56, 60, &lv_font_montserrat_20);
  lv_obj_align(h.plus, LV_ALIGN_RIGHT_MID, 0, 0);
  auto shown = [i] {
    Heater& hh = heaters[i];
    if (hh.pending >= 0) return hh.pending;
    float t = targetOf(i);
    return std::isnan(t) ? 0 : (int)lroundf(t);
  };
  onClick(h.minus, [i, shown] { setTarget(i, shown() - tempStep()); });
  onClick(h.plus, [i, shown] {
    int v = shown();
    setTarget(i, v == 0 && i == 0 ? 170 : v + tempStep());  // jump straight to a useful nozzle temp
  });
  // long press repeats
  onEvent(h.minus, LV_EVENT_LONG_PRESSED_REPEAT, [i, shown](lv_event_t*) { setTarget(i, shown() - tempStep()); });
  onEvent(h.plus, LV_EVENT_LONG_PRESSED_REPEAT, [i, shown](lv_event_t*) { setTarget(i, shown() + tempStep()); });
}

int gTempStep = 5;
void setTempStep(int s) { gTempStep = s; }

struct Preset { const char* name; int nozzle, bed; };
const Preset kPresets[] = {{"PLA", 220, 60}, {"PETG", 250, 80}, {"ABS/ASA", 260, 100}, {"TPU", 230, 40}};

void buildTemp(lv_obj_t* sec) {
  lv_obj_t* left = card(sec, 412, kContentH - 60);
  heaters[0] = {"Nozzle", 5, prof->maxNozzleC, [](int c) { return activePrinter().cmd().nozzleTemp(c); }};
  heaters[1] = {"Bed", 5, prof->maxBedC, [](int c) { return activePrinter().cmd().bedTemp(c); }};
  heaterCount = 2;
  if (prof->chamberHeat) {
    heaters[2] = {"Chamber", 5, 65, [](int c) { return activePrinter().cmd().chamberTemp(c); }};
    heaterCount = 3;
  }
  for (int i = 0; i < heaterCount; i++) heaterRow(left, i, i * (heaterCount == 3 ? 108 : 120));

  lv_obj_t* right = card(sec, kContentW - 424, kContentH - 60);
  lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
  label(right, "Preheat", &lv_font_montserrat_16, cMuted());
  lv_obj_t* list = box(right, kContentW - 452, 300);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 28);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(list, 8, 0);
  for (const Preset& p : kPresets) {
    char b[40];
    snprintf(b, sizeof b, "%s  %d / %d", p.name, p.nozzle, p.bed);
    lv_obj_t* btn = button(list, b, cBlue(), kContentW - 452, 52);
    int bed = p.bed > prof->maxBedC ? prof->maxBedC : p.bed;
    int noz = p.nozzle;
    onClick(btn, [noz, bed] {
      setTarget(0, noz);
      setTarget(1, bed);
      toast("Preheating", cGreen());
    });
  }
  lv_obj_t* off = button(list, LV_SYMBOL_POWER "  Cool down", cCard2(), kContentW - 452, 52);
  static const char* stepMap[] = {"1°", "5°", "10°", "25°", ""};
  lv_obj_t* sl = label(right, "Step for - / +  (tap target to type)", &lv_font_montserrat_14, cMuted());
  lv_obj_align(sl, LV_ALIGN_BOTTOM_LEFT, 0, -50);
  lv_obj_t* stepSeg = segmented(right, stepMap, kContentW - 452, 44);
  lv_obj_align(stepSeg, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  static const int steps[] = {1, 5, 10, 25};
  for (int k = 0; k < 4; k++)
    if (steps[k] == tempStep()) lv_buttonmatrix_set_button_ctrl(stepSeg, k, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(stepSeg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    uint32_t b = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    setTempStep(b < 4 ? steps[b] : 5);
  });
  onClick(off, [] {
    for (int i = 0; i < heaterCount; i++) setTarget(i, 0);
    toast("Heaters off", cBlue());
  });
}

void refreshTemp() {
  for (int i = 0; i < heaterCount; i++) {
    Heater& h = heaters[i];
    float t = targetOf(i);
    float shownTarget = h.pending >= 0 ? (float)h.pending : t;
    heatGaugeSet(h.gauge, currentOf(i), shownTarget, h.maxC);
    float cur = currentOf(i);
    if (isHeating(cur, shownTarget)) {
      lv_label_set_text(h.status, LV_SYMBOL_UP " Heating");
      lv_obj_set_style_text_color(h.status, cAmber(), 0);
    } else if (!std::isnan(shownTarget) && shownTarget > 0) {
      lv_label_set_text(h.status, LV_SYMBOL_OK " At temp");
      lv_obj_set_style_text_color(h.status, cGreen(), 0);
    } else if (!std::isnan(cur) && cur > 50) {
      lv_label_set_text(h.status, LV_SYMBOL_DOWN " Cooling");
      lv_obj_set_style_text_color(h.status, lv_color_hex(0x60A5FA), 0);
    } else {
      lv_label_set_text(h.status, "Off");
      lv_obj_set_style_text_color(h.status, cMuted(), 0);
    }
    // drop the pending value once the printer reports it (or after 5 s)
    if (h.pending >= 0 && ((!std::isnan(t) && (int)lroundf(t) == h.pending) || ++h.pendingAge > 10)) h.pending = -1;
    int shown = h.pending >= 0 ? h.pending : (std::isnan(t) ? -1 : (int)lroundf(t));
    if (i == 2 && h.pending < 0) shown = -1;  // chamber target isn't reported; show dialled value only
    if (shown > 0) lv_label_set_text_fmt(h.target, "%d°C", shown);
    else lv_label_set_text(h.target, shown == 0 ? "Off" : "--");
    setEnabled(h.minus, online());
    setEnabled(h.plus, online());
  }
}

// ---------------------------------------------------------- filament
lv_obj_t *filUnits, *filSlots, *filInfo, *filInfo2, *filUnitInfo, *btnLoad, *btnUnload, *btnEdit, *btnSync, *filLock;
int selUnit = 0, selTray = -1;
uint32_t filSig = 0, unitSig = 0;
std::string unitNames[17];   // up to 16 units (H2D allows 12: 4 AMS + 8 AMS HT) + Ext
const char* unitMap[20];
bool unitTwoRows = false;

// The last tab is always the external spool (selUnit == ams.size()).
bool extSelected() { return selUnit >= (int)st().ams.size(); }
const AmsUnit* curUnit() {
  const PrinterState& s = st();
  if (s.ams.empty() || selUnit >= (int)s.ams.size()) return nullptr;
  return &s.ams[selUnit];
}
// Selected slot as (ams id, slot, tray index); external = (255, 254, 254).
bool selectedSlot(int& amsId, int& slot, int& target, const AmsTray*& tray) {
  const PrinterState& s = st();
  if (extSelected()) {
    amsId = 255; slot = 254; target = 254; tray = &s.external;
    return true;
  }
  const AmsUnit* u = curUnit();
  if (!u || selTray < 0 || selTray >= amsCaps(u->kind).slots) return false;
  amsId = u->id; slot = selTray; target = trayIndex(u->id, selTray); tray = &u->trays[selTray];
  return true;
}
std::string selectedName() {
  const PrinterState& s = st();
  if (extSelected()) return "External spool";
  const AmsUnit* u = curUnit();
  if (!u) return "";
  return amsUnitName(s, selUnit) + (amsCaps(u->kind).slots > 1 ? std::to_string(selTray + 1) : "");
}

std::string unitDetails(const AmsUnit& u) {
  AmsCaps caps = amsCaps(u.kind);
  std::string d = caps.name;
  if (u.humidityPct >= 0) d += "  •  humidity " + std::to_string(u.humidityPct) + "%";
  else if (u.humidity >= 0 && caps.humiditySensor) d += "  •  humidity " + std::to_string(u.humidity) + "/5 (5 = driest)";
  else if (!caps.humiditySensor) d += "  •  no humidity sensor";
  if (!std::isnan(u.temp)) {
    char b[24];
    snprintf(b, sizeof b, "  •  %.0f°C", u.temp);
    d += b;
  }
  if (u.dryRemainMin > 0) d += "  •  drying, " + fmtDuration(u.dryRemainMin) + " left";
  else if (caps.drying) d += "  •  dryer up to " + std::to_string(caps.maxDryC) + "°C";
  return d;
}

void rebuildSlots() {
  lv_obj_clean(filSlots);
  const PrinterState& s = st();
  const AmsUnit* u = curUnit();
  if (!u) {   // external spool holder
    lv_obj_t* c = slotChip(filSlots, s.external, 200, unitTwoRows ? 96 : 128, s.amsTrayNow == 254, true);
    lv_obj_t* tagl = label(c, "Ext", &lv_font_montserrat_14,
                           s.external.present && lv_color_brightness(trayColor(s.external)) > 150 ? lv_color_hex(0x111111) : cMuted());
    lv_obj_align(tagl, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    if (s.ams.empty()) {
      lv_obj_t* l = label(filSlots, "No AMS connected.\nPlug one in and it is\ndetected automatically.", &lv_font_montserrat_14, cMuted());
      lv_obj_set_width(l, 260);
    }
    toolheadTile(filSlots, s, 120, unitTwoRows ? 96 : 128);
    return;
  }
  int n = amsCaps(u->kind).slots;
  int H = unitTwoRows ? 96 : 128;
  bool feeding = s.isPrinting() || stageIsBusy(s.stage);
  // the AMS body with its spools on the left, the toolhead on the right
  lv_obj_t* body = lv_obj_create(filSlots);
  lv_obj_remove_style_all(body);
  int bodyW = n == 1 ? 150 : kContentW - 28 - 120 - 12;
  lv_obj_set_size(body, bodyW, H);
  amsBodyStyle(body, u->kind);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);
  int w = n == 1 ? 130 : (bodyW - 20) / n;
  for (int i = 0; i < n; i++) {
    bool active = s.amsTrayNow == trayIndex(u->id, i);
    std::string sl = n == 1 ? amsUnitName(s, selUnit) : amsUnitName(s, selUnit) + std::to_string(i + 1);
    lv_obj_t* c = spoolTile(body, u->trays[i], w, H - 12, active, selTray == i, sl, active && feeding);
    onClick(c, [i] {
      selTray = i;
      filSig = 0;  // force rebuild to show selection
    });
  }
  toolheadTile(filSlots, s, 120, H);
}

void buildFilament(lv_obj_t* sec) {
  lv_obj_t* c = card(sec, kContentW, kContentH - 60);
  for (int i = 0; i < 8; i++) unitMap[i] = "";
  unitMap[0] = "AMS";
  unitMap[1] = "";
  unitSig = 0;
  filUnits = segmented(c, unitMap, kContentW - 28, 44);
  lv_obj_add_event_cb(filUnits, [](lv_event_t* e) {
    selUnit = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    selTray = -1;
    filSig = 0;
  }, LV_EVENT_VALUE_CHANGED, nullptr);

  filUnitInfo = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(filUnitInfo, LV_ALIGN_TOP_LEFT, 0, 52);
  filSlots = box(c, kContentW - 28, 128);
  lv_obj_align(filSlots, LV_ALIGN_TOP_LEFT, 0, 76);
  lv_obj_set_flex_flow(filSlots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(filSlots, 12, 0);

  filInfo = label(c, "Tap a slot to select it", &lv_font_montserrat_20, cText());
  lv_obj_align(filInfo, LV_ALIGN_TOP_LEFT, 0, 210);
  filInfo2 = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(filInfo2, LV_ALIGN_TOP_LEFT, 0, 238);
  filLock = label(c, LV_SYMBOL_WARNING "  Load / unload is locked while printing. Pause first.", &lv_font_montserrat_14, cAmber());
  lv_obj_align(filLock, LV_ALIGN_BOTTOM_LEFT, 0, -64);

  const int bw = (kContentW - 28 - 3 * 10) / 4;
  btnEdit = button(c, LV_SYMBOL_EDIT "  Edit", cCard2(), bw, 56, &lv_font_montserrat_16);
  lv_obj_align(btnEdit, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  btnSync = button(c, LV_SYMBOL_REFRESH "  Sync", cCard2(), bw, 56, &lv_font_montserrat_16);
  lv_obj_align(btnSync, LV_ALIGN_BOTTOM_LEFT, bw + 10, 0);
  btnLoad = button(c, LV_SYMBOL_DOWNLOAD "  Load", cBlue(), bw, 56, &lv_font_montserrat_16);
  lv_obj_align(btnLoad, LV_ALIGN_BOTTOM_LEFT, 2 * (bw + 10), 0);
  btnUnload = button(c, LV_SYMBOL_UPLOAD "  Unload", cCard2(), bw, 56, &lv_font_montserrat_16);
  lv_obj_align(btnUnload, LV_ALIGN_BOTTOM_LEFT, 3 * (bw + 10), 0);
  onClick(btnEdit, [] {
    int amsId, slot, target;
    const AmsTray* t;
    if (selectedSlot(amsId, slot, target, t)) filamentEditDialog(amsId, slot, selectedName());
  });
  onClick(btnSync, [] {
    int amsId, slot, target;
    const AmsTray* t;
    if (!selectedSlot(amsId, slot, target, t) || amsId == 255) return;
    if (send(activePrinter().cmd().amsReadRfid(amsId, slot)))
      toast(("Reading the spool tag in " + selectedName() + "...").c_str(), cBlue());
  });

  onClick(btnLoad, [] {
    int amsId, slot, target;
    const AmsTray* t;
    if (!selectedSlot(amsId, slot, target, t)) return;
    std::string type = t->present ? t->type : "PLA";
    int temp = defaultNozzleTemp(type);
    std::string where = selectedName();
    char msg[180];
    if (target == 254)
      snprintf(msg, sizeof msg, "Load %s from the external spool? Feed the filament into the toolhead inlet when asked. Nozzle heats to %d°C.",
               type.c_str(), temp);
    else
      snprintf(msg, sizeof msg, "Load %s from %s? The nozzle heats to %d°C and the current filament is unloaded first.",
               type.c_str(), where.c_str(), temp);
    confirm("Load filament", msg, "Load", cBlue(), [target, temp] {
      if (send(activePrinter().cmd().amsLoadTarget(target, temp))) filamentAnimOpen(printers().activeIndex(), target, temp);
    });
  });
  onClick(btnUnload, [] {
    const PrinterState& s = st();
    std::string type = "PLA";
    for (const AmsUnit& u : s.ams)
      for (int i = 0; i < amsCaps(u.kind).slots; i++)
        if (trayIndex(u.id, i) == s.amsTrayNow && u.trays[i].present) type = u.trays[i].type;
    int temp = defaultNozzleTemp(type);
    confirm("Unload filament", "The nozzle heats up, the filament is cut and pulled back to the AMS / spool.", "Unload",
            cBlue(), [temp] {
              if (send(activePrinter().cmd().amsUnload(temp))) filamentAnimOpen(printers().activeIndex(), 255, temp);
            });
  });
}

void refreshFilament() {
  const PrinterState& s = st();
  // unit tabs follow what is plugged in (auto detection)
  uint32_t us = 7 + (uint32_t)s.ams.size();
  for (const AmsUnit& u : s.ams) us = us * 131 + u.id * 7 + (uint32_t)u.kind;
  if (us != unitSig) {
    unitSig = us;
    // every connected unit gets a tab. Up to 6 units: one row with the kind ("A  2 Pro").
    // More (P1/X1/A1 take 4, H2 takes 4 AMS + 8 AMS HT): short names, and a second row
    // past 8 tabs so each stays big enough to tap.
    int n = (int)s.ams.size() < 16 ? (int)s.ams.size() : 16;
    if (selUnit > n) selUnit = n;
    bool shortNames = n > 6;
    bool two = n + 1 > 8;
    int firstRow = two ? (n + 2) / 2 : n + 1;   // buttons in row 1
    int m = 0;
    for (int i = 0; i <= n; i++) {
      if (two && i == firstRow) unitMap[m++] = "\n";
      if (i < n) {
        const AmsUnit& u = s.ams[i];
        std::string kind = u.kind == AmsKind::Ams2Pro ? "2 Pro" : u.kind == AmsKind::AmsLite ? "lite" : u.kind == AmsKind::AmsHt ? "" : "AMS";
        unitNames[i] = amsUnitName(s, i) + (kind.empty() || shortNames ? "" : "  " + kind);
      } else {
        unitNames[i] = n ? "Ext" : "External spool";
      }
      unitMap[m++] = unitNames[i].c_str();
    }
    unitMap[m] = "";
    lv_buttonmatrix_set_map(filUnits, unitMap);
    if (two != unitTwoRows) {   // make room for the second row; slots get a little shorter
      unitTwoRows = two;
      int extra = two ? 40 : 0;
      lv_obj_set_height(filUnits, 44 + extra);
      lv_obj_align(filUnitInfo, LV_ALIGN_TOP_LEFT, 0, 52 + extra);
      lv_obj_set_height(filSlots, two ? 96 : 128);
      lv_obj_align(filSlots, LV_ALIGN_TOP_LEFT, 0, 76 + extra);
    }
    if (selUnit > n) selUnit = 0;
    lv_buttonmatrix_set_button_ctrl_all(filUnits, LV_BUTTONMATRIX_CTRL_CHECKABLE);
    lv_buttonmatrix_set_one_checked(filUnits, true);
    lv_buttonmatrix_set_button_ctrl(filUnits, selUnit, LV_BUTTONMATRIX_CTRL_CHECKED);
    filSig = 0;
  }
  const AmsUnit* cu = curUnit();
  lv_label_set_text(filUnitInfo, cu ? unitDetails(*cu).c_str() : "Spool holder on the back of the printer");

  uint32_t sig = 1 + selUnit * 131 + (selTray + 1) * 17 + s.ams.size() * 7 + (uint32_t)s.amsTrayNow +
                 (uint32_t)(s.amsTrayTarget + 2) * 977 + (stageIsBusy(s.stage) ? 50021 : 0) + (s.isPrinting() ? 70001 : 0);
  for (const AmsUnit& u : s.ams)
    for (const AmsTray& t : u.trays) {
      sig = sig * 31 + t.remainPct + (t.present ? 3 : 0);
      for (char ch : t.color) sig = sig * 31 + ch;
    }
  if (sig != filSig) {
    filSig = sig;
    rebuildSlots();
  }

  bool printing = s.isPrinting() && s.job() != JobState::Paused;   // paused (e.g. runout) = allowed
  int amsId = -1, slot = -1, target = -1;
  const AmsTray* t = nullptr;
  bool haveSel = selectedSlot(amsId, slot, target, t);
  if (haveSel && t->present) {
    const std::string& fname = !t->subBrands.empty() ? t->subBrands : t->type;
    lv_label_set_text_fmt(filInfo, "%s:  %s", selectedName().c_str(), fname.c_str());
    std::string extra = t->remainPct >= 0 ? std::to_string(t->remainPct) + "% left" : "remaining unknown (no RFID tag)";
    extra += "  •  loads at " + std::to_string(defaultNozzleTemp(t->type)) + "°C";
    if (s.amsTrayNow == target) extra += s.isPrinting() ? "  •  printing from this spool now" : "  •  in the toolhead now";
    lv_label_set_text(filInfo2, extra.c_str());
  } else if (haveSel) {
    lv_label_set_text(filInfo, target == 254 ? "External spool: not set" : (selectedName() + ": empty").c_str());
    lv_label_set_text(filInfo2, "Tap Edit to tell the printer what is loaded here.");
  } else {
    lv_label_set_text(filInfo, "Tap a slot to select it");
    lv_label_set_text(filInfo2, "");
  }
  setVisible(filLock, false);
  if (printing) lv_label_set_text(filInfo2, LV_SYMBOL_WARNING "  Load / unload is locked while printing. Pause first.");
  lv_obj_set_style_text_color(filInfo2, printing ? cAmber() : cMuted(), 0);
  setEnabled(btnLoad, online() && !printing && haveSel && (t->present || target == 254));
  setEnabled(btnUnload, online() && !printing && s.amsTrayNow != 255 && s.amsTrayNow >= 0);
  setEnabled(btnEdit, online() && haveSel);
  setEnabled(btnSync, online() && haveSel && amsId != 255 && !printing);
}

// ---------------------------------------------------------- files
lv_obj_t *fList, *fListBox, *fPath, *fUp, *fBusy, *fMsg;
lv_obj_t *fDetail, *fThumb, *fThumbPh, *fPlates, *fName, *fInfo, *fFils, *fObjs, *fPrint, *fDelete;
lv_obj_t *swAms, *swLevel, *swFlow, *swLapse;
std::string curDir = "/";
uint32_t listShown = 0, detailShown = 0;
bool detailOpen = false, detailWanted = false;
RemoteFile selFile;
int selPlateIdx = 0;
FileDetails det;
std::vector<SliceFilament> selFils;   // filaments of the selected plate
std::vector<SlotRef> selMap;           // parallel: AMS slot feeding each one

bool amsOn() { return swAms && lv_obj_has_state(swAms, LV_STATE_CHECKED) && !st().ams.empty(); }
size_t mapAmsUnits = 0;   // AMS units seen when the mapping was made

lv_obj_t* colorDot(lv_obj_t* parent, const std::string& hex, int size) {
  lv_obj_t* dot = lv_obj_create(parent);
  lv_obj_set_size(dot, size, size);
  lv_obj_set_style_radius(dot, size / 2, 0);
  lv_obj_set_style_border_width(dot, 1, 0);
  lv_obj_set_style_border_color(dot, cMuted(), 0);
  lv_obj_set_style_pad_all(dot, 0, 0);
  lv_obj_remove_flag(dot, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  std::string h = hex;
  if (!h.empty() && h[0] == '#') h.erase(0, 1);
  uint32_t rgb = h.size() >= 6 ? strtoul(h.substr(0, 6).c_str(), nullptr, 16) : 0x888888;
  lv_obj_set_style_bg_color(dot, lv_color_hex(rgb), 0);
  return dot;
}

lv_color_t issueColor(MapIssue i) {
  return i == MapIssue::None ? cGreen() : i == MapIssue::ColorDiffers ? cAmber() : cRed();
}

void renderMapChips();
void amsPicker(int filIdx);

// Small pill showing the slot: its label on the slot's own colour.
lv_obj_t* slotPill(lv_obj_t* parent, const AmsCandidate* c, const char* text) {
  lv_obj_t* pill = lv_obj_create(parent);
  lv_obj_set_size(pill, LV_SIZE_CONTENT, 26);
  lv_obj_set_style_radius(pill, 8, 0);
  lv_obj_set_style_pad_hor(pill, 8, 0);
  lv_obj_set_style_pad_ver(pill, 0, 0);
  lv_obj_remove_flag(pill, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_color_t bg = c && c->tray.present ? trayColor(c->tray) : cCard();
  lv_obj_set_style_bg_color(pill, bg, 0);
  lv_obj_set_style_border_width(pill, c && c->tray.present ? 0 : 1, 0);
  lv_obj_set_style_border_color(pill, cMuted(), 0);
  lv_color_t ink = c && c->tray.present && lv_color_brightness(bg) > 150 ? lv_color_hex(0x111111) : cText();
  lv_obj_t* l = label(pill, text, &lv_font_montserrat_14, ink);
  lv_obj_center(l);
  return pill;
}

// One chip per filament: [file colour  PLA 12g  ->  A2]
void renderMapChips() {
  if (!fFils) return;
  lv_obj_clean(fFils);
  auto cands = amsCandidates(st());
  for (size_t i = 0; i < selFils.size(); i++) {
    const SliceFilament& f = selFils[i];
    const SlotRef r = i < selMap.size() ? selMap[i] : SlotRef{};
    MapIssue issue = amsOn() ? checkMapping(f, r, cands) : MapIssue::None;
    lv_obj_t* chip = lv_button_create(fFils);
    lv_obj_set_size(chip, LV_SIZE_CONTENT, 36);
    lv_obj_set_style_bg_color(chip, cCard2(), 0);
    lv_obj_set_style_shadow_width(chip, 0, 0);
    lv_obj_set_style_radius(chip, 18, 0);
    lv_obj_set_style_pad_left(chip, 8, 0);
    lv_obj_set_style_pad_right(chip, 5, 0);
    lv_obj_set_style_pad_ver(chip, 0, 0);
    lv_obj_set_style_border_width(chip, issue == MapIssue::None ? 0 : 2, 0);
    lv_obj_set_style_border_color(chip, issueColor(issue), 0);
    lv_obj_set_flex_flow(chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(chip, 5, 0);
    colorDot(chip, f.color, 18);
    char b[40];
    snprintf(b, sizeof b, "%s %dg", f.type.c_str(), (int)lroundf(f.usedG));
    label(chip, b, &lv_font_montserrat_14, cText());
    label(chip, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, cMuted());
    if (!amsOn()) {
      slotPill(chip, nullptr, "Ext");
    } else {
      const AmsCandidate* c = findCandidate(cands, r);
      std::string txt = r.none() ? "?" : slotLabel(r, st());
      if (issue == MapIssue::TypeMismatch || issue == MapIssue::EmptySlot || issue == MapIssue::Unmapped)
        txt = std::string(LV_SYMBOL_WARNING " ") + txt;
      slotPill(chip, r.none() ? nullptr : c, txt.c_str());
    }
    int idx = (int)i;
    onClick(chip, [idx] {
      if (!amsOn()) {
        toast(st().ams.empty() ? "No AMS on this printer: external spool" : "Turn on Use AMS to pick slots", cBlue());
        return;
      }
      amsPicker(idx);
    });
  }
}

// Full-screen sheet: every AMS slot plus the external spool for one filament.
void amsPicker(int filIdx) {
  if (filIdx < 0 || filIdx >= (int)selFils.size()) return;
  const SliceFilament f = selFils[filIdx];
  auto cands = amsCandidates(st());
  lv_obj_t* s = lv_obj_create(lv_layer_top());
  lv_obj_set_size(s, 800, 480);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_60, 0);
  lv_obj_set_style_border_width(s, 0, 0);
  lv_obj_set_style_radius(s, 0, 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* c = card(s, 640, 440);
  lv_obj_center(c);
  fadeIn(c);

  lv_obj_t* head = box(c, 600, 40);
  lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(head, 10, 0);
  colorDot(head, f.color, 28);
  char t[80];
  snprintf(t, sizeof t, "Filament %d  •  %s  •  %d g", f.id, f.type.c_str(), (int)lroundf(f.usedG));
  label(head, t, &lv_font_montserrat_20, cText());
  lv_obj_t* hint = label(c, "Pick the slot that feeds this filament", &lv_font_montserrat_14, cMuted());
  lv_obj_align(hint, LV_ALIGN_TOP_LEFT, 0, 42);

  lv_obj_t* grid = box(c, 612, 286);
  lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, 66);
  lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(grid, LV_DIR_VER);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(grid, 8, 0);

  SlotRef cur = selMap[filIdx];
  lv_obj_t* row = nullptr;
  int lastUnit = -2;
  for (const AmsCandidate& x : cands) {
    if (x.ref.ams != lastUnit) {
      lastUnit = x.ref.ams;
      row = box(grid, 600, 86);
      lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_pad_gap(row, 8, 0);
      std::string name = x.ref.external() ? "External" : x.ref.ams >= 128 ? "AMS HT" : "AMS " + x.label.substr(0, 1);
      lv_obj_t* n = label(row, name.c_str(), &lv_font_montserrat_16, cMuted());
      lv_obj_set_width(n, 92);
    }
    MapIssue issue = checkMapping(f, x.ref, cands);
    bool sel = x.ref == cur;
    lv_obj_t* tile = slotChip(row, x.tray, 118, 80, false, sel);
    lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    lv_color_t tc = trayColor(x.tray);
    lv_color_t ink = x.tray.present && lv_color_brightness(tc) > 150 ? lv_color_hex(0x111111) : cText();
    lv_obj_t* lab = label(tile, x.label.c_str(), &lv_font_montserrat_14, x.tray.present ? ink : cMuted());
    lv_obj_align(lab, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    if (x.ref.external() && !x.tray.present) {
      lv_obj_t* q = lv_obj_get_child(tile, 0);
      lv_label_set_text(q, "Spool");
    }
    if (issue != MapIssue::None && issue != MapIssue::ColorDiffers) {
      lv_obj_t* w = label(tile, LV_SYMBOL_WARNING, &lv_font_montserrat_14, cRed());
      lv_obj_align(w, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
      lv_obj_set_style_opa(tile, LV_OPA_70, 0);
    } else if (issue == MapIssue::None) {
      lv_obj_t* ok = label(tile, LV_SYMBOL_OK, &lv_font_montserrat_14, cGreen());
      lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    }
    SlotRef ref = x.ref;
    bool empty = !x.tray.present && !x.ref.external();
    onClick(tile, [s, filIdx, ref, empty] {
      if (empty) {
        toast("That slot is empty", cRed());
        return;
      }
      if (filIdx < (int)selMap.size()) selMap[filIdx] = ref;
      lv_obj_delete_async(s);
      renderMapChips();
    });
  }

  lv_obj_t* autoBtn = button(c, LV_SYMBOL_REFRESH "  Auto map all", cCard2(), 220, 52);
  lv_obj_align(autoBtn, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(autoBtn, [s] {
    selMap = autoMapAms(selFils, amsCandidates(st()));
    lv_obj_delete_async(s);
    renderMapChips();
    toast("Matched by material and colour", cBlue());
  });
  lv_obj_t* close = button(c, "Close", cBlue(), 160, 52);
  lv_obj_align(close, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(close, [s] { lv_obj_delete_async(s); });
}
lv_image_dsc_t thumbDsc;
std::vector<uint8_t> thumbBuf;

void showThumb() {
  if (selPlateIdx < (int)det.thumbs.size() && det.thumbs[selPlateIdx].size() > 33) {
    lv_image_cache_drop(&thumbDsc);
    thumbBuf = det.thumbs[selPlateIdx];
    memset(&thumbDsc, 0, sizeof thumbDsc);
    thumbDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    thumbDsc.header.cf = LV_COLOR_FORMAT_RAW;
    const uint8_t* p = thumbBuf.data();
    thumbDsc.header.w = (uint32_t)p[16] << 24 | (uint32_t)p[17] << 16 | (uint32_t)p[18] << 8 | p[19];
    thumbDsc.header.h = (uint32_t)p[20] << 24 | (uint32_t)p[21] << 16 | (uint32_t)p[22] << 8 | p[23];
    thumbDsc.data = thumbBuf.data();
    thumbDsc.data_size = thumbBuf.size();
    lv_image_set_src(fThumb, &thumbDsc);
    uint32_t big = thumbDsc.header.w > thumbDsc.header.h ? thumbDsc.header.w : thumbDsc.header.h;
    lv_image_set_scale(fThumb, big ? 256 * 200 / big : 256);
    setVisible(fThumb, true);
    setVisible(fThumbPh, false);
  } else {
    setVisible(fThumb, false);
    setVisible(fThumbPh, true);
  }
}

void showPlate(int idx) {
  selPlateIdx = idx;
  for (uint32_t i = 0; i < lv_obj_get_child_count(fPlates); i++)
    lv_obj_set_style_bg_color(lv_obj_get_child(fPlates, i), (int)i == idx ? cBlue() : cCard2(), 0);
  showThumb();
  int plate = idx < (int)det.plates.size() ? det.plates[idx] : 1;
  const SlicePlate* sp = nullptr;
  for (const SlicePlate& p : det.slice)
    if (p.index == plate) sp = &p;
  std::string info = fmtSize(det.size);
  if (sp) {
    info = fmtDuration(sp->predictionSec / 60) + "  •  " + std::to_string((int)lroundf(sp->weightG)) + " g  •  " + info;
  }
  lv_label_set_text(fInfo, info.c_str());
  lv_obj_clean(fFils);
  selFils = sp ? sp->filaments : std::vector<SliceFilament>{};
  selMap = autoMapAms(selFils, amsCandidates(st()));
  mapAmsUnits = st().ams.size();
  renderMapChips();
  if (sp) {
    lv_label_set_text_fmt(fObjs, "%d object%s on this plate", (int)sp->objects.size(), sp->objects.size() == 1 ? "" : "s");
  } else {
    lv_label_set_text(fObjs, det.ok ? "No slicing details in this file" : "");
  }
}

void openDetail(const RemoteFile& f) {
  selFile = f;
  detailOpen = true;
  detailWanted = true;
  setVisible(fList, false);
  setVisible(fDetail, true);
  lv_label_set_text(fName, f.name.c_str());
  lv_label_set_text(fInfo, "Reading file...");
  lv_obj_clean(fFils);
  lv_obj_clean(fPlates);
  lv_label_set_text(fObjs, "");
  setVisible(fThumb, false);
  setVisible(fThumbPh, true);
  files().requestDetails(ftpJoin(curDir, f.name), f.size);
}

void closeDetail() {
  detailOpen = false;
  setVisible(fDetail, false);
  setVisible(fList, true);
}

void openDir(const std::string& dir) {
  curDir = dir.empty() ? "/" : dir;
  lv_label_set_text(fPath, curDir.c_str());
  files().requestList(curDir);
}

lv_obj_t* optSwitch(lv_obj_t* parent, const char* name, bool on) {
  lv_obj_t* row = box(parent, 186, 40);
  lv_obj_t* n = label(row, name, &lv_font_montserrat_14, cText());
  lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* sw = lv_switch_create(row);
  lv_obj_set_size(sw, 56, 30);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  return sw;
}

// Owned PNG + descriptor for one grid picture (freed with the card).
struct GridPic {
  std::vector<uint8_t> png;
  lv_image_dsc_t dsc;
};
struct GridItem {
  std::string path;
  lv_obj_t *img, *ph, *meta, *dots;
  bool filled = false;
};
std::vector<GridItem> gridItems;
bool gridView = true;
uint32_t thumbsShown = 0;
FileListing lastListing;

void setPng(lv_obj_t* img, const std::vector<uint8_t>& png, int box) {
  if (png.size() < 33) return;
  GridPic* gp = new GridPic();
  gp->png = png;
  memset(&gp->dsc, 0, sizeof gp->dsc);
  gp->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  gp->dsc.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
  const uint8_t* p = gp->png.data();
  gp->dsc.header.w = (uint32_t)p[16] << 24 | (uint32_t)p[17] << 16 | (uint32_t)p[18] << 8 | p[19];
  gp->dsc.header.h = (uint32_t)p[20] << 24 | (uint32_t)p[21] << 16 | (uint32_t)p[22] << 8 | p[23];
  gp->dsc.data = gp->png.data();
  gp->dsc.data_size = gp->png.size();
  lv_image_set_src(img, &gp->dsc);
  uint32_t big = gp->dsc.header.w > gp->dsc.header.h ? gp->dsc.header.w : gp->dsc.header.h;
  lv_image_set_scale(img, big ? 256 * box / big : 256);
  onEvent(img, LV_EVENT_DELETE, [gp](lv_event_t*) {
    lv_image_cache_drop(&gp->dsc);
    delete gp;
  });
}

std::string thumbMeta(const FileThumb& t, const RemoteFile& f) {
  std::string m;
  if (t.predictionSec > 0) m = fmtDuration(t.predictionSec / 60);
  if (t.weightG > 0) m += (m.empty() ? "" : "  •  ") + std::to_string((int)lroundf(t.weightG)) + " g";
  if (t.plates > 1) m += "  •  " + std::to_string(t.plates) + " plates";
  if (m.empty()) m = fmtSize(f.size);
  return m;
}

void fillGrid() {
  for (GridItem& g : gridItems) {
    if (g.filled) continue;
    FileThumb t;
    if (!files().thumb(g.path, t)) continue;
    g.filled = true;
    if (!t.png.empty()) {
      setPng(g.img, t.png, 112);
      setVisible(g.img, true);
      setVisible(g.ph, false);
      fadeIn(g.img, 250);
    } else {
      lv_obj_clean(g.ph);   // no picture (plain G-code): file icon instead of the spinner
      lv_obj_t* ic = label(g.ph, LV_SYMBOL_FILE, &lv_font_montserrat_40, cBlue());
      lv_obj_center(ic);
    }
    RemoteFile f;
    f.size = 0;
    for (const RemoteFile& r : lastListing.files)
      if (ftpJoin(curDir, r.name) == g.path) f = r;
    lv_label_set_text(g.meta, thumbMeta(t, f).c_str());
    for (const std::string& c : t.colors) {
      lv_obj_t* d = lv_obj_create(g.dots);
      lv_obj_set_size(d, 14, 14);
      lv_obj_set_style_radius(d, 7, 0);
      lv_obj_set_style_border_width(d, 1, 0);
      lv_obj_set_style_border_color(d, cMuted(), 0);
      std::string h = c.size() && c[0] == '#' ? c.substr(1) : c;
      lv_obj_set_style_bg_color(d, lv_color_hex(h.size() >= 6 ? strtoul(h.substr(0, 6).c_str(), nullptr, 16) : 0x888888), 0);
      lv_obj_remove_flag(d, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    }
  }
}

void renderList(const FileListing& l) {
  lastListing = l;
  lv_obj_clean(fListBox);
  gridItems.clear();
  lv_label_set_text(fPath, l.dir.empty() ? curDir.c_str() : l.dir.c_str());
  setEnabled(fUp, curDir != "/");
  if (!l.ok) {
    lv_label_set_text(fMsg, (std::string(LV_SYMBOL_WARNING "  ") + (l.error.empty() ? "Cannot read storage" : l.error)).c_str());
    setVisible(fMsg, true);
    return;
  }
  setVisible(fMsg, l.files.empty());
  lv_label_set_text(fMsg, "No printable files here (.3mf / .gcode)");
  lv_obj_set_flex_flow(fListBox, gridView ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(fListBox, 10, 0);
  lv_obj_set_style_pad_column(fListBox, 10, 0);
  std::vector<std::pair<std::string, uint64_t>> want;
  const int cw = (kContentW - 28 - 20) / 3;
  for (const RemoteFile& f : l.files) {
    RemoteFile copy = f;
    std::string path = ftpJoin(curDir, f.name);
    lv_obj_t* row = lv_button_create(fListBox);
    lv_obj_set_style_bg_color(row, cCard2(), 0);
    lv_obj_set_style_radius(row, 12, 0);
    lv_obj_set_style_shadow_width(row, 0, 0);
    onClick(row, [copy] {
      if (copy.isDir) openDir(ftpJoin(curDir, copy.name));
      else openDetail(copy);
    });
    if (!gridView) {
      lv_obj_set_size(row, kContentW - 28, 56);
      lv_obj_t* ic = label(row, f.isDir ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE, &lv_font_montserrat_20, f.isDir ? cAmber() : cBlue());
      lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
      lv_obj_t* n = label(row, f.name.c_str(), &lv_font_montserrat_16, cText());
      lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
      lv_obj_set_width(n, 380);
      lv_obj_align(n, LV_ALIGN_LEFT_MID, 36, 0);
      lv_obj_t* m = label(row, f.isDir ? f.date.c_str() : (fmtSize(f.size) + "   " + f.date).c_str(), &lv_font_montserrat_14, cMuted());
      lv_obj_align(m, LV_ALIGN_RIGHT_MID, 0, 0);
      continue;
    }
    // ---- grid card: picture, name, time/weight, filament colours
    lv_obj_set_size(row, cw, f.isDir ? 70 : 200);
    lv_obj_set_style_pad_all(row, 8, 0);
    if (f.isDir) {
      lv_obj_t* ic = label(row, LV_SYMBOL_DIRECTORY, &lv_font_montserrat_28, cAmber());
      lv_obj_align(ic, LV_ALIGN_LEFT_MID, 4, 0);
      lv_obj_t* n = label(row, f.name.c_str(), &lv_font_montserrat_16, cText());
      lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
      lv_obj_set_width(n, cw - 70);
      lv_obj_align(n, LV_ALIGN_LEFT_MID, 46, 0);
      continue;
    }
    lv_obj_t* pic = lv_obj_create(row);
    lv_obj_set_size(pic, cw - 16, 118);
    lv_obj_set_style_bg_color(pic, cCard(), 0);
    lv_obj_set_style_border_width(pic, 0, 0);
    lv_obj_set_style_radius(pic, 8, 0);
    lv_obj_set_style_pad_all(pic, 0, 0);
    lv_obj_remove_flag(pic, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_t* ph = box(pic, cw - 16, 118);
    lv_obj_t* sp = lv_spinner_create(ph);
    lv_obj_set_size(sp, 30, 30);
    lv_obj_center(sp);
    lv_obj_t* img = lv_image_create(pic);
    lv_obj_set_size(img, cw - 16, 118);
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CENTER);
    setVisible(img, false);
    lv_obj_t* n = label(row, f.name.c_str(), &lv_font_montserrat_16, cText());
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_width(n, cw - 16);
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 124);
    lv_obj_t* meta = label(row, f.date.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_align(meta, LV_ALIGN_TOP_LEFT, 0, 146);
    lv_obj_t* dots = box(row, cw - 16, 16);
    lv_obj_align(dots, LV_ALIGN_TOP_LEFT, 0, 168);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(dots, 4, 0);
    gridItems.push_back({path, img, ph, meta, dots, false});
    want.push_back({path, f.size});
  }
  if (!want.empty()) files().requestThumbs(want);
  thumbsShown = 0;
  fillGrid();
}

void buildFiles(lv_obj_t* sec) {
  listShown = detailShown = 0;
  detailOpen = false;
  // ---- list view
  fList = card(sec, kContentW, kContentH - 60);
  fUp = button(fList, LV_SYMBOL_UP, cCard2(), 52, 44);
  onClick(fUp, [] {
    if (curDir == "/") return;
    std::string d = curDir.substr(0, curDir.find_last_of('/'));
    openDir(d.empty() ? "/" : d);
  });
  fPath = label(fList, "/", &lv_font_montserrat_16, cText());
  lv_obj_align(fPath, LV_ALIGN_TOP_LEFT, 64, 12);
  lv_obj_t* refresh = button(fList, LV_SYMBOL_REFRESH, cCard2(), 52, 44);
  lv_obj_align(refresh, LV_ALIGN_TOP_RIGHT, 0, 0);
  onClick(refresh, [] { openDir(curDir); });
  lv_obj_t* viewBtn = button(fList, LV_SYMBOL_LIST, cCard2(), 52, 44);
  lv_obj_align(viewBtn, LV_ALIGN_TOP_RIGHT, -60, 0);
  onClick(viewBtn, [] {
    gridView = !gridView;
    renderList(files().listing());
  });
  fBusy = lv_spinner_create(fList);
  lv_obj_set_size(fBusy, 32, 32);
  lv_obj_align(fBusy, LV_ALIGN_TOP_RIGHT, -124, 6);
  fListBox = box(fList, kContentW - 28, kContentH - 60 - 28 - 56);
  lv_obj_align(fListBox, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_add_flag(fListBox, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(fListBox, LV_DIR_VER);
  lv_obj_set_flex_flow(fListBox, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(fListBox, 6, 0);
  fMsg = label(fList, "", &lv_font_montserrat_16, cMuted());
  lv_obj_set_width(fMsg, kContentW - 60);
  lv_label_set_long_mode(fMsg, LV_LABEL_LONG_WRAP);
  lv_obj_align(fMsg, LV_ALIGN_CENTER, 0, 20);

  // ---- detail view
  fDetail = card(sec, kContentW, kContentH - 60);
  lv_obj_t* th = lv_obj_create(fDetail);
  lv_obj_set_size(th, 200, 200);
  lv_obj_set_style_bg_color(th, cCard2(), 0);
  lv_obj_set_style_border_width(th, 0, 0);
  lv_obj_set_style_radius(th, 12, 0);
  lv_obj_set_style_pad_all(th, 0, 0);
  lv_obj_set_style_clip_corner(th, true, 0);
  lv_obj_remove_flag(th, LV_OBJ_FLAG_SCROLLABLE);
  fThumb = lv_image_create(th);
  lv_obj_set_size(fThumb, 200, 200);
  lv_image_set_inner_align(fThumb, LV_IMAGE_ALIGN_CENTER);
  fThumbPh = lv_spinner_create(th);
  lv_obj_set_size(fThumbPh, 48, 48);
  lv_obj_center(fThumbPh);
  fPlates = box(fDetail, 200, 44);
  lv_obj_align(fPlates, LV_ALIGN_TOP_LEFT, 0, 210);
  lv_obj_set_flex_flow(fPlates, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(fPlates, 6, 0);
  lv_obj_t* back = button(fDetail, LV_SYMBOL_LEFT "  Files", cCard2(), 200, 52);
  lv_obj_align(back, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  onClick(back, [] { closeDetail(); });

  const int rx = 216, rw = kContentW - 28 - rx;
  fName = label(fDetail, "", &lv_font_montserrat_20, cText());
  lv_label_set_long_mode(fName, LV_LABEL_LONG_DOT);
  lv_obj_set_width(fName, rw);
  lv_obj_align(fName, LV_ALIGN_TOP_LEFT, rx, 0);
  fInfo = label(fDetail, "", &lv_font_montserrat_16, cMuted());
  lv_obj_align(fInfo, LV_ALIGN_TOP_LEFT, rx, 30);
  fFils = box(fDetail, rw, 40);
  lv_obj_align(fFils, LV_ALIGN_TOP_LEFT, rx, 56);
  lv_obj_add_flag(fFils, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(fFils, LV_DIR_HOR);
  lv_obj_set_scrollbar_mode(fFils, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_flex_flow(fFils, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(fFils, 6, 0);
  fObjs = label(fDetail, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(fObjs, LV_ALIGN_TOP_LEFT, rx, 100);
  lv_obj_t* opts = box(fDetail, rw, 88);
  lv_obj_align(opts, LV_ALIGN_TOP_LEFT, rx, 126);
  lv_obj_set_flex_flow(opts, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_column(opts, 16, 0);
  lv_obj_set_style_pad_row(opts, 6, 0);
  swAms = optSwitch(opts, "Use AMS", true);
  onEvent(swAms, LV_EVENT_VALUE_CHANGED, [](lv_event_t*) { renderMapChips(); });
  swLevel = optSwitch(opts, "Bed leveling", true);
  swFlow = optSwitch(opts, "Flow calibration", false);
  swLapse = optSwitch(opts, "Timelapse", false);
  fDelete = button(fDetail, LV_SYMBOL_TRASH, cCard2(), 64, 60, &lv_font_montserrat_20);
  lv_obj_align(fDelete, LV_ALIGN_BOTTOM_LEFT, rx, 0);
  fPrint = button(fDetail, LV_SYMBOL_PLAY "  Print", cGreen(), rw - 76, 60, &lv_font_montserrat_20);
  lv_obj_align(fPrint, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(fDelete, [] {
    std::string msg = "Delete " + selFile.name + " from the printer storage?";
    confirm("Delete file?", msg.c_str(), "Delete", cRed(), [] {
      files().requestDelete(ftpJoin(curDir, selFile.name));
      closeDetail();
      toast("File deleted", cBlue());
    });
  });
  onClick(fPrint, [] {
    int plate = selPlateIdx < (int)det.plates.size() ? det.plates[selPlateIdx] : 1;
    std::string path = ftpJoin(curDir, selFile.name);
    bool ams = amsOn() && !st().ams.empty();
    // Check the AMS mapping first: a missing or empty slot blocks the print.
    int warnColor = 0, warnType = 0;
    if (ams) {
      auto cands = amsCandidates(st());
      for (size_t i = 0; i < selFils.size(); i++) {
        MapIssue m = checkMapping(selFils[i], i < selMap.size() ? selMap[i] : SlotRef{}, cands);
        if (m == MapIssue::Unmapped || m == MapIssue::EmptySlot) {
          char b[64];
          snprintf(b, sizeof b, "Pick an AMS slot for filament %d", selFils[i].id);
          toast(b, cRed());
          amsPicker((int)i);
          return;
        }
        if (m == MapIssue::TypeMismatch) warnType++;
        if (m == MapIssue::ColorDiffers) warnColor++;
      }
    }
    std::string msg = "Print plate " + std::to_string(plate) + " of " + selFile.name + " on " +
                      printers().active().cfg.name + "? Make sure the build plate is clear.";
    if (ams && !selFils.empty()) {
      msg += "\n\nAMS:";
      for (size_t i = 0; i < selFils.size() && i < selMap.size(); i++)
        msg += std::string(i ? ",  " : " ") + selFils[i].type + " " LV_SYMBOL_RIGHT " " + slotLabel(selMap[i], st());
    } else if (!selFils.empty()) {
      msg += "\n\nPrints from the external spool.";
    }
    if (warnType) msg += "\n" LV_SYMBOL_WARNING " " + std::to_string(warnType) + " slot(s) hold a different material.";
    if (warnColor) msg += "\n" + std::to_string(warnColor) + " slot(s) have a different colour.";
    WireMapping wire = toWireMapping(selFils, selMap);
    confirm("Start print?", msg.c_str(), "Print", warnType ? cAmber() : cGreen(), [path, plate, ams, wire] {
      if (send(activePrinter().cmd().startFileMapped(path, plate, ams, lv_obj_has_state(swLevel, LV_STATE_CHECKED),
                                                     lv_obj_has_state(swFlow, LV_STATE_CHECKED),
                                                     lv_obj_has_state(swLapse, LV_STATE_CHECKED), false, wire),
               "Print sent")) {
        closeDetail();
        goTo(Page::Home);
      }
    });
  });
  setVisible(fDetail, false);
}

void refreshFiles() {
  static int askedIdx = -1;
  int curIdx = printers().hasAny() ? printers().activeIndex() : -1;
  if (curIdx >= 0 && (askedIdx != curIdx || files().listing().version == 0)) {
    static uint32_t lastAskMs = 0;
    if (askedIdx != curIdx || millis() - lastAskMs > 3000) {
      askedIdx = curIdx;
      lastAskMs = millis();
      curDir = "/";
      openDir(curDir);
    }
  }
  FileListing l = files().listing();
  setVisible(fBusy, l.busy);
  uint32_t tv = files().thumbsVersion();
  if (tv != thumbsShown) {
    thumbsShown = tv;
    fillGrid();
  }
  if (l.version != listShown) {
    listShown = l.version;
    renderList(l);
  }
  if (detailOpen) {
    FileDetails d = files().details();
    if (d.version != detailShown && !d.busy && d.path == ftpJoin(curDir, selFile.name)) {
      detailShown = d.version;
      det = d;
      lv_obj_clean(fPlates);
      if (!d.ok) {
        lv_label_set_text(fInfo, (std::string(LV_SYMBOL_WARNING "  ") + d.error).c_str());
        setVisible(fThumbPh, false);
      } else {
        for (size_t i = 0; i < d.plates.size() && i < 6; i++) {
          lv_obj_t* b = button(fPlates, std::to_string(d.plates[i]).c_str(), cCard2(), 34, 40, &lv_font_montserrat_16);
          int idx = (int)i;
          onClick(b, [idx] { showPlate(idx); });
        }
        showPlate(0);
      }
    }
    if (st().ams.size() != mapAmsUnits) {  // AMS report arrived or a unit was added
      mapAmsUnits = st().ams.size();
      selMap = autoMapAms(selFils, amsCandidates(st()));
      renderMapChips();
    }
    bool printing = st().isPrinting();
    setEnabled(fPrint, online() && !printing && det.ok && detailShown);
    setEnabled(fDelete, !printing);
  }
}

int section = 0;  // 0 files, 1 temperature, 2 filament
lv_obj_t* prepSeg;
void showPrepSection() {
  setVisible(secFiles, section == 0);
  setVisible(secTemp, section == 1);
  setVisible(secFil, section == 2);
}
}  // namespace

void prepareBuild(lv_obj_t* page) {
  static const char* map[] = {LV_SYMBOL_SD_CARD "  Files", LV_SYMBOL_CHARGE "  Temperature", LV_SYMBOL_SHUFFLE "  Filament", ""};
  lv_obj_t* seg = segmented(page, map, kContentW);
  prepSeg = seg;
  filSig = 0;
  secTemp = box(page, kContentW, kContentH - 60);
  secFil = box(page, kContentW, kContentH - 60);
  secFiles = box(page, kContentW, kContentH - 60);
  for (lv_obj_t* s : {secTemp, secFil, secFiles}) lv_obj_align(s, LV_ALIGN_TOP_LEFT, 0, 60);
  buildTemp(secTemp);
  buildFilament(secFil);
  buildFiles(secFiles);
  lv_buttonmatrix_set_button_ctrl(seg, section, LV_BUTTONMATRIX_CTRL_CHECKED);
  showPrepSection();
  onEvent(seg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    section = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    showPrepSection();
    if (section == 0 && files().listing().version == 0) openDir(curDir);
    prepareRefresh();
  });
}

void openFiles() {
  section = 0;
  lv_buttonmatrix_set_button_ctrl(prepSeg, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
  showPrepSection();
  goTo(Page::Prepare);
  if (files().listing().version == 0 || !files().listing().ok) openDir(curDir);
}

// Opens one file's detail by its full path (history "Reprint").
void openFilePath(const std::string& path) {
  size_t k = path.find_last_of('/');
  std::string dir = k == std::string::npos || k == 0 ? "/" : path.substr(0, k);
  RemoteFile f;
  f.name = k == std::string::npos ? path : path.substr(k + 1);
  f.size = 0;
  FileThumb t;
  openFiles();
  curDir = dir;
  lv_label_set_text(fPath, curDir.c_str());
  files().requestList(curDir);
  openDetail(f);
}

int tempStep() { return gTempStep; }

void editHeater(int which) {
  const Profile& p = *prof;
  const PrinterState& s = st();
  if (which == 2 && !p.chamberHeat) return;
  static const std::vector<int> nozzleP = {0, 170, 200, 220, 250, 260, 280, 300};
  static const std::vector<int> bedP = {0, 35, 45, 55, 60, 70, 80, 100, 110};
  static const std::vector<int> chamberP = {0, 35, 45, 55, 60, 65};
  float cur = which == 0 ? s.nozzleTarget : which == 1 ? s.bedTarget : NAN;
  int now = std::isnan(cur) ? 0 : (int)lroundf(cur);
  const char* title = which == 0 ? "Nozzle target" : which == 1 ? "Bed target" : "Chamber target";
  int minV = which == 0 ? 150 : 25, maxV = which == 0 ? p.maxNozzleC : which == 1 ? p.maxBedC : 65;
  numpadDialog(title, "°C", now, minV, maxV, which == 0 ? nozzleP : which == 1 ? bedP : chamberP, [which](int v) {
    Commands& c = activePrinter().cmd();
    std::string cmd = which == 0 ? c.nozzleTemp(v) : which == 1 ? c.bedTemp(v) : c.chamberTemp(v);
    char b[48];
    snprintf(b, sizeof b, v ? "%s set to %d°C" : "%s off", which == 0 ? "Nozzle" : which == 1 ? "Bed" : "Chamber", v);
    send(cmd, b);
  });
}

void openFilament() {
  section = 2;
  lv_buttonmatrix_set_button_ctrl(prepSeg, 2, LV_BUTTONMATRIX_CTRL_CHECKED);
  showPrepSection();
  goTo(Page::Prepare);
}

void prepareRefresh() {
  if (section == 0) refreshFiles();
  else if (section == 1) refreshTemp();
  else refreshFilament();
}

}  // namespace ui
