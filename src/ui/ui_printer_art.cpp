// Printer illustration for the Home screen, drawn (not a photo) per model
// family: enclosed (P1S / X1 / P2S, wider H2 / X2D), open bed-slinger (A1 / A2L),
// A1 mini (single column) and P1P (open cube). Chamber light, bed and nozzle
// heat, and toolhead motion follow the live printer state.
#include <cmath>
#include <cstring>

#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
enum class Family { Enclosed, Wide, Slinger, Mini, Cube };

// Look of each model inside its family (our own drawing; proportions and features, no logos).
struct Look {
  uint32_t bodyTop, bodyBot;   // panel colours
  uint32_t frame;              // door frame / trims
  int screenPos;               // 0 top-left, 1 bottom-left, 2 top-right, 3 base-right
  int screenW;                 // % of body width
  int nozzles;                 // 1 or 2 (H2D / X2D)
  bool toolDock;               // H2C tool changer rack
  bool topVent;                // X1E filter / H2 exhaust
  bool lidar;                  // X1 micro lidar next to the nozzle
  bool tall;                   // H2S has the tallest build volume
  bool spool;                  // A-series spool holder on top
};

Look lookOf(const char* m) {
  //            bodyTop   bodyBot   frame    scr w  noz  dock   vent   lidar  tall   spool
  // from product photos: X1C silver sides + black front, X1E graphite, P1S all dark; screen top-left on all of them
  if (!strcmp(m, "X1C")) return {0xd6d9dc, 0x9a9fa5, 0x15171a, 0, 20, 1, false, false, true,  false, false};
  if (!strcmp(m, "X1E")) return {0x6b7076, 0x3d4146, 0x15171a, 0, 20, 1, false, true,  true,  false, false};
  if (!strcmp(m, "P1S")) return {0x4a4f56, 0x23272b, 0x111316, 0, 16, 1, false, false, false, false, false};
  if (!strcmp(m, "P2S")) return {0x3b3f45, 0x16181b, 0x0e0f11, 0, 24, 1, false, false, false, false, false};
  if (!strcmp(m, "H2D") || !strcmp(m, "H2D Pro"))
                         return {0xe3e6e9, 0xaab0b6, 0x1f2226, 2, 20, 2, false, true,  false, false, false};
  if (!strcmp(m, "H2S")) return {0xe3e6e9, 0xaab0b6, 0x1f2226, 2, 20, 1, false, true,  false, true,  false};
  if (!strcmp(m, "H2C")) return {0xe3e6e9, 0xaab0b6, 0x1f2226, 2, 20, 1, true,  true,  false, false, false};
  if (!strcmp(m, "X2D")) return {0x3b3f45, 0x1d2024, 0x101214, 2, 20, 2, false, true,  true,  false, false};
  if (!strcmp(m, "A1 mini")) return {0xeef0f2, 0xb8bec4, 0x2b2f35, 3, 18, 1, false, false, false, false, true};
  if (!strcmp(m, "A1") || !strcmp(m, "A2L"))
                         return {0xeef0f2, 0xb8bec4, 0x2b2f35, 3, 16, 1, false, false, false, false, true};
  // Klipper machines: Fused OS (orange trim, toolchanger dock) and a generic enclosed CoreXY
  if (!strcmp(m, "Fused OS")) return {0x2f3238, 0x15171a, 0xF97316, 1, 18, 1, true, true, false, false, false};
  if (!strcmp(m, "Klipper")) return {0x3a3d42, 0x1a1c1f, 0x0e0f11, 1, 16, 1, false, false, false, false, false};
  if (!strcmp(m, "P1P")) return {0x34383e, 0x1d2024, 0x2b2f35, 0, 16, 1, false, false, false, false, false};
  return {0x5a6068, 0x2b2f35, 0x1a1c20, 1, 16, 1, false, false, false, false, false};
}

struct ArtData {
  uint32_t sig = 0xFFFFFFFF;   // last state drawn (printerArtSet repaints only on change)
  Family fam = Family::Enclosed;
  Look look{};
  lv_obj_t* nozzle2 = nullptr;
  int w = 0, h = 0;
  lv_obj_t *glass = nullptr, *glow = nullptr, *bed = nullptr, *head = nullptr, *nozzle = nullptr, *led = nullptr,
           *screen = nullptr;
  int headMinX = 0, headMaxX = 0, headY = 0;
  int bedMinX = 0, bedMaxX = 0, bedY = 0;
  float phase = 0;
  bool moving = false;
  lv_timer_t* timer = nullptr;
};

Family familyOf(const char* m) {
  if (!strncmp(m, "H2", 2) || !strcmp(m, "X2D")) return Family::Wide;
  if (!strcmp(m, "A1 mini")) return Family::Mini;
  if (!strcmp(m, "A1") || !strcmp(m, "A2L")) return Family::Slinger;
  if (!strcmp(m, "P1P")) return Family::Cube;
  return Family::Enclosed;   // also Fused OS / Klipper CoreXY machines
}

lv_obj_t* part(lv_obj_t* p, int x, int y, int w, int h, uint32_t col, int r = 4, lv_opa_t opa = LV_OPA_COVER) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(col), 0);
  lv_obj_set_style_bg_opa(o, opa, 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

void shade(lv_obj_t* o, uint32_t top, uint32_t bottom) {
  lv_obj_set_style_bg_color(o, lv_color_hex(top), 0);
  lv_obj_set_style_bg_grad_color(o, lv_color_hex(bottom), 0);
  lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
}

// toolhead: body + cooling fan face + nozzle
void toolhead(lv_obj_t* p, ArtData* d, int x, int y, int s) {
  bool dual = d->look.nozzles == 2;
  int w = dual ? s * 3 / 2 : s;
  d->head = part(p, x, y, w, s * 5 / 4, 0x2c3036, s / 5);
  bool light = d->look.bodyTop > 0xc00000;   // white printers get a light toolhead cover
  shade(d->head, light ? 0xf2f3f5 : 0x3a3f46, light ? 0xb9bec4 : 0x23262b);
  lv_obj_t* fan = part(d->head, w / 2 - s * 3 / 10, s / 4, s * 3 / 5, s * 3 / 5, 0x15171a, LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(fan, 1, 0);
  lv_obj_set_style_border_color(fan, lv_color_hex(0x4b525c), 0);
  for (int k = 0; k < 3; k++)   // fan blades
    part(fan, s * 3 / 10 - 1, 2 + k * (s / 6), 2, s / 8, 0x3a3f46, 1);
  if (d->look.lidar) part(d->head, w - 5, s * 5 / 4 - 8, 3, 5, 0x22c55e, 1);   // lidar window
  if (dual) {
    d->nozzle = part(p, x + w / 4 - 3, y + s * 5 / 4, 6, s / 3, 0xd4a24a, 2);
    d->nozzle2 = part(p, x + w * 3 / 4 - 3, y + s * 5 / 4 - 3, 6, s / 3, 0xd4a24a, 2);   // right nozzle lifted
  } else {
    d->nozzle = part(p, x + w / 2 - 3, y + s * 5 / 4, 6, s / 3, 0xd4a24a, 2);
  }
}

void spoolOnTop(lv_obj_t* p, int cx, int cy, int r) {
  lv_obj_t* sp = part(p, cx - r, cy - r, 2 * r, 2 * r, 0x2b2f35, LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(sp, r / 3, 0);
  lv_obj_set_style_border_color(sp, lv_color_hex(0x3b82f6), 0);   // filament wound on it
  part(sp, r - 3, r - 3, 6, 6, 0xd5d9dd, LV_RADIUS_CIRCLE);
}

void build(lv_obj_t* v, ArtData* d) {
  int W = d->w, H = d->h;
  // floor shadow
  lv_obj_t* sh = part(v, W / 10, H - 12, W * 8 / 10, 10, 0x000000, LV_RADIUS_CIRCLE, LV_OPA_40);
  lv_obj_set_style_shadow_width(sh, 0 /* no shadows: costly to draw */, 0);
  lv_obj_set_style_shadow_opa(sh, LV_OPA_50, 0);
  switch (d->fam) {
    case Family::Enclosed:
    case Family::Wide: {
      const Look& L = d->look;
      bool wide = d->fam == Family::Wide;
      int bw = wide ? W * 92 / 100 : W * 74 / 100, bh = H * (L.tall ? 90 : 86) / 100;
      int bx = (W - bw) / 2, by = H - 14 - bh;
      lv_obj_t* body = part(v, bx, by, bw, bh, L.bodyTop, wide ? 16 : 10);
      shade(body, L.bodyTop, L.bodyBot);
      lv_obj_set_style_border_width(body, 1, 0);
      lv_obj_set_style_border_color(body, lv_color_hex(L.frame), 0);
      // glass top lid (seen edge-on) and the vent strip on H2 / X1E
      lv_obj_t* lid = part(v, bx + 4, by + 3, bw - 8, 7, 0x0e1013, 4, LV_OPA_70);
      lv_obj_set_style_border_width(lid, 1, 0);
      lv_obj_set_style_border_color(lid, lv_color_hex(0x5b6168), 0);
      if (L.topVent)
        for (int k = 0; k < 6; k++) part(v, bx + bw / 2 - 30 + k * 10, by + 5, 6, 2, 0x8b9197, 1);
      if (L.screenPos == 0) {   // X1 / P1: black front bar along the top carries the screen
        lv_obj_t* fb = part(v, bx + 3, by + 10, bw - 6, bh * 15 / 100, L.frame, 6);
        (void)fb;
      }
      // door: black frame around tinted glass, full height on H2, below the screen bar on X1/P1
      int top = L.screenPos == 0 ? by + bh * 18 / 100 : by + bh * 10 / 100;
      int bottom = L.screenPos == 1 ? by + bh * 84 / 100 : by + bh - 10;
      int gx = bx + bw / 14, gw = bw - bw / 7, gy = top, gh = bottom - top;
      if (L.screenPos == 2) gw = bw - bw / 7 - bw / 6;   // H2: screen column on the right
      lv_obj_t* frame = part(v, gx - 3, gy - 3, gw + 6, gh + 6, L.frame, wide ? 12 : 8);
      (void)frame;
      d->glass = part(v, gx, gy, gw, gh, 0x15181c, wide ? 10 : 6);
      shade(d->glass, 0x1d2228, 0x0b0d10);
      d->glow = part(d->glass, 0, 0, gw, gh * 6 / 10, 0xffd28a, 8, LV_OPA_0);
      lv_obj_set_style_bg_grad_color(d->glow, lv_color_hex(0x15181c), 0);
      lv_obj_set_style_bg_grad_dir(d->glow, LV_GRAD_DIR_VER, 0);
      // inside: carbon rods (CoreXY), toolhead, bed on two Z rods, purge chute at back left
      part(d->glass, 6, gh / 5, gw - 12, 3, 0x2e3338, 1);
      part(d->glass, 6, gh / 5 + 5, gw - 12, 2, 0x22262b, 1);
      int s = wide ? 22 : 20;
      d->headMinX = 10;
      d->headMaxX = gw - 10 - (L.nozzles == 2 ? s * 3 / 2 : s);
      d->headY = gh / 5 - 4;
      toolhead(d->glass, d, gw / 2 - s / 2, d->headY, s);
      int bedY = gh * (L.tall ? 66 : 70) / 100;
      part(d->glass, gw / 6, bedY + 6, 3, gh - bedY - 6, 0x8b9197, 1);   // Z lead screws
      part(d->glass, gw * 5 / 6 - 3, bedY + 6, 3, gh - bedY - 6, 0x8b9197, 1);
      d->bed = part(d->glass, gw / 10, bedY, gw * 8 / 10, 5, 0x4b525c, 2);
      part(d->glass, gw / 10 + 2, bedY - 2, gw * 8 / 10 - 4, 2, 0x9aa0a6, 1);  // build plate edge
      part(d->glass, 4, gh - 16, 10, 12, 0x2a2e33, 2);                           // purge chute
      if (L.toolDock)   // H2C: rack of parked nozzles on the right wall
        for (int k = 0; k < 3; k++) {
          part(d->glass, gw - 12, gh / 3 + k * 14, 8, 10, 0x3a3f46, 2);
          part(d->glass, gw - 9, gh / 3 + k * 14 + 10, 3, 4, 0xd4a24a, 1);
        }
      // reflection + handle
      lv_obj_t* hl = part(d->glass, gw / 6, 4, gw / 10, gh - 8, 0xffffff, 3, LV_OPA_10);
      lv_obj_set_style_transform_skew_x(hl, 12, 0);
      part(v, gx + gw - 7, gy + gh / 3, 3, gh / 3, 0x8b9197, 2);
      // screen
      int sw = bw * L.screenW / 100, sh = sw * 6 / 10;
      int sx = L.screenPos == 2 ? bx + bw - bw / 14 - bw / 6 + (bw / 6 - sw) / 2 + 2 : bx + bw / 12;
      int sy = L.screenPos == 0 ? by + bh * 5 / 100 + 4 : L.screenPos == 1 ? by + bh * 86 / 100 : by + bh * 14 / 100;
      if (L.screenPos == 2) { sw = bw / 7; sh = sw * 13 / 10; }   // H2: portrait-ish panel
      d->screen = part(v, sx, sy, sw, sh, 0x0b0c0e, 3);
      lv_obj_set_style_border_width(d->screen, 2, 0);
      lv_obj_set_style_border_color(d->screen, lv_color_hex(L.frame), 0);
      if (L.screenPos == 2) {   // H2 side column: dark window below the screen
        lv_obj_t* win = part(v, sx, sy + sh + 8, sw, bh * 45 / 100, 0x15181c, 4);
        lv_obj_set_style_border_width(win, 2, 0);
        lv_obj_set_style_border_color(win, lv_color_hex(L.frame), 0);
      }
      d->led = part(v, bx + bw / 3, by + bh - 7, bw / 3, 3, 0x22c55e, 2, LV_OPA_60);
      break;
    }
    case Family::Cube: {   // P1P: open black frame, no panels
      int bw = W * 70 / 100, bh = H * 84 / 100, bx = (W - bw) / 2, by = H - 14 - bh;
      uint32_t fr = 0x2b2f35;
      part(v, bx, by, 8, bh, fr, 2);
      part(v, bx + bw - 8, by, 8, bh, fr, 2);
      part(v, bx, by, bw, 8, fr, 2);
      part(v, bx, by + bh - 10, bw, 10, fr, 2);
      part(v, bx + 8, by + bh / 6, bw - 16, 4, 0x4b525c, 2);
      int s = 22;
      d->headMinX = bx + 12;
      d->headMaxX = bx + bw - 12 - s;
      d->headY = by + bh / 6 + 4;
      toolhead(v, d, bx + bw / 2 - s / 2, d->headY, s);
      d->bed = part(v, bx + bw / 8, by + bh * 70 / 100, bw * 3 / 4, 6, 0x4b525c, 2);
      d->screen = part(v, bx + 12, by + 10, bw / 6, 14, 0x0b0c0e, 3);
      part(v, bx + bw - 30, by - 10, 4, 12, 0x2b2f35, 1);   // spool holder on the back
      spoolOnTop(v, bx + bw - 22, by - 12, 8);
      for (int cx : {bx - 2, bx + bw - 10})
        for (int cy : {by - 2, by + bh - 12}) part(v, cx, cy, 12, 12, 0x15171a, 3);   // corner blocks
      part(v, bx + bw / 6, by + bh * 70 / 100 + 6, 3, bh * 30 / 100 - 16, 0x8b9197, 1);
      part(v, bx + bw * 5 / 6, by + bh * 70 / 100 + 6, 3, bh * 30 / 100 - 16, 0x8b9197, 1);
      break;
    }
    case Family::Slinger:
    case Family::Mini: {
      bool mini = d->fam == Family::Mini;
      int bw = W * (mini ? 64 : 82) / 100, bx = (W - bw) / 2, baseY = H - 34;
      // base
      lv_obj_t* base = part(v, bx, baseY, bw, 22, 0xc9ced4, 8);
      shade(base, d->look.bodyTop, d->look.bodyBot);
      part(v, bx + 8, baseY + 18, bw - 16, 2, 0x2b2f35, 1);   // rubber feet line
      d->screen = part(v, bx + bw - bw / 4, baseY + 5, bw / 6, 11, 0x0b0c0e, 2);
      // moving bed (Y)
      d->bedMinX = bx + 10;
      d->bedMaxX = bx + bw - 10 - bw * 6 / 10;
      d->bedY = baseY - 10;
      d->bed = part(v, bx + bw / 5, d->bedY, bw * 6 / 10, 7, 0x3a3f46, 2);
      int top = 18;
      if (mini) {   // single column on the left, cantilever X arm
        lv_obj_t* col = part(v, bx + 6, top, 14, baseY - top, 0xc9ced4, 4);
        shade(col, 0xe1e4e8, 0xa7adb3);
        part(v, bx + 6, top + (baseY - top) / 4, bw - 6, 7, 0x4b525c, 3);
        spoolOnTop(v, bx + 13, top - 2, 9);
        d->headY = top + (baseY - top) / 4 + 7;
        d->headMinX = bx + 24;
        d->headMaxX = bx + bw - 26;
      } else {      // gantry arch
        lv_obj_t* l = part(v, bx + 4, top, 14, baseY - top, 0xc9ced4, 4);
        lv_obj_t* r = part(v, bx + bw - 18, top, 14, baseY - top, 0xc9ced4, 4);
        shade(l, 0xe1e4e8, 0xa7adb3);
        shade(r, 0xe1e4e8, 0xa7adb3);
        part(v, bx + 4, top, bw - 8, 10, 0xb0b5bb, 4);
        part(v, bx + 18, top + (baseY - top) / 3, bw - 36, 7, 0x4b525c, 3);
        spoolOnTop(v, bx + 11, top - 4, 9);
        part(v, bx + bw - 18, top + 10, 4, (baseY - top) / 3, 0x2b2f35, 2);   // cable chain
        d->headY = top + (baseY - top) / 3 + 7;
        d->headMinX = bx + 22;
        d->headMaxX = bx + bw - 44;
      }
      toolhead(v, d, (d->headMinX + d->headMaxX) / 2, d->headY, 22);
      break;
    }
  }
}

void tick(lv_timer_t* t) {
  lv_obj_t* v = (lv_obj_t*)lv_timer_get_user_data(t);
  ArtData* d = (ArtData*)lv_obj_get_user_data(v);
  if (!d || !d->head || !d->moving) return;
  if (!motionOn()) return;   // Animations off: no moving parts (each step repaints)
  d->phase += 0.045f;
  float k = (sinf(d->phase) + 1) / 2;   // smooth back-and-forth
  int hx = d->headMinX + (int)((d->headMaxX - d->headMinX) * k);
  lv_obj_set_x(d->head, hx);
  int hw = lv_obj_get_width(d->head);
  if (d->nozzle2) {
    lv_obj_set_x(d->nozzle, hx + hw / 4 - 3);
    lv_obj_set_x(d->nozzle2, hx + hw * 3 / 4 - 3);
  } else {
    lv_obj_set_x(d->nozzle, hx + hw / 2 - 3);
  }
  if ((d->fam == Family::Slinger || d->fam == Family::Mini) && d->bed) {
    float b = (sinf(d->phase * 0.37f) + 1) / 2;
    lv_obj_set_x(d->bed, d->bedMinX + (int)((d->bedMaxX - d->bedMinX) * b));
  }
}
}  // namespace

lv_obj_t* printerArt(lv_obj_t* parent, int w, int h, const char* model) {
  lv_obj_t* v = lv_obj_create(parent);
  lv_obj_remove_style_all(v);
  lv_obj_set_size(v, w, h);
  lv_obj_remove_flag(v, LV_OBJ_FLAG_SCROLLABLE);
  ArtData* d = new ArtData();
  d->w = w;
  d->h = h;
  d->fam = familyOf(model ? model : "");
  d->look = lookOf(model ? model : "");
  lv_obj_set_user_data(v, d);
  build(v, d);
  d->timer = lv_timer_create(tick, 80, v);   // 12 fps is enough for a hint of motion
  lv_obj_add_event_cb(v, [](lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
    ArtData* ad = (ArtData*)lv_obj_get_user_data(o);
    if (ad && ad->timer) lv_timer_delete(ad->timer);
    delete ad;
    lv_obj_set_user_data(o, nullptr);
  }, LV_EVENT_DELETE, nullptr);
  return v;
}

void printerArtSet(lv_obj_t* v, const PrinterState& s) {
  ArtData* d = (ArtData*)lv_obj_get_user_data(v);
  if (!d) return;
  {   // called twice a second: skip unless something visible changed (style changes repaint the whole picture)
    float b0 = std::isnan(s.bed) ? 25 : s.bed, n0 = std::isnan(s.nozzle) ? 25 : s.nozzle;
    bool busy0 = s.job() == JobState::Running || stageIsBusy(s.stage);
    uint32_t sig = (uint32_t)(s.chamberLight == 1) | (uint32_t)busy0 << 1 | (uint32_t)s.hasError() << 2 |
                   ((uint32_t)(b0 / 5) & 0xFF) << 8 | ((uint32_t)(n0 / 5) & 0xFF) << 16;
    if (sig == d->sig) return;
    d->sig = sig;
  }
  bool light = s.chamberLight == 1;
  if (d->glow) lv_obj_set_style_bg_opa(d->glow, light ? LV_OPA_40 : LV_OPA_0, 0);
  if (d->glass) {
    lv_obj_set_style_shadow_color(d->glass, lv_color_hex(0xffd28a), 0);
    lv_obj_set_style_shadow_width(d->glass, 0 /* no shadows: costly to draw */, 0);
    lv_obj_set_style_shadow_opa(d->glass, light ? LV_OPA_30 : LV_OPA_0, 0);
  }
  float bed = std::isnan(s.bed) ? 25 : s.bed, noz = std::isnan(s.nozzle) ? 25 : s.nozzle;
  if (d->bed) lv_obj_set_style_bg_color(d->bed, bed > 40 ? tempColor(bed) : lv_color_hex(0x4b525c), 0);
  if (d->nozzle) {
    lv_obj_set_style_bg_color(d->nozzle, noz > 60 ? tempColor(noz) : lv_color_hex(0xd4a24a), 0);
    lv_obj_set_style_shadow_color(d->nozzle, tempColor(noz), 0);
    lv_obj_set_style_shadow_width(d->nozzle, 0 /* no shadows: costly to draw */, 0);
  }
  if (d->nozzle2) {
    lv_obj_set_style_bg_color(d->nozzle2, lv_color_hex(0xd4a24a), 0);   // the parked (lifted) nozzle
  }
  bool busy = s.job() == JobState::Running || stageIsBusy(s.stage);
  d->moving = busy;
  if (d->led) {
    lv_color_t c = s.hasError() ? cRed() : busy ? cBlue() : cGreen();
    lv_obj_set_style_bg_color(d->led, c, 0);
  }
  if (d->screen) lv_obj_set_style_bg_color(d->screen, lv_color_hex(busy ? 0x1d4ed8 : 0x0b0c0e), 0);
}

}  // namespace ui
