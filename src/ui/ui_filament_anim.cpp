// Filament load / unload screen (Bambu Studio device page + printer screen
// style): the filament path diagram on the left (every slot, the active route
// in the filament colour with moving flow, the toolhead heating), and the step
// checklist on the right, driven by the printer's live state via FilamentChange.
#include <cmath>
#include <cstdio>

#include "ams_info.h"
#include "platform.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
struct Anim {
  lv_obj_t *root = nullptr, *path = nullptr, *title = nullptr, *tempLbl = nullptr, *bar = nullptr, *closeBtn = nullptr,
           *helpBtn = nullptr, *subtitle = nullptr;
  lv_obj_t *rowIcon[5] = {}, *rowText[5] = {}, *rowSpin[5] = {};
  lv_timer_t* timer = nullptr;
  int printer = -1, nozzles = 1;
  bool doneAnnounced = false;
} A;

const AmsTray* trayAt(const PrinterState& s, int idx) {
  if (idx == 254) return &s.external;
  for (const AmsUnit& u : s.ams) {
    if (u.id >= 128 && idx == u.id) return &u.trays[0];
    if (u.id < 128 && idx >= 0 && idx < 128 && idx / 4 == u.id) return &u.trays[idx % 4];
  }
  return nullptr;
}

std::string slotName(const PrinterState& s, int idx) {
  if (idx == 254) return "external spool";
  for (size_t i = 0; i < s.ams.size(); i++) {
    const AmsUnit& u = s.ams[i];
    if (u.id >= 128 && idx == u.id) return amsUnitName(s, (int)i);
    if (u.id < 128 && idx >= 0 && idx < 128 && idx / 4 == u.id) return amsUnitName(s, (int)i) + std::to_string(idx % 4 + 1);
  }
  return "?";
}

void closeAnim() {
  if (A.timer) {
    lv_timer_delete(A.timer);
    A.timer = nullptr;
  }
  if (A.root) {
    lv_obj_t* o = A.root;
    A.root = nullptr;
    lv_obj_delete_async(o);
  }
}

// Step rows (Studio wording). Index -> which FilStep it belongs to.
const char* kRows[5] = {"Heat the nozzle", "Cut and pull back the old filament", "Push new filament into the extruder",
                        "Purge the old colour", "Check filament location"};
int rowFor(FilStep s) {
  switch (s) {
    case FilStep::Heating: return 0;
    case FilStep::Retracting: return 1;
    case FilStep::Feeding: return 2;
    case FilStep::Purging: return 3;
    case FilStep::Done: return 5;
    default: return -1;
  }
}

void tickAnim(lv_timer_t*) {
  if (!A.root || A.printer < 0 || A.printer >= printers().count()) return;
  PrinterSlot& slot = printers().slot(A.printer);
  const PrinterState& s = slot.link.state();
  FilamentChange& fc = slot.filChange;
  uint32_t now = uptimeSec();
  FilStep st = fc.update(s, now);
  bool unloading = fc.unloading();

  // diagram: route from the slot being loaded (or unloaded), flow direction by step
  // scene: while heating / cutting the OLD filament is in the tube; then the new one feeds in
  int from = fc.from() == 255 ? -1 : fc.from();
  int route = unloading ? from
                        : ((st == FilStep::Heating || st == FilStep::Retracting) && from >= 0 ? from : fc.target());
  filamentSceneSet(A.path, s, route, st, unloading || (route == from && from >= 0 && st == FilStep::Retracting), fc.stepProgress(now), from);

  // checklist
  int cur = rowFor(st);
  for (int i = 0; i < 5; i++) {
    bool skip = (unloading && (i == 2 || i == 3)) || (!unloading && i == 1 && fc.from() == 255);
    bool done = st == FilStep::Done || (cur >= 0 && i < cur);
    bool active = i == cur && st != FilStep::Done && st != FilStep::Failed;
    lv_label_set_text(A.rowIcon[i], skip ? LV_SYMBOL_MINUS : done ? LV_SYMBOL_OK : active ? "" : LV_SYMBOL_BULLET);
    lv_obj_set_style_text_color(A.rowIcon[i], done && !skip ? cGreen() : cMuted(), 0);
    setVisible(A.rowSpin[i], active);
    lv_obj_set_style_text_color(A.rowText[i], skip ? lv_color_hex(0x4b525c) : active ? cText() : done ? cText() : cMuted(), 0);
  }
  float t = std::isnan(s.nozzle) ? 25 : s.nozzle;
  char b[64];
  snprintf(b, sizeof b, "Nozzle %d°C / %d°C", (int)lroundf(t), std::isnan(s.nozzleTarget) ? 0 : (int)s.nozzleTarget);
  lv_label_set_text(A.tempLbl, b);
  lv_obj_set_style_text_color(A.tempLbl, tempColor(t), 0);
  int steps = unloading ? 2 : (fc.from() == 255 ? 3 : 4);
  int doneSteps = st == FilStep::Done ? steps : 0;
  if (st != FilStep::Done)
    for (int i = 0; i < 5 && i < cur; i++)
      if (!((unloading && (i == 2 || i == 3)) || (!unloading && i == 1 && fc.from() == 255))) doneSteps++;
  lv_bar_set_value(A.bar, (int)((doneSteps + (st == FilStep::Done ? 0 : fc.stepProgress(now))) * 100 / steps), LV_ANIM_ON);

  if (st == FilStep::Done && !A.doneAnnounced) {
    A.doneAnnounced = true;
    lv_label_set_text(A.title, unloading ? LV_SYMBOL_OK "  Filament unloaded" : LV_SYMBOL_OK "  Filament loaded");
    lv_obj_set_style_text_color(A.title, cGreen(), 0);
    lv_label_set_text(lv_obj_get_child(A.closeBtn, 0), "OK");
    lv_obj_set_style_bg_color(A.closeBtn, cGreen(), 0);
    fc.cancel();
  }
  if (st == FilStep::Failed) {
    lv_label_set_text(A.title, LV_SYMBOL_WARNING "  Filament change needs attention");
    lv_obj_set_style_text_color(A.title, cRed(), 0);
    setVisible(A.helpBtn, true);
  }
}
}  // namespace

// target: ams*4+slot / HT id / 254 external; 255 = unload
void filamentAnimOpen(int printerIndex, int target, int tempC) {
  if (printerIndex < 0 || printerIndex >= printers().count()) return;
  closeAnim();
  PrinterSlot& slot = printers().slot(printerIndex);
  const PrinterState& s = slot.link.state();
  int from = s.amsTrayNow >= 0 ? s.amsTrayNow : 255;
  slot.filChange.start(target, tempC, from, uptimeSec());
  A = Anim();
  A.printer = printerIndex;
  const Profile& prof = profileFor(slot.cfg.model.c_str());
  A.nozzles = prof.nozzles;

  A.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(A.root, 800, 480);
  lv_obj_set_style_bg_color(A.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(A.root, LV_OPA_70, 0);
  lv_obj_set_style_border_width(A.root, 0, 0);
  lv_obj_set_style_radius(A.root, 0, 0);
  lv_obj_remove_flag(A.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(A.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == A.root || !A.root) {
      if (A.timer) lv_timer_delete(A.timer);
      A.timer = nullptr;
      A.root = nullptr;
    }
  });
  lv_obj_t* c = card(A.root, 780, 464);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 200);

  const AmsTray* tt = trayAt(s, target);
  std::string what = target == 255 ? "Unloading " + slotName(s, from)
                                   : "Loading " + std::string(tt && tt->present ? tt->type : "filament") + " from " + slotName(s, target);
  A.title = label(c, what.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_align(A.title, LV_ALIGN_TOP_LEFT, 0, 0);
  std::string who = slot.cfg.name + "  •  " + (slot.cfg.model.empty() ? "Printer" : slot.cfg.model);
  lv_obj_t* chip = label(c, who.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, 0, 4);

  // left: diagram panel
  lv_obj_t* pane = lv_obj_create(c);
  lv_obj_set_size(pane, 430, 330);
  lv_obj_align(pane, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_style_bg_color(pane, lv_color_hex(0x15181c), 0);
  lv_obj_set_style_border_width(pane, 0, 0);
  lv_obj_set_style_radius(pane, 16, 0);
  lv_obj_set_style_pad_all(pane, 14, 0);
  lv_obj_remove_flag(pane, LV_OBJ_FLAG_SCROLLABLE);
  A.path = filamentScene(pane, 400, 270, s.ams.size() > 1 ? "AMS hub" : s.ams.empty() ? "" : "Buffer");
  lv_obj_align(A.path, LV_ALIGN_TOP_MID, 0, 6);
  A.tempLbl = label(pane, "", &lv_font_montserrat_16, cText());
  lv_obj_align(A.tempLbl, LV_ALIGN_BOTTOM_MID, 0, 0);

  // right: checklist
  lv_obj_t* list = box(c, 316, 280);
  lv_obj_align(list, LV_ALIGN_TOP_RIGHT, 0, 40);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(list, 6, 0);
  for (int i = 0; i < 5; i++) {
    lv_obj_t* r = box(list, 316, 50);
    A.rowIcon[i] = label(r, "", &lv_font_montserrat_20, cGreen());
    lv_obj_align(A.rowIcon[i], LV_ALIGN_LEFT_MID, 4, 0);
    A.rowSpin[i] = lv_spinner_create(r);
    lv_obj_set_size(A.rowSpin[i], 26, 26);
    lv_obj_set_style_arc_width(A.rowSpin[i], 4, 0);
    lv_obj_set_style_arc_width(A.rowSpin[i], 4, LV_PART_INDICATOR);
    lv_obj_align(A.rowSpin[i], LV_ALIGN_LEFT_MID, 0, 0);
    setVisible(A.rowSpin[i], false);
    A.rowText[i] = label(r, kRows[i], &lv_font_montserrat_16, cMuted());
    lv_obj_set_width(A.rowText[i], 270);
    lv_label_set_long_mode(A.rowText[i], LV_LABEL_LONG_WRAP);
    lv_obj_align(A.rowText[i], LV_ALIGN_LEFT_MID, 40, 0);
  }
  A.bar = lv_bar_create(c);
  lv_obj_set_size(A.bar, 316, 10);
  lv_obj_align(A.bar, LV_ALIGN_TOP_RIGHT, 0, 330);
  lv_obj_set_style_bg_color(A.bar, cCard2(), 0);
  lv_obj_set_style_bg_color(A.bar, cGreen(), LV_PART_INDICATOR);

  A.helpBtn = button(c, LV_SYMBOL_WARNING "  Help", cRed(), 140, 52);
  lv_obj_align(A.helpBtn, LV_ALIGN_BOTTOM_RIGHT, -170, 0);
  setVisible(A.helpBtn, false);
  int idx = printerIndex;
  onClick(A.helpBtn, [idx] {
    closeAnim();
    errorDialog(idx);
  });
  A.closeBtn = button(c, "Hide", cCard2(), 150, 52);
  lv_obj_align(A.closeBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(A.closeBtn, [] { closeAnim(); });
  lv_obj_t* note = label(c, "Hide keeps it running; the Home screen shows progress.", &lv_font_montserrat_14, cMuted());
  lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 0, -16);

  A.timer = lv_timer_create(tickAnim, 120, nullptr);
  tickAnim(nullptr);
}

bool filamentAnimIsOpen() { return A.root != nullptr; }

}  // namespace ui
