// Filament path diagram (Bambu Studio device-page style): every AMS slot and
// the external spool on top, a feed line ("road") down from each slot to a
// common line into the toolhead. The route from the active slot is drawn in
// the filament colour with moving flow while loading, unloading or printing.
#include <cmath>
#include <cstdio>

#include "ams_info.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
constexpr int kMaxSlots = 20;

struct PathData {
  int w = 0, h = 0;
  bool compact = false;
  int slots = 0;
  int trayOf[kMaxSlots];            // tray index per drawn slot (ams*4+slot, HT id, 254)
  int x[kMaxSlots];                 // road x per slot
  lv_obj_t* tile[kMaxSlots];
  lv_obj_t* tileLbl[kMaxSlots];
  lv_obj_t* road[kMaxSlots];
  lv_point_precise_t roadPts[kMaxSlots][2];
  lv_obj_t *bus = nullptr, *down = nullptr, *active = nullptr, *head = nullptr, *nozzle = nullptr, *glow = nullptr;
  lv_obj_t* nozzle2 = nullptr;
  lv_point_precise_t busPts[2], downPts[2], actPts[4];
  int actN = 0;
  lv_obj_t* dots[5];
  int busY = 0, exX = 0, exTop = 0;
  uint32_t layoutSig = 0;
  float phase = 0;
  int flow = 0;                     // +1 feeding, -1 pulling back, 0 still
  lv_timer_t* timer = nullptr;
};

lv_obj_t* rectObj(lv_obj_t* p, int x, int y, int w, int h, lv_color_t c, int r) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

lv_obj_t* lineObj(lv_obj_t* p, int width, lv_color_t c) {
  lv_obj_t* l = lv_line_create(p);
  lv_obj_set_style_line_width(l, width, 0);
  lv_obj_set_style_line_color(l, c, 0);
  lv_obj_set_style_line_rounded(l, true, 0);
  return l;
}

const AmsTray* trayFor(const PrinterState& s, int idx) {
  if (idx == 254) return &s.external;
  for (const AmsUnit& u : s.ams) {
    if (u.id >= 128 && idx == u.id) return &u.trays[0];
    if (u.id < 128 && idx >= 0 && idx < 128 && idx / 4 == u.id) return &u.trays[idx % 4];
  }
  return nullptr;
}

void layout(lv_obj_t* view, PathData* d, const PrinterState& s, int nozzles) {
  lv_obj_clean(view);
  d->slots = 0;
  // slots in order: AMS units, then external
  std::vector<std::pair<int, std::string>> list;   // tray index, label
  for (size_t i = 0; i < s.ams.size(); i++) {
    const AmsUnit& u = s.ams[i];
    int n = amsCaps(u.kind).slots;
    std::string un = amsUnitName(s, (int)i);
    for (int k = 0; k < n; k++) list.push_back({trayIndex(u.id, k), n > 1 ? un + std::to_string(k + 1) : un});
  }
  list.push_back({254, "Ext"});
  if ((int)list.size() > kMaxSlots) list.resize(kMaxSlots);
  int n = (int)list.size();
  int gapUnits = 0;
  for (size_t i = 1; i < list.size(); i++)   // same rule as the placement loop below (ext included)
    if (list[i].first == 254 || list[i].first / 4 != list[i - 1].first / 4 || list[i].first >= 128) gapUnits++;
  int unitGap = d->compact ? 6 : 12;
  int tw = (d->w - (n - 1) * 4 - gapUnits * unitGap - 8) / n;
  int maxTw = d->compact ? 26 : 56;
  if (tw > maxTw) tw = maxTw;
  int th = d->compact ? tw : tw + 18;
  int total = n * tw + (n - 1) * 4 + gapUnits * unitGap + 8;
  int x = (d->w - total) / 2;
  int tileY = 0;
  d->busY = d->compact ? th + 10 : th + 26;
  d->exX = d->w / 2;
  d->exTop = d->busY + (d->compact ? 8 : 30);
  for (int i = 0; i < n; i++) {
    if (i > 0 && (list[i].first == 254 || list[i].first / 4 != list[i - 1].first / 4 || list[i].first >= 128)) x += unitGap;
    if (list[i].first == 254) x += 8;
    d->trayOf[i] = list[i].first;
    d->x[i] = x + tw / 2;
    d->tile[i] = rectObj(view, x, tileY, tw, th, cCard2(), d->compact ? tw / 2 : 10);
    lv_obj_set_style_border_width(d->tile[i], 2, 0);
    lv_obj_set_style_border_color(d->tile[i], cCard2(), 0);
    d->tileLbl[i] = nullptr;
    if (!d->compact) {
      d->tileLbl[i] = label(d->tile[i], list[i].second.c_str(), &lv_font_montserrat_14, cText());
      lv_obj_align(d->tileLbl[i], LV_ALIGN_BOTTOM_MID, 0, -1);
    }
    d->road[i] = lineObj(view, d->compact ? 2 : 4, lv_color_hex(0x3a414b));
    d->roadPts[i][0] = {(float)d->x[i], (float)(tileY + th)};
    d->roadPts[i][1] = {(float)d->x[i], (float)d->busY};
    lv_line_set_points(d->road[i], d->roadPts[i], 2);
    x += tw + 4;
  }
  d->slots = n;
  // common line + down into the toolhead
  int left = d->x[0], right = d->x[n - 1];
  if (d->exX < left) left = d->exX;
  if (d->exX > right) right = d->exX;
  d->bus = lineObj(view, d->compact ? 2 : 4, lv_color_hex(0x3a414b));
  d->busPts[0] = {(float)left, (float)d->busY};
  d->busPts[1] = {(float)right, (float)d->busY};
  lv_line_set_points(d->bus, d->busPts, 2);
  d->down = lineObj(view, d->compact ? 2 : 4, lv_color_hex(0x3a414b));
  d->downPts[0] = {(float)d->exX, (float)d->busY};
  d->downPts[1] = {(float)d->exX, (float)d->exTop};
  lv_line_set_points(d->down, d->downPts, 2);
  // active route (drawn on top)
  d->active = lineObj(view, d->compact ? 4 : 7, cBlue());
  setVisible(d->active, false);
  for (int k = 0; k < 5; k++) {
    int ds = d->compact ? 4 : 6;
    d->dots[k] = rectObj(view, 0, 0, ds, ds, lv_color_white(), ds / 2);
    lv_obj_set_style_bg_opa(d->dots[k], LV_OPA_80, 0);
    setVisible(d->dots[k], false);
  }
  // toolhead: block + nozzle(s) with heat glow
  int hw = d->compact ? 30 : (nozzles > 1 ? 96 : 70), hh = d->compact ? 18 : 46;
  d->head = rectObj(view, d->exX - hw / 2, d->exTop, hw, hh, lv_color_hex(0x2c3239), d->compact ? 5 : 10);
  lv_obj_set_style_border_width(d->head, 2, 0);
  lv_obj_set_style_border_color(d->head, lv_color_hex(0x434a54), 0);
  if (!d->compact) {
    lv_obj_t* g = label(d->head, LV_SYMBOL_SETTINGS, &lv_font_montserrat_20, lv_color_hex(0xc9ced4));
    lv_obj_center(g);
  }
  int nw = d->compact ? 8 : 14, nh = d->compact ? 8 : 16;
  int nx = nozzles > 1 && !d->compact ? d->exX + 22 : d->exX;
  d->glow = rectObj(view, nx - nw, d->exTop + hh - 2, nw * 2, nw * 2, cAmber(), nw);
  lv_obj_set_style_bg_opa(d->glow, LV_OPA_0, 0);
  lv_obj_set_style_shadow_color(d->glow, cAmber(), 0);
  lv_obj_set_style_shadow_width(d->glow, 0 /* no shadows: costly to draw */, 0);
  lv_obj_set_style_shadow_opa(d->glow, LV_OPA_0, 0);
  d->nozzle = rectObj(view, nx - nw / 2, d->exTop + hh, nw, nh, lv_color_hex(0xd4a24a), 3);
  d->nozzle2 = nullptr;
  if (nozzles > 1 && !d->compact) {
    d->nozzle2 = rectObj(view, d->exX - 22 - nw / 2, d->exTop + hh, nw, nh, lv_color_hex(0x8a6a3a), 3);
    lv_obj_t* l = label(view, "L", &lv_font_montserrat_14, cMuted());
    lv_obj_set_pos(l, d->exX - 26, d->exTop + hh + nh + 2);
    lv_obj_t* r = label(view, "R", &lv_font_montserrat_14, cMuted());
    lv_obj_set_pos(r, d->exX + 18, d->exTop + hh + nh + 2);
    // the route enters above the right nozzle
    d->exX = nx;
    d->downPts[0].x = d->downPts[1].x = (float)nx;
    lv_line_set_points(d->down, d->downPts, 2);
  }
}

void pointOn(PathData* d, float f, float& x, float& y) {
  float len = 0, segs[3];
  for (int i = 1; i < d->actN; i++) {
    segs[i - 1] = fabsf(d->actPts[i].x - d->actPts[i - 1].x) + fabsf(d->actPts[i].y - d->actPts[i - 1].y);
    len += segs[i - 1];
  }
  float want = f * len;
  for (int i = 1; i < d->actN; i++) {
    if (want <= segs[i - 1] || i == d->actN - 1) {
      float k = segs[i - 1] > 0 ? (want < segs[i - 1] ? want / segs[i - 1] : 1) : 0;
      x = d->actPts[i - 1].x + (d->actPts[i].x - d->actPts[i - 1].x) * k;
      y = d->actPts[i - 1].y + (d->actPts[i].y - d->actPts[i - 1].y) * k;
      return;
    }
    want -= segs[i - 1];
  }
  x = d->actPts[0].x;
  y = d->actPts[0].y;
}

void animTick(lv_timer_t* t) {
  lv_obj_t* view = (lv_obj_t*)lv_timer_get_user_data(t);
  PathData* d = (PathData*)lv_obj_get_user_data(view);
  if (!d) return;
  if (!motionOn()) return;   // Animations off: no moving parts (each step repaints)
  d->phase += 0.012f * (d->flow ? d->flow : 0);
  bool show = d->flow != 0 && d->actN >= 2 && !lv_obj_has_flag(d->active, LV_OBJ_FLAG_HIDDEN);
  for (int k = 0; k < 5; k++) {
    if (!show) {
      setVisible(d->dots[k], false);
      continue;
    }
    float f = fmodf(d->phase + k / 5.0f + 100.0f, 1.0f);
    float x, y;
    pointOn(d, f, x, y);
    int ds = lv_obj_get_width(d->dots[k]);
    lv_obj_set_pos(d->dots[k], (int)x - ds / 2, (int)y - ds / 2);
    setVisible(d->dots[k], true);
  }
}
}  // namespace

lv_obj_t* filamentPath(lv_obj_t* parent, int w, int h, bool compact) {
  lv_obj_t* v = lv_obj_create(parent);
  lv_obj_remove_style_all(v);
  lv_obj_set_size(v, w, h);
  lv_obj_remove_flag(v, LV_OBJ_FLAG_SCROLLABLE);
  PathData* d = new PathData();
  d->w = w;
  d->h = h;
  d->compact = compact;
  lv_obj_set_user_data(v, d);
  d->timer = lv_timer_create(animTick, 80, v);   // 12 fps is enough for a hint of motion
  lv_obj_add_event_cb(v, [](lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
    PathData* pd = (PathData*)lv_obj_get_user_data(o);
    if (pd && pd->timer) lv_timer_delete(pd->timer);
    delete pd;
    lv_obj_set_user_data(o, nullptr);
  }, LV_EVENT_DELETE, nullptr);
  return v;
}

// active: tray index feeding (or being loaded), 255 = none. flow: +1 in, -1 out, 0 still.
void filamentPathSet(lv_obj_t* view, const PrinterState& s, int active, int flow, int nozzles) {
  PathData* d = (PathData*)lv_obj_get_user_data(view);
  if (!d) return;
  uint32_t sig = 17 + (uint32_t)s.ams.size() * 131 + (uint32_t)nozzles;
  for (const AmsUnit& u : s.ams) sig = sig * 31 + (uint32_t)u.id * 7 + (uint32_t)u.kind;
  if (sig != d->layoutSig) {
    d->layoutSig = sig;
    layout(view, d, s, nozzles);
  }
  d->flow = flow;
  int act = -1;
  for (int i = 0; i < d->slots; i++) {
    const AmsTray* t = trayFor(s, d->trayOf[i]);
    bool present = t && t->present;
    lv_color_t c = present ? trayColor(*t) : cCard2();
    lv_obj_set_style_bg_color(d->tile[i], c, 0);
    bool isAct = d->trayOf[i] == active;
    if (isAct) act = i;
    lv_obj_set_style_border_color(d->tile[i], isAct ? cGreen() : (present ? c : cMuted()), 0);
    lv_obj_set_style_border_width(d->tile[i], isAct ? 3 : (present ? 0 : 1), 0);
    if (d->tileLbl[i])
      lv_obj_set_style_text_color(d->tileLbl[i], present && lv_color_brightness(c) > 150 ? lv_color_hex(0x111111) : cText(), 0);
    lv_obj_set_style_line_color(d->road[i], isAct ? c : lv_color_hex(0x3a414b), 0);
  }
  if (act >= 0) {
    const AmsTray* t = trayFor(s, active);
    lv_color_t c = t && t->present ? trayColor(*t) : cBlue();
    d->actN = 0;
    d->actPts[d->actN++] = d->roadPts[act][0];
    d->actPts[d->actN++] = {(float)d->x[act], (float)d->busY};
    d->actPts[d->actN++] = {(float)d->exX, (float)d->busY};
    d->actPts[d->actN++] = {(float)d->exX, (float)d->exTop};
    lv_line_set_points(d->active, d->actPts, (uint32_t)d->actN);
    lv_obj_set_style_line_color(d->active, c, 0);
    // dark filament on a dark screen: add a light edge so the route stays visible
    lv_obj_set_style_line_opa(d->active, LV_OPA_COVER, 0);
    setVisible(d->active, true);
  } else {
    setVisible(d->active, false);
  }
  float temp = std::isnan(s.nozzle) ? 25 : s.nozzle;
  lv_color_t tc = tempColor(temp);
  lv_obj_set_style_bg_color(d->nozzle, tc, 0);
  lv_obj_set_style_shadow_color(d->glow, tc, 0);
  int opa = temp < 60 ? 0 : temp > 230 ? 230 : (int)((temp - 60) * 230 / 170);
  lv_obj_set_style_shadow_opa(d->glow, (lv_opa_t)opa, 0);
}

}  // namespace ui
