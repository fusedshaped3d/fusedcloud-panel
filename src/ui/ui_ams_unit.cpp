// AMS unit pop-up: model, humidity, temperature, slots, and the dryer for
// AMS 2 Pro / AMS HT (start with a material preset, adjust temp/hours, stop).
#include <cmath>
#include <cstdio>

#include "ams_info.h"
#include "filament_presets.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
struct UnitState {
  int unitId = -1;
  int tempC = 55, hours = 8;
  bool rotate = true;
  std::string material = "PLA";
  lv_obj_t *root = nullptr, *state = nullptr, *tempLbl = nullptr, *hoursLbl = nullptr, *startBtn = nullptr,
           *stopBtn = nullptr, *hum = nullptr, *heat = nullptr, *matRow = nullptr;
  lv_timer_t* timer = nullptr;
} U;

const AmsUnit* unitNow(int& index) {
  const PrinterState& s = st();
  for (size_t i = 0; i < s.ams.size(); i++)
    if (s.ams[i].id == U.unitId) { index = (int)i; return &s.ams[i]; }
  return nullptr;
}

void closeUnit() {
  if (U.timer) {
    lv_timer_delete(U.timer);
    U.timer = nullptr;
  }
  if (!U.root) return;
  lv_obj_t* o = U.root;
  U.root = nullptr;
  lv_obj_delete_async(o);
}

void refreshUnit(lv_timer_t*) {
  if (!U.root) return;
  int idx = 0;
  const AmsUnit* u = unitNow(idx);
  if (!u) {   // unplugged while open
    closeUnit();
    toast("That AMS was disconnected", cAmber());
    return;
  }
  AmsCaps caps = amsCaps(u->kind);
  std::string h = u->humidityPct >= 0 ? std::to_string(u->humidityPct) + "% RH"
                  : u->humidity >= 0  ? "Humidity " + std::to_string(u->humidity) + "/5"
                                      : "No humidity sensor";
  if (!std::isnan(u->temp)) {
    char b[24];
    snprintf(b, sizeof b, "   •   %.0f°C inside", u->temp);
    h += b;
  }
  lv_label_set_text(U.hum, h.c_str());
  if (!U.state) return;
  bool drying = u->dryRemainMin > 0;
  if (drying) {
    std::string t = LV_SYMBOL_CHARGE "  Drying";
    if (u->dryTargetC > 0) t += " at " + std::to_string(u->dryTargetC) + "°C";
    t += "  •  " + fmtDuration(u->dryRemainMin) + " left";
    lv_label_set_text(U.state, t.c_str());
    lv_obj_set_style_text_color(U.state, cAmber(), 0);
  } else {
    lv_label_set_text(U.state, "Dryer idle");
    lv_obj_set_style_text_color(U.state, cMuted(), 0);
  }
  pulse(U.heat, drying, 1400);
  lv_obj_set_style_bg_opa(U.heat, drying ? LV_OPA_COVER : LV_OPA_20, 0);
  if (U.tempC > caps.maxDryC) U.tempC = caps.maxDryC;
  lv_label_set_text_fmt(U.tempLbl, "%d°C", U.tempC);
  lv_label_set_text_fmt(U.hoursLbl, "%d h", U.hours);
  setEnabled(U.startBtn, online());
  setEnabled(U.stopBtn, online() && drying);
  lv_label_set_text(lv_obj_get_child(U.startBtn, 0), drying ? LV_SYMBOL_REFRESH "  Update" : LV_SYMBOL_CHARGE "  Start drying");
}

lv_obj_t* stepper(lv_obj_t* parent, const char* name, lv_obj_t** value, std::function<void(int)> step) {
  lv_obj_t* r = box(parent, 260, 56);
  lv_obj_t* n = label(r, name, &lv_font_montserrat_14, cMuted());
  lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* m = button(r, LV_SYMBOL_MINUS, cCard2(), 52, 48);
  lv_obj_align(m, LV_ALIGN_LEFT_MID, 90, 0);
  *value = label(r, "", &lv_font_montserrat_20, cText());
  lv_obj_align(*value, LV_ALIGN_LEFT_MID, 150, 0);
  lv_obj_t* p = button(r, LV_SYMBOL_PLUS, cCard2(), 52, 48);
  lv_obj_align(p, LV_ALIGN_RIGHT_MID, 0, 0);
  onClick(m, [step] { step(-1); refreshUnit(nullptr); });
  onClick(p, [step] { step(1); refreshUnit(nullptr); });
  return r;
}
}  // namespace

void amsUnitDialog(int unitId) {
  closeUnit();
  U = UnitState();
  U.unitId = unitId;
  int idx = 0;
  const AmsUnit* u = unitNow(idx);
  if (!u) return;
  const PrinterState& s = st();
  AmsCaps caps = amsCaps(u->kind);
  // default material: what is in the unit
  for (int i = 0; i < caps.slots; i++)
    if (u->trays[i].present) { U.material = u->trays[i].type; break; }
  AmsDryPreset dp = amsDryingPreset(U.material, caps.maxDryC);
  U.tempC = dp.tempC;
  U.hours = dp.hours;

  U.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(U.root, 800, 480);
  lv_obj_set_style_bg_color(U.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(U.root, LV_OPA_70, 0);
  lv_obj_set_style_border_width(U.root, 0, 0);
  lv_obj_set_style_radius(U.root, 0, 0);
  lv_obj_remove_flag(U.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(U.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == U.root) {
      if (U.timer) lv_timer_delete(U.timer);
      U.timer = nullptr;
      U.root = nullptr;
    }
  });
  lv_obj_t* c = card(U.root, 760, caps.drying ? 452 : 290);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 180);

  std::string title = std::string(caps.name) + "  •  " + (u->id >= 128 ? "" : "AMS ") + amsUnitName(s, idx);
  label(c, title.c_str(), &lv_font_montserrat_20, cText());
  U.hum = label(c, "", &lv_font_montserrat_16, cMuted());
  lv_obj_align(U.hum, LV_ALIGN_TOP_LEFT, 0, 30);
  lv_obj_t* close = button(c, LV_SYMBOL_CLOSE, cCard2(), 52, 44);
  lv_obj_align(close, LV_ALIGN_TOP_RIGHT, 0, -4);
  onClick(close, [] { closeUnit(); });

  // slots: tap one to edit it
  lv_obj_t* slots = box(c, 736, 96);
  lv_obj_align(slots, LV_ALIGN_TOP_LEFT, 0, 60);
  lv_obj_set_flex_flow(slots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(slots, 10, 0);
  for (int i = 0; i < caps.slots; i++) {
    lv_obj_t* chip = slotChip(slots, u->trays[i], caps.slots == 1 ? 200 : 120, 90, s.amsTrayNow == trayIndex(u->id, i), false);
    lv_obj_add_flag(chip, LV_OBJ_FLAG_CLICKABLE);
    int amsId = u->id, slot = i;
    std::string name = amsUnitName(s, idx) + (caps.slots > 1 ? std::to_string(i + 1) : "");
    onClick(chip, [amsId, slot, name] {
      closeUnit();
      filamentEditDialog(amsId, slot, name);
    });
  }

  if (!caps.drying) {
    lv_obj_t* l = label(c, u->kind == AmsKind::AmsLite
                               ? "AMS lite has no dryer or humidity sensor. Keep spools sealed with desiccant\nwhen not printing, or dry them in a filament dryer."
                               : "This AMS has no dryer. Replace or recharge the desiccant when humidity\nrises; use Tools > Filament dryer (heated bed) for wet spools.",
                        &lv_font_montserrat_16, cMuted());
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 180);
  } else {
    lv_obj_t* dry = lv_obj_create(c);
    lv_obj_set_size(dry, 736, 268);
    lv_obj_align(dry, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(dry, cCard2(), 0);
    lv_obj_set_style_border_width(dry, 0, 0);
    lv_obj_set_style_radius(dry, 16, 0);
    lv_obj_remove_flag(dry, LV_OBJ_FLAG_SCROLLABLE);
    std::string dt = std::string("Dryer  (up to ") + std::to_string(caps.maxDryC) + "°C)";
    label(dry, dt.c_str(), &lv_font_montserrat_16, cText());
    U.heat = lv_obj_create(dry);
    lv_obj_remove_style_all(U.heat);
    lv_obj_set_size(U.heat, 180, 8);
    lv_obj_set_style_radius(U.heat, 4, 0);
    lv_obj_set_style_bg_color(U.heat, cAmber(), 0);
    lv_obj_align(U.heat, LV_ALIGN_TOP_RIGHT, 0, 8);
    U.state = label(dry, "", &lv_font_montserrat_16, cMuted());
    lv_obj_align(U.state, LV_ALIGN_TOP_LEFT, 0, 26);
    // material presets
    U.matRow = box(dry, 704, 48);
    lv_obj_align(U.matRow, LV_ALIGN_TOP_LEFT, 0, 56);
    lv_obj_set_flex_flow(U.matRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(U.matRow, 8, 0);
    static const char* mats[] = {"PLA", "PETG", "TPU", "ABS", "PA"};
    int maxC = caps.maxDryC;
    for (const char* m : mats) {
      AmsDryPreset p = amsDryingPreset(m, maxC);
      char b[32];
      snprintf(b, sizeof b, "%s %d°/%dh", m, p.tempC, p.hours);
      lv_obj_t* bt = button(U.matRow, b, cCard(), 130, 44, &lv_font_montserrat_14);
      std::string mm = m;
      onClick(bt, [mm, maxC] {
        AmsDryPreset q = amsDryingPreset(mm, maxC);
        U.material = mm;
        U.tempC = q.tempC;
        U.hours = q.hours;
        refreshUnit(nullptr);
      });
    }
    lv_obj_t* steps = box(dry, 704, 56);
    lv_obj_align(steps, LV_ALIGN_TOP_LEFT, 0, 112);
    lv_obj_t* st1 = stepper(steps, "Temperature", &U.tempLbl, [maxC](int d) {
      U.tempC += d * 5;
      if (U.tempC < 45) U.tempC = 45;
      if (U.tempC > maxC) U.tempC = maxC;
    });
    lv_obj_align(st1, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* st2 = stepper(steps, "Time", &U.hoursLbl, [](int d) {
      U.hours += d;
      if (U.hours < 1) U.hours = 1;
      if (U.hours > 24) U.hours = 24;
    });
    lv_obj_align(st2, LV_ALIGN_LEFT_MID, 290, 0);
    lv_obj_t* rot = lv_switch_create(steps);
    lv_obj_set_size(rot, 64, 36);
    lv_obj_align(rot, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_state(rot, LV_STATE_CHECKED);
    lv_obj_t* rl = label(steps, "Rotate", &lv_font_montserrat_14, cMuted());
    lv_obj_align(rl, LV_ALIGN_RIGHT_MID, -72, 0);
    onEvent(rot, LV_EVENT_VALUE_CHANGED, [rot](lv_event_t*) { U.rotate = lv_obj_has_state(rot, LV_STATE_CHECKED); });

    const Profile& prof = profileFor(printers().active().cfg.model.c_str());
    std::string m = printers().active().cfg.model;
    bool p1x1 = m == "P1P" || m == "P1S" || m == "X1C" || m == "X1E" || m == "A1" || m == "A1 mini";
    (void)prof;
    lv_obj_t* note = label(dry, p1x1 ? LV_SYMBOL_WARNING " Unload the filament from this unit first. Remote drying is reported to be\nignored by some P1/X1/A1 firmware - if nothing happens, start it on the printer."
                                     : "Unload the filament from this unit first. Spools rotate for even drying.",
                           &lv_font_montserrat_14, p1x1 ? cAmber() : cMuted());
    lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 0, -60);
    U.stopBtn = button(dry, LV_SYMBOL_STOP "  Stop", cRed(), 150, 52);
    lv_obj_align(U.stopBtn, LV_ALIGN_BOTTOM_RIGHT, -220, 0);
    onClick(U.stopBtn, [] {
      if (send(activePrinter().cmd().amsDrying(U.unitId, false, 0, 0, "", false))) toast("Stopping the dryer", cAmber());
    });
    U.startBtn = button(dry, LV_SYMBOL_CHARGE "  Start drying", cAmber(), 210, 52);
    lv_obj_align(U.startBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    onClick(U.startBtn, [] {
      int ui_ = 0;
      const AmsUnit* u = unitNow(ui_);
      if (u && u->dryRemainMin > 0) {   // already drying: just update the settings
        char b[80];
        snprintf(b, sizeof b, "Drying %s at %d°C for %d h", U.material.c_str(), U.tempC, U.hours);
        if (send(activePrinter().cmd().amsDrying(U.unitId, true, U.tempC, U.hours, U.material, U.rotate))) toast(b, cAmber());
        return;
      }
      int id = U.unitId, t = U.tempC, h = U.hours;
      std::string m = U.material;
      bool rot = U.rotate;
      closeUnit();
      dryingFlowAms(printers().activeIndex(), id, t, h, m, rot);   // step by step: unload, pull out, heat, dry
    });
  }
  U.timer = lv_timer_create(refreshUnit, 500, nullptr);
  refreshUnit(nullptr);
}

}  // namespace ui
