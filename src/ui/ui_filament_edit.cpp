// Slot pop-up (H2S/H2D style): Material, Colour and Flow dynamics (K) tabs for
// an AMS slot or the external spool, with Sync / Load / Unload in the footer.
#include <cmath>
#include <cstdio>

#include "ams_info.h"
#include "filament_presets.h"
#include "ui_internal.h"

namespace ui {
namespace {
struct EditState {
  int amsId = 0, slot = 0, target = 0;
  std::string type = "PLA", color = "FFFFFF", title;
  bool dirty = false;
  float kManual = 0.02f;
  lv_obj_t *root = nullptr, *spool = nullptr, *typeLbl = nullptr, *rangeLbl = nullptr, *kLbl = nullptr;
  lv_obj_t* customDot = nullptr;
  lv_obj_t *tabs[3] = {}, *seg = nullptr, *profList = nullptr, *kManualLbl = nullptr, *saveBtn = nullptr;
  lv_obj_t* typeBtns[16] = {};
  lv_obj_t* swatches[24] = {};
  int nTypes = 0, nSw = 0;
  uint32_t profShown = 0xffffffff;
  lv_timer_t* timer = nullptr;
} E;

lv_color_t hexColor(const std::string& h) {
  return lv_color_hex(h.size() >= 6 ? (uint32_t)strtoul(h.substr(0, 6).c_str(), nullptr, 16) : 0x888888);
}

const AmsTray* currentTray() {
  const PrinterState& s = st();
  if (E.amsId == 255) return &s.external;
  for (const AmsUnit& u : s.ams)
    if (u.id == E.amsId && E.slot >= 0 && E.slot < 4) return &u.trays[E.slot];
  return nullptr;
}

void refreshEdit() {
  if (!E.root) return;
  spoolSpinSet(E.spool, hexColor(E.color), st().amsTrayNow == E.target && st().isPrinting());
  lv_label_set_text(E.typeLbl, E.type.c_str());
  const FilamentPreset* p = presetFor(E.type);
  char b[64];
  snprintf(b, sizeof b, "Nozzle %d-%d°C", p ? p->minC : 190, p ? p->maxC : 230);
  lv_label_set_text(E.rangeLbl, b);
  const AmsTray* t = currentTray();
  if (t && !std::isnan(t->k)) snprintf(b, sizeof b, "K %.3f", t->k);
  else snprintf(b, sizeof b, "K default");
  lv_label_set_text(E.kLbl, b);
  const auto& presets = filamentPresets();
  for (int i = 0; i < E.nTypes; i++)
    lv_obj_set_style_bg_color(E.typeBtns[i], presets[i].type == E.type ? cBlue() : cCard2(), 0);
  const auto& sw = filamentSwatches();
  bool isSwatch = false;
  for (int i = 0; i < E.nSw; i++) isSwatch |= E.color.substr(0, 6) == sw[i];
  if (E.customDot) {
    setVisible(E.customDot, !isSwatch);
    lv_obj_set_style_bg_color(E.customDot, hexColor(E.color), 0);
  }
  for (int i = 0; i < E.nSw; i++) {
    bool on = E.color.substr(0, 6) == sw[i];
    lv_obj_set_style_border_width(E.swatches[i], on ? 4 : 1, 0);
    lv_obj_set_style_border_color(E.swatches[i], on ? cBlue() : cMuted(), 0);
  }
  setEnabled(E.saveBtn, E.dirty && online());
  snprintf(b, sizeof b, "%.3f", E.kManual);
  lv_label_set_text(E.kManualLbl, b);
}

// Flow-dynamics profiles: "Default" + every saved profile from extrusion_cali_get.
void rebuildProfiles() {
  const PrinterState& s = st();
  if (s.kProfilesVersion == E.profShown) return;
  E.profShown = s.kProfilesVersion;
  lv_obj_clean(E.profList);
  const AmsTray* t = currentTray();
  int sel = t ? t->caliIdx : -1;
  auto row = [&](int idx, const std::string& name, float k) {
    lv_obj_t* r = lv_button_create(E.profList);
    lv_obj_set_size(r, 500, 44);
    lv_obj_set_style_bg_color(r, idx == sel ? cBlue() : cCard2(), 0);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_radius(r, 10, 0);
    lv_obj_t* n = label(r, name.c_str(), &lv_font_montserrat_16, cText());
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_width(n, 340);
    lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
    char b[24];
    if (std::isnan(k)) snprintf(b, sizeof b, "auto");
    else snprintf(b, sizeof b, "K %.3f", k);
    lv_obj_t* kl = label(r, b, &lv_font_montserrat_14, cText());
    lv_obj_align(kl, LV_ALIGN_RIGHT_MID, 0, 0);
    onClick(r, [idx, name] {
      if (send(activePrinter().cmd().extrusionCaliSel(E.amsId, E.slot, E.target, idx)))
        toast(("Flow profile: " + name).c_str(), cGreen());
      E.profShown = 0xffffffff;   // redraw selection once the printer reports it
    });
  };
  row(-1, "Default (printer decides)", NAN);
  int shown = 0;
  for (const KProfile& p : s.kProfiles) {
    // matching filament first; show all if none match
    if (t && !t->infoIdx.empty() && !p.filamentId.empty() && p.filamentId != t->infoIdx) continue;
    row(p.caliIdx, p.name.empty() ? "Profile " + std::to_string(p.caliIdx) : p.name, p.k);
    shown++;
  }
  if (!shown)
    for (const KProfile& p : s.kProfiles) row(p.caliIdx, p.name.empty() ? "Profile " + std::to_string(p.caliIdx) : p.name, p.k);
  if (s.kProfiles.empty()) {
    lv_obj_t* l = label(E.profList, "No saved profiles reported yet. Run Flow Dynamics calibration in Bambu Studio\nor on the printer to create them.",
                        &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(l, 500);
  }
}

void tick(lv_timer_t*) {
  if (!E.root) return;
  rebuildProfiles();
  refreshEdit();
}

void closeEdit() {
  if (E.timer) {
    lv_timer_delete(E.timer);
    E.timer = nullptr;
  }
  if (!E.root) return;
  lv_obj_t* o = E.root;
  E.root = nullptr;
  lv_obj_delete_async(o);
}

void showTab(int i) {
  for (int k = 0; k < 3; k++) setVisible(E.tabs[k], k == i);
}

lv_obj_t* footBtn(lv_obj_t* parent, const char* text, lv_color_t bg, int w, std::function<void()> fn) {
  lv_obj_t* b = button(parent, text, bg, w, 52, &lv_font_montserrat_14);
  onClick(b, fn);
  return b;
}
}  // namespace

void filamentEditDialog(int amsId, int slot, const std::string& title) {
  closeEdit();
  E = EditState();
  E.amsId = amsId;
  E.slot = slot;
  E.title = title;
  E.target = amsId == 255 ? 254 : trayIndex(amsId, slot);
  const AmsTray* cur = currentTray();
  if (cur && cur->present) {
    E.type = presetFor(cur->type) ? cur->type : "PLA";
    if (cur->color.size() >= 6) E.color = cur->color.substr(0, 6);
    if (!std::isnan(cur->k)) E.kManual = cur->k;
  }
  // ask the printer for its saved flow-dynamics profiles
  send(activePrinter().cmd().extrusionCaliGet(st().nozzleDiameter));

  E.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(E.root, 800, 480);
  lv_obj_set_style_bg_color(E.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(E.root, LV_OPA_70, 0);
  lv_obj_set_style_border_width(E.root, 0, 0);
  lv_obj_set_style_radius(E.root, 0, 0);
  lv_obj_remove_flag(E.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(E.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == E.root) {
      if (E.timer) lv_timer_delete(E.timer);
      E.timer = nullptr;
      E.root = nullptr;
    }
  });
  lv_obj_t* c = card(E.root, 780, 464);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 180);

  // ---- left: preview
  lv_obj_t* pv = lv_obj_create(c);
  lv_obj_set_size(pv, 190, 372);
  lv_obj_align(pv, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(pv, cCard2(), 0);
  lv_obj_set_style_border_width(pv, 0, 0);
  lv_obj_set_style_radius(pv, 16, 0);
  lv_obj_remove_flag(pv, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* ttl = label(pv, title.c_str(), &lv_font_montserrat_16, cMuted());
  lv_obj_align(ttl, LV_ALIGN_TOP_MID, 0, 0);
  E.spool = spoolSpin(pv, 120);
  lv_obj_align(E.spool, LV_ALIGN_TOP_MID, 0, 30);
  E.typeLbl = label(pv, "", &lv_font_montserrat_28, cText());
  lv_obj_align(E.typeLbl, LV_ALIGN_TOP_MID, 0, 162);
  E.rangeLbl = label(pv, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(E.rangeLbl, LV_ALIGN_TOP_MID, 0, 200);
  E.kLbl = label(pv, "", &lv_font_montserrat_16, cText());
  lv_obj_align(E.kLbl, LV_ALIGN_TOP_MID, 0, 226);
  std::string info;
  if (cur && cur->present) {
    info = cur->remainPct >= 0 ? std::to_string(cur->remainPct) + "% left" : "no RFID tag";
    if (!cur->infoIdx.empty()) info += "\n" + cur->infoIdx;
  } else {
    info = "empty";
  }
  lv_obj_t* inf = label(pv, info.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_set_style_text_align(inf, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(inf, LV_ALIGN_BOTTOM_MID, 0, 0);

  // ---- right: tabs
  static const char* tmap[] = {"Material", "Colour", "Flow dynamics (K)", ""};
  E.seg = segmented(c, tmap, 552, 44);
  lv_obj_align(E.seg, LV_ALIGN_TOP_LEFT, 204, 0);
  onEvent(E.seg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    showTab((int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)));
  });
  for (int k = 0; k < 3; k++) {
    E.tabs[k] = box(c, 552, 318);
    lv_obj_align(E.tabs[k], LV_ALIGN_TOP_LEFT, 204, 54);
  }
  // material
  lv_obj_set_flex_flow(E.tabs[0], LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(E.tabs[0], 10, 0);
  const auto& presets = filamentPresets();
  for (size_t i = 0; i < presets.size() && i < 16; i++) {
    lv_obj_t* b = button(E.tabs[0], presets[i].type, cCard2(), 128, 64, &lv_font_montserrat_16);
    std::string ty = presets[i].type;
    onClick(b, [ty] {
      E.type = ty;
      E.dirty = true;
      refreshEdit();
    });
    E.typeBtns[E.nTypes++] = b;
  }
  // colour
  lv_obj_set_flex_flow(E.tabs[1], LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(E.tabs[1], 14, 0);
  lv_obj_set_style_pad_all(E.tabs[1], 6, 0);
  const auto& sws = filamentSwatches();
  for (size_t i = 0; i < sws.size() && i < 24; i++) {
    lv_obj_t* d = lv_obj_create(E.tabs[1]);
    lv_obj_set_size(d, 72, 72);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, hexColor(sws[i]), 0);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(d, LV_OBJ_FLAG_CLICKABLE);
    std::string col = sws[i];
    onClick(d, [col] {
      E.color = col;
      E.dirty = true;
      refreshEdit();
    });
    E.swatches[E.nSw++] = d;
  }
  // custom colour: hue / saturation / brightness or a typed hex code
  lv_obj_t* cust = lv_button_create(E.tabs[1]);
  lv_obj_set_size(cust, 72, 72);
  lv_obj_set_style_radius(cust, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(cust, lv_color_hex(0xEC4899), 0);
  lv_obj_set_style_bg_grad_color(cust, lv_color_hex(0x3B82F6), 0);
  lv_obj_set_style_bg_grad_dir(cust, LV_GRAD_DIR_HOR, 0);
  lv_obj_set_style_shadow_width(cust, 0, 0);
  lv_obj_t* cl = label(cust, LV_SYMBOL_PLUS, &lv_font_montserrat_28, lv_color_white());
  lv_obj_center(cl);
  onClick(cust, [] {
    colorPickerDialog(E.color, [](const std::string& hx) {
      E.color = hx;
      E.dirty = true;
      refreshEdit();
    });
  });
  E.customDot = lv_obj_create(E.tabs[1]);   // shows the custom colour when it is not a swatch
  lv_obj_set_size(E.customDot, 72, 72);
  lv_obj_set_style_radius(E.customDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(E.customDot, 4, 0);
  lv_obj_set_style_border_color(E.customDot, cBlue(), 0);
  lv_obj_remove_flag(E.customDot, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(E.tabs[1], LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(E.tabs[1], LV_DIR_VER);
  // flow dynamics
  label(E.tabs[2], "Saved profiles (tap to use for this slot)", &lv_font_montserrat_14, cMuted());
  E.profList = box(E.tabs[2], 552, 200);
  lv_obj_align(E.profList, LV_ALIGN_TOP_LEFT, 0, 22);
  lv_obj_set_flex_flow(E.profList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(E.profList, 6, 0);
  lv_obj_add_flag(E.profList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(E.profList, LV_DIR_VER);
  lv_obj_t* man = lv_obj_create(E.tabs[2]);
  lv_obj_set_size(man, 552, 84);
  lv_obj_align(man, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_style_bg_color(man, cCard2(), 0);
  lv_obj_set_style_border_width(man, 0, 0);
  lv_obj_set_style_radius(man, 12, 0);
  lv_obj_remove_flag(man, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* ml = label(man, "Manual K\n(older firmware)", &lv_font_montserrat_14, cMuted());
  lv_obj_align(ml, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* minus = button(man, LV_SYMBOL_MINUS, cCard(), 52, 48);
  lv_obj_align(minus, LV_ALIGN_LEFT_MID, 140, 0);
  E.kManualLbl = label(man, "", &lv_font_montserrat_20, cText());
  lv_obj_align(E.kManualLbl, LV_ALIGN_LEFT_MID, 204, 0);
  lv_obj_t* plus = button(man, LV_SYMBOL_PLUS, cCard(), 52, 48);
  lv_obj_align(plus, LV_ALIGN_LEFT_MID, 276, 0);
  onClick(minus, [] { E.kManual = E.kManual > 0.001f ? E.kManual - 0.001f : 0; refreshEdit(); });
  onClick(plus, [] { E.kManual = E.kManual < 0.999f ? E.kManual + 0.001f : 1; refreshEdit(); });
  lv_obj_t* apply = button(man, "Apply K", cBlue(), 140, 48, &lv_font_montserrat_14);
  lv_obj_align(apply, LV_ALIGN_RIGHT_MID, 0, 0);
  onClick(apply, [] {
    char b[48];
    snprintf(b, sizeof b, "K %.3f sent for %s", E.kManual, E.title.c_str());
    if (send(activePrinter().cmd().extrusionCaliSet(E.target, E.kManual))) toast(b, cGreen());
  });
  showTab(0);

  // ---- footer
  lv_obj_t* foot = box(c, 756, 52);
  lv_obj_align(foot, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(foot, 10, 0);
  bool printing = st().isPrinting() && st().job() != JobState::Paused;
  bool present = cur && cur->present;
  lv_obj_t* sync = footBtn(foot, LV_SYMBOL_REFRESH " Sync", cCard2(), 110, [] {
    if (E.amsId != 255 && send(activePrinter().cmd().amsReadRfid(E.amsId, E.slot)))
      toast(("Reading the spool tag in " + E.title + "...").c_str(), cBlue());
  });
  setEnabled(sync, E.amsId != 255 && !printing);
  lv_obj_t* load = footBtn(foot, LV_SYMBOL_DOWNLOAD " Load", cBlue(), 110, [] {
    int target = E.target;
    int temp = defaultNozzleTemp(E.type);
    closeEdit();
    if (send(activePrinter().cmd().amsLoadTarget(target, temp))) filamentAnimOpen(printers().activeIndex(), target, temp);
  });
  setEnabled(load, !printing && (present || E.amsId == 255) && st().amsTrayNow != E.target);
  lv_obj_t* unload = footBtn(foot, LV_SYMBOL_UPLOAD " Unload", cCard2(), 120, [] {
    int temp = defaultNozzleTemp(E.type);
    closeEdit();
    if (send(activePrinter().cmd().amsUnload(temp))) filamentAnimOpen(printers().activeIndex(), 255, temp);
  });
  setEnabled(unload, !printing && st().amsTrayNow == E.target);
  lv_obj_t* gap = box(foot, 72, 10);
  (void)gap;
  footBtn(foot, "Close", cCard2(), 130, [] { closeEdit(); });
  E.saveBtn = footBtn(foot, LV_SYMBOL_OK " Save", cGreen(), 130, [] {
    const FilamentPreset* p = presetFor(E.type);
    if (!p) return;
    if (send(activePrinter().cmd().amsFilamentSetting(E.amsId, E.slot, p->infoIdx, p->type, E.color, p->minC, p->maxC),
             "Filament saved")) {
      E.dirty = false;
      refreshEdit();
    }
  });
  E.timer = lv_timer_create(tick, 400, nullptr);
  tick(nullptr);
}

}  // namespace ui
