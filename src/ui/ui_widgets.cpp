// Animated widgets: spinning fans, heat gauges, heating chips, pulse and fade.
#include <cmath>
#include <cstdio>

#include "ui_internal.h"

namespace ui {

lv_color_t tempColor(float c) {
  if (std::isnan(c) || c < 40) return lv_color_hex(0x60A5FA);  // cold: blue
  if (c < 100) return lv_color_hex(0x2DD4BF);                    // warm: teal
  if (c < 180) return lv_color_hex(0xF59E0B);                    // hot: amber
  return lv_color_hex(0xF97316);                                 // printing hot: orange
}

bool isHeating(float cur, float target) {
  return !std::isnan(cur) && !std::isnan(target) && target > 0 && cur < target - 3;
}

// Fades only with Animations on: a fade redraws the whole object through an opacity layer every frame.
void fadeIn(lv_obj_t* obj, int ms) {
  if (motionOn()) lv_obj_fade_in(obj, ms, 0);
}

// ---------------------------------------------------------------- pulse
namespace {
void pulseExec(void* var, int32_t v) {
  lv_obj_set_style_opa((lv_obj_t*)var, (lv_opa_t)v, 0);
}
}  // namespace

void pulse(lv_obj_t* obj, bool on, int periodMs) {
  if (on && !motionOn()) on = false;   // calm mode: no infinite opacity-layer animations
  bool running = lv_obj_has_flag(obj, LV_OBJ_FLAG_USER_1);
  if (on == running) return;
  if (on) {
    lv_obj_add_flag(obj, LV_OBJ_FLAG_USER_1);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, pulseExec);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_40);
    lv_anim_set_duration(&a, periodMs / 2);
    lv_anim_set_playback_duration(&a, periodMs / 2);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
  } else {
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_USER_1);
    lv_anim_delete(obj, pulseExec);
    lv_obj_set_style_opa(obj, LV_OPA_COVER, 0);
  }
}

// ---------------------------------------------------------------- fan
namespace {
struct FanData {
  lv_obj_t* blades[3];
  int pct = -2;
  int angle = 0;
};

void fanExec(void* var, int32_t v) {
  lv_obj_t* fan = (lv_obj_t*)var;
  FanData* d = (FanData*)lv_obj_get_user_data(fan);
  d->angle = v;
  for (int i = 0; i < 3; i++) lv_arc_set_rotation(d->blades[i], (v + i * 120) % 360);
}
}  // namespace

lv_obj_t* fanSpinner(lv_obj_t* parent, int size) {
  lv_obj_t* fan = box(parent, size, size);
  lv_obj_remove_flag(fan, LV_OBJ_FLAG_CLICKABLE);
  FanData* d = new FanData();
  lv_obj_set_user_data(fan, d);
  lv_obj_add_event_cb(fan, [](lv_event_t* e) {
    lv_obj_t* f = (lv_obj_t*)lv_event_get_target(e);
    lv_anim_delete(f, fanExec);
    delete (FanData*)lv_obj_get_user_data(f);
  }, LV_EVENT_DELETE, nullptr);

  // outer ring
  lv_obj_t* ring = lv_obj_create(fan);
  lv_obj_set_size(ring, size, size);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(ring, 2, 0);
  lv_obj_set_style_border_color(ring, cCard2(), 0);
  lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  // three blades = three thick arc segments
  for (int i = 0; i < 3; i++) {
    lv_obj_t* b = lv_arc_create(fan);
    lv_obj_set_size(b, size - 8, size - 8);
    lv_obj_center(b);
    lv_arc_set_bg_angles(b, 0, 0);
    lv_arc_set_angles(b, 0, 38);
    lv_arc_set_rotation(b, i * 120);
    lv_obj_remove_style(b, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(b, (size - 8) * 3 / 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(b, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(b, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_color(b, cMuted(), LV_PART_INDICATOR);
    d->blades[i] = b;
  }
  // hub
  lv_obj_t* hub = lv_obj_create(fan);
  lv_obj_set_size(hub, size / 4, size / 4);
  lv_obj_center(hub);
  lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(hub, cCard(), 0);
  lv_obj_set_style_border_width(hub, 2, 0);
  lv_obj_set_style_border_color(hub, cMuted(), 0);
  lv_obj_remove_flag(hub, LV_OBJ_FLAG_CLICKABLE);
  return fan;
}

void fanSpinnerSet(lv_obj_t* fan, int pct) {
  FanData* d = (FanData*)lv_obj_get_user_data(fan);
  int bucket = pct <= 0 ? 0 : (pct + 9) / 10;  // restart the animation only when the speed band changes
  if (bucket == d->pct) return;
  d->pct = bucket;
  lv_color_t c = bucket ? cBlue() : cMuted();
  for (lv_obj_t* b : d->blades) lv_obj_set_style_arc_color(b, c, LV_PART_INDICATOR);
  lv_anim_delete(fan, fanExec);
  if (!bucket) return;
  int periodMs = 2400 - bucket * 210;  // 10 % = 2.2 s per turn ... 100 % = 0.3 s
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, fan);
  lv_anim_set_exec_cb(&a, fanExec);
  lv_anim_set_values(&a, d->angle, d->angle + 360);
  lv_anim_set_duration(&a, periodMs);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&a, lv_anim_path_linear);
  lv_anim_start(&a);
}

// ---------------------------------------------------------------- heat gauge
namespace {
struct GaugeData {
  lv_obj_t *arc, *mark, *value, *target, *status;
  int maxC = 300;
  bool showStatus;
};

void arcOpaExec(void* var, int32_t v) {
  lv_obj_set_style_arc_opa((lv_obj_t*)var, (lv_opa_t)v, LV_PART_INDICATOR);
}
}  // namespace

lv_obj_t* heatGauge(lv_obj_t* parent, int size, bool showStatus) {
  lv_obj_t* g = box(parent, size, size);
  GaugeData* d = new GaugeData();
  d->showStatus = showStatus;
  lv_obj_set_user_data(g, d);
  lv_obj_add_event_cb(g, [](lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
    GaugeData* gd = (GaugeData*)lv_obj_get_user_data(o);
    lv_anim_delete(gd->arc, arcOpaExec);
    delete gd;
  }, LV_EVENT_DELETE, nullptr);

  int w = size >= 120 ? 12 : 8;
  d->arc = lv_arc_create(g);
  lv_obj_set_size(d->arc, size, size);
  lv_obj_center(d->arc);
  lv_arc_set_rotation(d->arc, 135);
  lv_arc_set_bg_angles(d->arc, 0, 270);
  lv_arc_set_range(d->arc, 0, 300);
  lv_obj_remove_style(d->arc, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(d->arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(d->arc, w, LV_PART_MAIN);
  lv_obj_set_style_arc_width(d->arc, w, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(d->arc, cCard2(), LV_PART_MAIN);

  // target tick: a short white segment on a second arc
  d->mark = lv_arc_create(g);
  lv_obj_set_size(d->mark, size + 6, size + 6);
  lv_obj_center(d->mark);
  lv_arc_set_rotation(d->mark, 135);
  lv_arc_set_bg_angles(d->mark, 0, 0);
  lv_obj_remove_style(d->mark, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(d->mark, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_opa(d->mark, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_arc_width(d->mark, w + 6, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(d->mark, cText(), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(d->mark, false, LV_PART_INDICATOR);

  const lv_font_t* big = size >= 150 ? &lv_font_montserrat_40 : size >= 100 ? &lv_font_montserrat_28 : &lv_font_montserrat_16;
  d->value = label(g, "--", big, cText());
  lv_obj_align(d->value, LV_ALIGN_CENTER, 0, size >= 100 ? -8 : -2);
  d->target = label(g, "", size >= 100 ? &lv_font_montserrat_14 : &lv_font_montserrat_14, cMuted());
  lv_obj_align(d->target, LV_ALIGN_CENTER, 0, size >= 100 ? 24 : 14);
  if (size < 100) lv_obj_add_flag(d->target, LV_OBJ_FLAG_HIDDEN);
  d->status = label(g, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(d->status, LV_ALIGN_BOTTOM_MID, 0, 0);
  if (!showStatus || size < 100) lv_obj_add_flag(d->status, LV_OBJ_FLAG_HIDDEN);
  return g;
}

void heatGaugeSet(lv_obj_t* g, float cur, float target, int maxC) {
  GaugeData* d = (GaugeData*)lv_obj_get_user_data(g);
  if (d->maxC != maxC) {
    d->maxC = maxC;
    lv_arc_set_range(d->arc, 0, maxC);
  }
  int c = std::isnan(cur) ? 0 : (int)lroundf(cur);
  lv_arc_set_value(d->arc, c > maxC ? maxC : c);
  lv_color_t col = tempColor(cur);
  lv_obj_set_style_arc_color(d->arc, col, LV_PART_INDICATOR);
  char b[16];
  if (std::isnan(cur)) snprintf(b, sizeof b, "--");
  else snprintf(b, sizeof b, "%d°", c);
  lv_label_set_text(d->value, b);
  lv_obj_set_style_text_color(d->value, std::isnan(cur) ? cMuted() : cText(), 0);

  bool hasTarget = !std::isnan(target) && target > 0;
  if (hasTarget) {
    int deg = (int)(270.0f * (target > maxC ? maxC : target) / maxC);
    lv_arc_set_angles(d->mark, deg > 2 ? deg - 2 : 0, deg + 2);
    lv_obj_remove_flag(d->mark, LV_OBJ_FLAG_HIDDEN);
    snprintf(b, sizeof b, "target %d°", (int)lroundf(target));
    lv_label_set_text(d->target, b);
  } else {
    lv_obj_add_flag(d->mark, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(d->target, "heater off");
  }

  bool heating = isHeating(cur, target);
  bool cooling = !hasTarget && !std::isnan(cur) && cur > 50;
  if (heating) {
    lv_label_set_text(d->status, LV_SYMBOL_UP " Heating");
    lv_obj_set_style_text_color(d->status, cAmber(), 0);
  } else if (hasTarget) {
    lv_label_set_text(d->status, LV_SYMBOL_OK " At temp");
    lv_obj_set_style_text_color(d->status, cGreen(), 0);
  } else if (cooling) {
    lv_label_set_text(d->status, LV_SYMBOL_DOWN " Cooling");
    lv_obj_set_style_text_color(d->status, lv_color_hex(0x60A5FA), 0);
  } else {
    lv_label_set_text(d->status, "Idle");
    lv_obj_set_style_text_color(d->status, cMuted(), 0);
  }

  // breathing indicator while heating
  bool running = lv_obj_has_flag(d->arc, LV_OBJ_FLAG_USER_1);
  if (heating && !running) {
    lv_obj_add_flag(d->arc, LV_OBJ_FLAG_USER_1);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, d->arc);
    lv_anim_set_exec_cb(&a, arcOpaExec);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_40);
    lv_anim_set_duration(&a, 600);
    lv_anim_set_playback_duration(&a, 600);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
  } else if (!heating && running) {
    lv_obj_remove_flag(d->arc, LV_OBJ_FLAG_USER_1);
    lv_anim_delete(d->arc, arcOpaExec);
    lv_obj_set_style_arc_opa(d->arc, LV_OPA_COVER, LV_PART_INDICATOR);
  }
}

// ---------------------------------------------------------------- temp chip
lv_obj_t* tempChip(lv_obj_t* parent, const char* name, int w, int h) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_set_size(c, w, h);
  lv_obj_set_style_bg_color(c, cCard2(), 0);
  lv_obj_set_style_border_width(c, 2, 0);
  lv_obj_set_style_border_color(c, cCard2(), 0);
  lv_obj_set_style_radius(c, 10, 0);
  lv_obj_set_style_pad_all(c, 6, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  label(c, name, &lv_font_montserrat_14, cMuted());                 // child 0
  lv_obj_t* v = label(c, "--", &lv_font_montserrat_16, cText());     // child 1
  lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t* arrow = label(c, LV_SYMBOL_UP, &lv_font_montserrat_14, cAmber());  // child 2
  lv_obj_align(arrow, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_add_flag(arrow, LV_OBJ_FLAG_HIDDEN);
  return c;
}

void tempChipSet(lv_obj_t* chip, float cur, float target) {
  lv_obj_t* v = lv_obj_get_child(chip, 1);
  lv_obj_t* arrow = lv_obj_get_child(chip, 2);
  lv_label_set_text(v, fmtTempPair(cur, target).c_str());
  lv_obj_set_style_text_color(v, std::isnan(cur) ? cMuted() : tempColor(cur), 0);
  bool heating = isHeating(cur, target);
  bool cooling = (std::isnan(target) || target <= 0) && !std::isnan(cur) && cur > 50;
  lv_obj_set_style_border_color(chip, heating ? cAmber() : cCard2(), 0);
  if (heating || cooling) {
    lv_label_set_text(arrow, heating ? LV_SYMBOL_UP : LV_SYMBOL_DOWN);
    lv_obj_set_style_text_color(arrow, heating ? cAmber() : lv_color_hex(0x60A5FA), 0);
    lv_obj_remove_flag(arrow, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(arrow, LV_OBJ_FLAG_HIDDEN);
  }
  pulse(arrow, heating || cooling, heating ? 800 : 1600);
}

}  // namespace ui

namespace ui {
// ---------------------------------------------------------------- light bulb
// Round lamp with rays: warm glow fades in when switched on and breathes
// softly while on; grey and still when off.
namespace {
struct BulbData {
  lv_obj_t *lamp, *rays[8];
  int state = -2;   // -2 never set
};
void bulbGlowExec(void* var, int32_t v) {
  lv_obj_t* lamp = (lv_obj_t*)var;
  lv_obj_set_style_shadow_width(lamp, 0 /* no shadows: costly to draw */, 0);
  lv_obj_set_style_shadow_opa(lamp, (lv_opa_t)(v * 6 > 255 ? 255 : v * 6), 0);
}
void bulbRayExec(void* var, int32_t v) {
  BulbData* d = (BulbData*)lv_obj_get_user_data((lv_obj_t*)var);
  for (lv_obj_t* r : d->rays) lv_obj_set_style_opa(r, (lv_opa_t)v, 0);
}
}  // namespace

lv_obj_t* lightBulb(lv_obj_t* parent, int size) {
  lv_obj_t* b = box(parent, size, size);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
  BulbData* d = new BulbData();
  lv_obj_set_user_data(b, d);
  lv_obj_add_event_cb(b, [](lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
    BulbData* bd = (BulbData*)lv_obj_get_user_data(o);
    lv_anim_delete(bd->lamp, bulbGlowExec);
    lv_anim_delete(o, bulbRayExec);
    delete bd;
  }, LV_EVENT_DELETE, nullptr);
  int lampD = size * 46 / 100;
  int c = size / 2;
  for (int i = 0; i < 8; i++) {
    float a = i * 0.7854f;
    int rl = size / 7 > 3 ? size / 7 : 3, rw = size / 16 > 2 ? size / 16 : 2;
    float r = lampD / 2.0f + size * 0.12f;
    lv_obj_t* ray = lv_obj_create(b);
    lv_obj_remove_style_all(ray);
    lv_obj_set_size(ray, rw, rl);
    lv_obj_set_style_bg_color(ray, lv_color_hex(0xFBBF24), 0);
    lv_obj_set_style_bg_opa(ray, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ray, rw, 0);
    lv_obj_set_pos(ray, c + (int)(r * sinf(a)) - rw / 2, c - (int)(r * cosf(a)) - rl / 2);
    lv_obj_set_style_transform_pivot_x(ray, rw / 2, 0);
    lv_obj_set_style_transform_pivot_y(ray, rl / 2, 0);
    lv_obj_set_style_transform_rotation(ray, i * 450, 0);
    lv_obj_set_style_opa(ray, LV_OPA_0, 0);
    d->rays[i] = ray;
  }
  d->lamp = lv_obj_create(b);
  lv_obj_remove_style_all(d->lamp);
  lv_obj_set_size(d->lamp, lampD, lampD);
  lv_obj_center(d->lamp);
  lv_obj_set_style_radius(d->lamp, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(d->lamp, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(d->lamp, cCard2(), 0);
  lv_obj_set_style_border_width(d->lamp, 2, 0);
  lv_obj_set_style_border_color(d->lamp, cMuted(), 0);
  lv_obj_set_style_shadow_color(d->lamp, lv_color_hex(0xFBBF24), 0);
  lv_obj_set_style_shadow_spread(d->lamp, 2, 0);
  return b;
}

void lightBulbSet(lv_obj_t* bulb, int on) {
  BulbData* d = (BulbData*)lv_obj_get_user_data(bulb);
  if (!d || d->state == on) return;
  bool first = d->state == -2;
  d->state = on;
  lv_anim_delete(d->lamp, bulbGlowExec);
  lv_anim_delete(bulb, bulbRayExec);
  int size = lv_obj_get_width(d->lamp);
  if (on == 1) {
    lv_obj_set_style_bg_color(d->lamp, lv_color_hex(0xFDE68A), 0);
    lv_obj_set_style_border_color(d->lamp, lv_color_hex(0xF59E0B), 0);
    // burst in, then breathe
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, d->lamp);
    lv_anim_set_exec_cb(&a, bulbGlowExec);
    lv_anim_set_values(&a, size / 3, size);
    lv_anim_set_duration(&a, 1300);
    lv_anim_set_playback_duration(&a, 1300);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
    lv_anim_t r;
    lv_anim_init(&r);
    lv_anim_set_var(&r, bulb);
    lv_anim_set_exec_cb(&r, bulbRayExec);
    lv_anim_set_values(&r, first ? 255 : 0, 255);
    lv_anim_set_duration(&r, 350);
    lv_anim_start(&r);
  } else {
    lv_obj_set_style_bg_color(d->lamp, cCard2(), 0);
    lv_obj_set_style_border_color(d->lamp, cMuted(), 0);
    bulbGlowExec(d->lamp, 0);
    lv_anim_t r;
    lv_anim_init(&r);
    lv_anim_set_var(&r, bulb);
    lv_anim_set_exec_cb(&r, bulbRayExec);
    lv_anim_set_values(&r, first || on < 0 ? 0 : 255, 0);
    lv_anim_set_duration(&r, 250);
    lv_anim_start(&r);
  }
}


// ---------------------------------------------------------------- spool (in use)
namespace {
struct SpoolData { lv_obj_t *rim, *hub, *spokes[3]; int spinning = -1; int32_t angle = 0; int size = 0; };
void spoolExec(void* var, int32_t v) {
  lv_obj_t* o = (lv_obj_t*)var;
  SpoolData* d = (SpoolData*)lv_obj_get_user_data(o);
  d->angle = v;
  int sz = d->size, c = sz / 2;   // stored size: layout may not have run yet
  float r = sz * 0.17f;
  int dot = sz / 8 > 3 ? sz / 8 : 3;
  for (int i = 0; i < 3; i++) {
    float a = v * 0.0174533f + i * 2.0944f;
    lv_obj_set_pos(d->spokes[i], c + (int)(r * cosf(a)) - dot / 2, c + (int)(r * sinf(a)) - dot / 2);
  }
}
}  // namespace

lv_obj_t* spoolSpin(lv_obj_t* parent, int size) {
  lv_obj_t* o = box(parent, size, size);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  SpoolData* d = new SpoolData();
  d->size = size;
  lv_obj_set_user_data(o, d);
  lv_obj_add_event_cb(o, [](lv_event_t* e) {
    lv_obj_t* t = (lv_obj_t*)lv_event_get_target(e);
    lv_anim_delete(t, spoolExec);
    delete (SpoolData*)lv_obj_get_user_data(t);
  }, LV_EVENT_DELETE, nullptr);
  d->rim = lv_obj_create(o);
  lv_obj_remove_style_all(d->rim);
  lv_obj_set_size(d->rim, size, size);
  lv_obj_set_style_radius(d->rim, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(d->rim, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(d->rim, cMuted(), 0);
  lv_obj_set_style_border_width(d->rim, 2, 0);
  lv_obj_set_style_border_color(d->rim, lv_color_hex(0x0b0c0e), 0);
  d->hub = lv_obj_create(o);
  lv_obj_remove_style_all(d->hub);
  lv_obj_set_size(d->hub, size * 46 / 100, size * 46 / 100);
  lv_obj_center(d->hub);
  lv_obj_set_style_radius(d->hub, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(d->hub, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(d->hub, lv_color_hex(0x1b1f24), 0);
  int dot = size / 8 > 3 ? size / 8 : 3;
  for (int i = 0; i < 3; i++) {
    d->spokes[i] = lv_obj_create(o);
    lv_obj_remove_style_all(d->spokes[i]);
    lv_obj_set_size(d->spokes[i], dot, dot);
    lv_obj_set_style_radius(d->spokes[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d->spokes[i], LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(d->spokes[i], lv_color_hex(0xd1d5db), 0);
  }
  spoolExec(o, 0);
  return o;
}

void spoolSpinSet(lv_obj_t* spool, lv_color_t color, bool spinning) {
  SpoolData* d = (SpoolData*)lv_obj_get_user_data(spool);
  if (!d) return;
  lv_obj_set_style_bg_color(d->rim, color, 0);
  if ((int)spinning == d->spinning) return;
  d->spinning = spinning;
  lv_anim_delete(spool, spoolExec);
  if (!spinning) return;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, spool);
  lv_anim_set_exec_cb(&a, spoolExec);
  lv_anim_set_values(&a, d->angle, d->angle + 360);
  lv_anim_set_duration(&a, 2600);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&a);
}
}  // namespace ui
