// Fans & lights quick panel: slides up from the bottom over any page.
// Shows only the fans and lights this model has (capability profile).
#include <cstdio>
#include <cstring>

#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
struct FanCard { Fan which; lv_obj_t *spin, *pct; };
struct LightCard { const char* node; lv_obj_t *bulb, *sw, *state; };

lv_obj_t* sheetScrim = nullptr;
lv_obj_t* sheetPanel = nullptr;
lv_timer_t* sheetTimer = nullptr;
std::vector<FanCard> fanCards;
std::vector<LightCard> lightCards;

int fanPct(const PrinterState& s, Fan f) {
  return f == Fan::Part ? s.fanPartPct : f == Fan::Aux ? s.fanAuxPct : s.fanChamberPct;
}
int lightState(const PrinterState& s, const char* node) {
  return strcmp(node, "work_light") == 0 ? s.workLight : s.chamberLight;
}

void refreshSheet(lv_timer_t*) {
  if (!sheetPanel) return;
  const PrinterState& s = st();
  for (FanCard& c : fanCards) {
    int p = fanPct(s, c.which);
    fanSpinnerSet(c.spin, p < 0 ? 0 : p);
    if (p < 0) lv_label_set_text(c.pct, "--");
    else lv_label_set_text_fmt(c.pct, "%d%%", p);
  }
  for (LightCard& c : lightCards) {
    int on = lightState(s, c.node);
    lightBulbSet(c.bulb, on);
    if (on == 1) lv_obj_add_state(c.sw, LV_STATE_CHECKED);
    else lv_obj_remove_state(c.sw, LV_STATE_CHECKED);
    lv_label_set_text(c.state, on == 1 ? "On" : on == 0 ? "Off" : "--");
    setEnabled(c.sw, online());
  }
}

void slideExec(void* o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t*)o, v, 0); }
void fadeExec(void* o, int32_t v) { lv_obj_set_style_bg_opa((lv_obj_t*)o, (lv_opa_t)v, 0); }

void closeSheetNow() {
  if (sheetTimer) {
    lv_timer_delete(sheetTimer);
    sheetTimer = nullptr;
  }
  fanCards.clear();
  lightCards.clear();
  sheetPanel = nullptr;
  if (sheetScrim) {
    lv_obj_t* o = sheetScrim;
    sheetScrim = nullptr;
    lv_obj_delete_async(o);
  }
}

// Slide down, then delete.
void closeSheet() {
  if (!sheetScrim || !sheetPanel) return;
  lv_obj_t* panel = sheetPanel;
  lv_obj_t* scrim = sheetScrim;
  if (sheetTimer) {
    lv_timer_delete(sheetTimer);
    sheetTimer = nullptr;
  }
  fanCards.clear();
  lightCards.clear();
  sheetPanel = nullptr;
  sheetScrim = nullptr;
  lv_obj_remove_flag(scrim, LV_OBJ_FLAG_CLICKABLE);   // taps go through while it slides away
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, panel);
  lv_anim_set_exec_cb(&a, slideExec);
  lv_anim_set_values(&a, 0, 330);
  lv_anim_set_duration(&a, 220);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
  lv_anim_start(&a);
  lv_anim_t f;
  lv_anim_init(&f);
  lv_anim_set_var(&f, scrim);
  lv_anim_set_exec_cb(&f, fadeExec);
  lv_anim_set_values(&f, LV_OPA_50, 0);
  lv_anim_set_duration(&f, 220);
  lv_anim_set_deleted_cb(&f, [](lv_anim_t* an) { lv_obj_delete_async((lv_obj_t*)an->var); });
  lv_anim_start(&f);
}

lv_obj_t* presetRow(lv_obj_t* parent, int w, Fan which) {
  static const char* map[] = {"Off", "50%", "100%", ""};
  lv_obj_t* m = lv_buttonmatrix_create(parent);
  lv_buttonmatrix_set_map(m, map);
  lv_obj_set_size(m, w, 44);
  lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_set_style_pad_all(m, 0, 0);
  lv_obj_set_style_pad_gap(m, 6, 0);
  lv_obj_set_style_bg_color(m, cCard(), LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, cText(), LV_PART_ITEMS);
  lv_obj_set_style_text_font(m, &lv_font_montserrat_14, LV_PART_ITEMS);
  lv_obj_set_style_radius(m, 10, LV_PART_ITEMS);
  onEvent(m, LV_EVENT_VALUE_CHANGED, [m, which](lv_event_t*) {
    uint32_t b = lv_buttonmatrix_get_selected_button(m);
    int pct = b == 0 ? 0 : b == 1 ? 50 : 100;
    send(activePrinter().cmd().fan(which, pct));
  });
  return m;
}
}  // namespace

void quickSheet() {
  closeSheetNow();
  const PrinterSlot& slot = printers().active();
  std::string model = slot.cfg.model.empty() ? "" : slot.cfg.model;
  const Profile& p = profileFor(model.c_str());

  sheetScrim = lv_obj_create(lv_layer_top());
  lv_obj_set_size(sheetScrim, 800, 480);
  lv_obj_set_style_bg_color(sheetScrim, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(sheetScrim, LV_OPA_0, 0);
  lv_obj_set_style_border_width(sheetScrim, 0, 0);
  lv_obj_set_style_radius(sheetScrim, 0, 0);
  lv_obj_remove_flag(sheetScrim, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(sheetScrim, LV_EVENT_CLICKED, [](lv_event_t* e) {
    if (lv_event_get_target(e) == sheetScrim) closeSheet();   // tap outside the panel
  });
  onEvent(sheetScrim, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == sheetScrim) {
      if (sheetTimer) lv_timer_delete(sheetTimer);
      sheetTimer = nullptr;
      sheetScrim = nullptr;
      sheetPanel = nullptr;
      fanCards.clear();
      lightCards.clear();
    }
  });

  sheetPanel = lv_obj_create(sheetScrim);
  lv_obj_set_size(sheetPanel, 800, 318);
  lv_obj_align(sheetPanel, LV_ALIGN_BOTTOM_MID, 0, 18);
  lv_obj_set_style_bg_color(sheetPanel, cCard(), 0);
  lv_obj_set_style_border_width(sheetPanel, 0, 0);
  lv_obj_set_style_radius(sheetPanel, 22, 0);
  lv_obj_set_style_pad_all(sheetPanel, 16, 0);
  lv_obj_set_style_pad_bottom(sheetPanel, 30, 0);
  lv_obj_remove_flag(sheetPanel, LV_OBJ_FLAG_SCROLLABLE);
  // grab handle
  lv_obj_t* handle = lv_obj_create(sheetPanel);
  lv_obj_remove_style_all(handle);
  lv_obj_set_size(handle, 56, 5);
  lv_obj_set_style_radius(handle, 3, 0);
  lv_obj_set_style_bg_color(handle, cMuted(), 0);
  lv_obj_set_style_bg_opa(handle, LV_OPA_60, 0);
  lv_obj_align(handle, LV_ALIGN_TOP_MID, 0, -8);

  std::string title = "Fans & lights  •  " + slot.cfg.name;
  lv_obj_t* t = label(sheetPanel, title.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 4);
  lv_obj_t* close = button(sheetPanel, LV_SYMBOL_DOWN, cCard2(), 56, 40);
  lv_obj_align(close, LV_ALIGN_TOP_RIGHT, 0, -2);
  onClick(close, [] { closeSheet(); });
  lv_obj_t* more = button(sheetPanel, "All fans  " LV_SYMBOL_RIGHT, cCard2(), 140, 40, &lv_font_montserrat_14);
  lv_obj_align(more, LV_ALIGN_TOP_RIGHT, -66, -2);
  onClick(more, [] {
    closeSheetNow();
    machineShow(0);
  });

  lv_obj_t* row = box(sheetPanel, 768, 222);
  lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, 48);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(row, 10, 0);

  struct F { Fan f; const char* name; bool has; };
  F fans[3] = {{Fan::Part, "Part cooling", true}, {Fan::Aux, "Aux (side)", p.auxFan}, {Fan::Chamber, "Chamber", p.chamberFan}};
  int nf = 0, nl = (p.chamberLight ? 1 : 0) + (p.workLight ? 1 : 0);
  for (const F& f : fans) nf += f.has;
  if (nl == 0) nl = 1;   // every model reports a chamber light node
  int cw = (768 - 10 * (nf + nl - 1)) / (nf + nl);
  if (cw > 230) cw = 230;

  for (const F& f : fans) {
    if (!f.has) continue;
    lv_obj_t* c = lv_obj_create(row);
    lv_obj_set_size(c, cw, 222);
    lv_obj_set_style_bg_color(c, cCard2(), 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_radius(c, 16, 0);
    lv_obj_set_style_pad_all(c, 10, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* spin = fanSpinner(c, 86);
    lv_obj_align(spin, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_t* n = label(c, f.name, &lv_font_montserrat_14, cMuted());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 96);
    lv_obj_t* pct = label(c, "--", &lv_font_montserrat_20, cText());
    lv_obj_align(pct, LV_ALIGN_TOP_RIGHT, 0, 92);
    lv_obj_t* pr = presetRow(c, cw - 20, f.f);
    lv_obj_align(pr, LV_ALIGN_BOTTOM_MID, 0, 0);
    fanCards.push_back({f.f, spin, pct});
  }

  struct L { const char* node; const char* name; bool has; };
  L lights[2] = {{"chamber_light", "Chamber light", p.chamberLight || !p.workLight}, {"work_light", "Work light", p.workLight}};
  for (const L& l : lights) {
    if (!l.has) continue;
    lv_obj_t* c = lv_obj_create(row);
    lv_obj_set_size(c, cw, 222);
    lv_obj_set_style_bg_color(c, cCard2(), 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_radius(c, 16, 0);
    lv_obj_set_style_pad_all(c, 10, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* bulb = lightBulb(c, 90);
    lv_obj_align(bulb, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t* n = label(c, l.name, &lv_font_montserrat_14, cMuted());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 96);
    lv_obj_t* state = label(c, "--", &lv_font_montserrat_20, cText());
    lv_obj_align(state, LV_ALIGN_TOP_RIGHT, 0, 92);
    lv_obj_t* sw = lv_switch_create(c);
    lv_obj_set_size(sw, 84, 44);
    lv_obj_align(sw, LV_ALIGN_BOTTOM_MID, 0, 0);
    const char* node = l.node;
    auto toggle = [node] {
      bool on = lightState(st(), node) != 1;
      send(activePrinter().cmd().light(on, node));
    };
    onEvent(sw, LV_EVENT_VALUE_CHANGED, [toggle](lv_event_t*) { toggle(); });
    onClick(c, toggle);
    lightCards.push_back({l.node, bulb, sw, state});
  }

  // slide up + fade the backdrop in
  lv_obj_set_style_translate_y(sheetPanel, 330, 0);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, sheetPanel);
  lv_anim_set_exec_cb(&a, slideExec);
  lv_anim_set_values(&a, 330, 0);
  lv_anim_set_duration(&a, 280);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
  lv_anim_t f;
  lv_anim_init(&f);
  lv_anim_set_var(&f, sheetScrim);
  lv_anim_set_exec_cb(&f, fadeExec);
  lv_anim_set_values(&f, 0, LV_OPA_50);
  lv_anim_set_duration(&f, 280);
  lv_anim_start(&f);

  sheetTimer = lv_timer_create(refreshSheet, 300, nullptr);
  refreshSheet(nullptr);
}

bool quickSheetOpen() { return sheetPanel != nullptr; }

}  // namespace ui
