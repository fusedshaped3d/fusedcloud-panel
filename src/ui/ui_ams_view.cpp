// Realistic AMS view: each slot drawn as a spool seen from the front (flange,
// wound filament that shrinks with what is left, hub that turns while feeding,
// feeder LED below), the AMS body behind them per kind, and a toolhead tile
// showing which filament is in the extruder right now (empty after unload/cut).
#include <cmath>
#include <algorithm>
#include <cstdio>

#include "ams_info.h"
#include "ui_internal.h"

namespace ui {
namespace {
lv_obj_t* disc(lv_obj_t* p, int d, lv_color_t c) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, d, d);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_center(o);
  return o;
}

lv_obj_t* bar(lv_obj_t* p, int w, int h, lv_color_t c, int r = 2) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

void spin(lv_obj_t* hub) {
  lv_obj_set_style_transform_pivot_x(hub, lv_pct(50), 0);
  lv_obj_set_style_transform_pivot_y(hub, lv_pct(50), 0);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, hub);
  lv_anim_set_values(&a, 0, 3600);
  lv_anim_set_duration(&a, 2400);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_transform_rotation((lv_obj_t*)o, v, 0); });
  lv_anim_start(&a);
}
}  // namespace

std::string trayLabel(const PrinterState& s, int idx, const AmsTray** out) {
  if (out) *out = nullptr;
  if (idx == 254) {
    if (out) *out = &s.external;
    return "Ext";
  }
  if (idx < 0 || idx >= 255) return "";
  int unitId = idx >= 128 ? idx : idx / 4, slot = idx >= 128 ? 0 : idx % 4;
  for (size_t i = 0; i < s.ams.size(); i++)
    if (s.ams[i].id == unitId) {
      if (out && slot < 4) *out = &s.ams[i].trays[slot];
      return amsUnitName(s, (int)i) + (amsCaps(s.ams[i].kind).slots > 1 ? std::to_string(slot + 1) : "");
    }
  return "";
}

void amsBodyStyle(lv_obj_t* box, AmsKind k) {
  bool lite = k == AmsKind::AmsLite;
  lv_obj_set_style_radius(box, lite ? 6 : 14, 0);
  lv_obj_set_style_pad_all(box, 6, 0);
  if (lite) {   // open frame: just the base rail behind the spools
    lv_obj_set_style_bg_opa(box, LV_OPA_0, 0);
    lv_obj_set_style_border_side(box, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(box, 4, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(0x9aa0a6), 0);
  } else {      // closed unit: grey shell, smoked lid shows the spools
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x2a2e34), 0);
    lv_obj_set_style_bg_grad_color(box, lv_color_hex(0x16181c), 0);
    lv_obj_set_style_bg_grad_dir(box, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_side(box, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(k == AmsKind::AmsHt ? 0x6b7178 : 0x4b525c), 0);
  }
}

lv_obj_t* spoolTile(lv_obj_t* parent, const AmsTray& t, int w, int h, bool active, bool selected,
                    const std::string& tag, bool spinning) {
  lv_obj_t* s = lv_obj_create(parent);
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, w, h);
  lv_obj_set_style_radius(s, 10, 0);
  lv_obj_set_style_bg_opa(s, selected ? LV_OPA_30 : LV_OPA_0, 0);
  lv_obj_set_style_bg_color(s, cBlue(), 0);
  lv_obj_set_style_border_width(s, selected ? 2 : 0, 0);
  lv_obj_set_style_border_color(s, cBlue(), 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);

  int D = std::min(w - 14, h - 34);
  lv_obj_t* well = lv_obj_create(s);   // spool area
  lv_obj_remove_style_all(well);
  lv_obj_set_size(well, D, D);
  lv_obj_align(well, LV_ALIGN_TOP_MID, 0, 4);
  lv_obj_remove_flag(well, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

  lv_color_t c = trayColor(t);
  lv_obj_t* flange = disc(well, D, lv_color_hex(0x1b1e22));   // spool side wall
  lv_obj_set_style_border_width(flange, 2, 0);
  lv_obj_set_style_border_color(flange, lv_color_hex(0x5b6168), 0);
  if (t.present) {
    int rem = t.remainPct >= 0 ? t.remainPct : 80;
    int fd = D * (46 + rem * 46 / 100) / 100;   // wound filament: 46% (empty core) .. 92% (full)
    lv_obj_t* fil = disc(well, fd, c);
    lv_obj_set_style_bg_grad_color(fil, lv_color_mix(c, lv_color_black(), 170), 0);   // subtle depth
    lv_obj_set_style_bg_grad_dir(fil, LV_GRAD_DIR_VER, 0);
    for (int k = 1; k < 3; k++) {   // winding rings
      lv_obj_t* ring = disc(well, fd - k * (fd - D * 46 / 100) / 3, c);
      lv_obj_set_style_bg_opa(ring, LV_OPA_0, 0);
      lv_obj_set_style_border_width(ring, 1, 0);
      lv_obj_set_style_border_color(ring, lv_color_black(), 0);
      lv_obj_set_style_border_opa(ring, LV_OPA_20, 0);
    }
  }
  lv_obj_t* hub = disc(well, D * 40 / 100, lv_color_hex(0xc9ced4));   // hub with three spokes
  lv_obj_set_style_border_width(hub, 2, 0);
  lv_obj_set_style_border_color(hub, lv_color_hex(0x7a8087), 0);
  for (int k = 0; k < 3; k++) {
    lv_obj_t* hole = disc(hub, D * 9 / 100 + 1, lv_color_hex(0x2b2f35));
    float a = k * 2.0944f;
    lv_obj_align(hole, LV_ALIGN_CENTER, (int)(cosf(a) * D * 10 / 100), (int)(sinf(a) * D * 10 / 100));
  }
  disc(hub, D * 8 / 100 + 1, lv_color_hex(0x5b6168));
  if (active && spinning) spin(hub);

  // tag top-left, material + remaining below, feeder LED on the AMS front
  lv_obj_t* tg = label(s, tag.c_str(), &lv_font_montserrat_14, active ? cGreen() : cMuted());
  lv_obj_align(tg, LV_ALIGN_TOP_LEFT, 4, 2);
  std::string txt = t.present ? t.type : "Empty";
  if (t.present && t.remainPct >= 0) txt += "  " + std::to_string(t.remainPct) + "%";
  lv_obj_t* nm = label(s, txt.c_str(), &lv_font_montserrat_14, t.present ? cText() : cMuted());
  lv_obj_align(nm, LV_ALIGN_BOTTOM_MID, 0, -8);
  lv_obj_t* led = bar(s, w / 3, 4, active ? cGreen() : t.present ? lv_color_hex(0xe8e8e8) : lv_color_hex(0x3a3f46));
  lv_obj_align(led, LV_ALIGN_BOTTOM_MID, 0, -1);
  if (active) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, led);
    lv_anim_set_values(&a, 90, 255);
    lv_anim_set_duration(&a, 900);
    lv_anim_set_playback_duration(&a, 900);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_bg_opa((lv_obj_t*)o, (lv_opa_t)v, 0); });
    lv_anim_start(&a);
  }
  return s;
}

// What is in the extruder now. amsTrayNow 255 = nothing (unloaded / cut and retracted).
lv_obj_t* toolheadTile(lv_obj_t* parent, const PrinterState& s, int w, int h) {
  lv_obj_t* t = lv_obj_create(parent);
  lv_obj_remove_style_all(t);
  lv_obj_set_size(t, w, h);
  lv_obj_set_style_radius(t, 12, 0);
  lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(t, cCard2(), 0);
  lv_obj_remove_flag(t, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

  const AmsTray* tr = nullptr;
  std::string where = trayLabel(s, s.amsTrayNow, &tr);
  bool loaded = s.amsTrayNow != 255 && !where.empty();
  int tgt = s.amsTrayTarget;
  bool changing = tgt >= 0 && tgt != 255 && tgt != s.amsTrayNow && stageIsBusy(s.stage);

  lv_obj_t* cap = label(t, "Toolhead", &lv_font_montserrat_14, cMuted());
  lv_obj_align(cap, LV_ALIGN_TOP_MID, 0, 4);
  int bh = h * 38 / 100, bw = w * 50 / 100;
  // filament coming in from the top (the PTFE tube), in the loaded colour
  lv_obj_t* tube = bar(t, 6, h * 18 / 100, loaded ? trayColor(*tr) : lv_color_hex(0x3a3f46), 3);
  lv_obj_align(tube, LV_ALIGN_TOP_MID, 0, 22);
  lv_obj_t* body = bar(t, bw, bh, lv_color_hex(0x3a3f46), 8);
  lv_obj_set_style_bg_grad_color(body, lv_color_hex(0x23262b), 0);
  lv_obj_set_style_bg_grad_dir(body, LV_GRAD_DIR_VER, 0);
  lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 22 + h * 18 / 100);
  lv_obj_t* fan = disc(body, bw * 55 / 100, lv_color_hex(0x15171a));
  lv_obj_set_style_border_width(fan, 1, 0);
  lv_obj_set_style_border_color(fan, lv_color_hex(0x5b6168), 0);
  if (loaded) {   // filament visible through the window
    lv_obj_t* win = bar(body, 6, bh - 10, trayColor(*tr), 2);
    lv_obj_align(win, LV_ALIGN_RIGHT_MID, -4, 0);
  }
  float noz = std::isnan(s.nozzle) ? 25 : s.nozzle;
  lv_obj_t* tip = bar(t, 8, 8, noz > 60 ? tempColor(noz) : lv_color_hex(0xd4a24a), 2);
  lv_obj_align_to(tip, body, LV_ALIGN_OUT_BOTTOM_MID, 0, 0);

  std::string line;
  if (changing) {
    std::string to = trayLabel(s, tgt, nullptr);
    line = (loaded ? where + " > " : "") + to;
  } else if (loaded) {
    line = where + (tr && tr->present ? "  " + tr->type : "");
  } else {
    line = "Empty";
  }
  lv_obj_t* l = label(t, line.c_str(), &lv_font_montserrat_14, loaded || changing ? cText() : cMuted());
  lv_obj_set_width(l, w - 8);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -4);
  if (changing) {   // blink while the change runs
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, l);
    lv_anim_set_values(&a, 80, 255);
    lv_anim_set_duration(&a, 600);
    lv_anim_set_playback_duration(&a, 600);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_text_opa((lv_obj_t*)o, (lv_opa_t)v, 0); });
    lv_anim_start(&a);
  }
  return t;
}

}  // namespace ui
