// Realistic load / unload scene: the AMS unit that holds the slot (drawn with
// its spools), the PTFE tube from that slot's feeder through the hub / buffer
// to the toolhead, and the filament itself moving along the tube in its own
// colour: it advances while feeding, purge blobs drop into the chute, the
// cutter snaps and the old filament retracts back to its spool on unload.
#include <algorithm>
#include <cmath>

#include "ams_info.h"
#include "ui_internal.h"

namespace ui {
namespace {
constexpr int kPts = 8;

struct Scene {
  int w = 0, h = 0;
  lv_obj_t *unitBox = nullptr, *unitLbl = nullptr, *hub = nullptr, *hubLbl = nullptr, *head = nullptr,
           *nozzle = nullptr, *cutter = nullptr, *tube = nullptr, *fil = nullptr, *tip = nullptr, *chute = nullptr;
  lv_obj_t* blobs[3] = {};
  lv_point_precise_t path[kPts], part[kPts];
  int nPath = 0;
  float seg[kPts] = {}, total = 0;
  int unitSig = -1;
  float shown = 0;      // filament length drawn (0..1), eases toward the target
  uint32_t ticks = 0;
  std::string hubName;
};

lv_obj_t* blk(lv_obj_t* p, int x, int y, int w, int h, uint32_t c, int r = 4) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

void setPath(Scene* d, std::initializer_list<lv_point_precise_t> pts) {
  d->nPath = 0;
  d->total = 0;
  for (auto p : pts) {
    if (d->nPath >= kPts) break;
    d->path[d->nPath] = p;
    if (d->nPath) {
      float dx = (float)(p.x - d->path[d->nPath - 1].x), dy = (float)(p.y - d->path[d->nPath - 1].y);
      d->seg[d->nPath] = sqrtf(dx * dx + dy * dy);
      d->total += d->seg[d->nPath];
    }
    d->nPath++;
  }
  lv_line_set_points(d->tube, d->path, d->nPath);
}

// draw the first `k` (0..1) of the path as filament; returns the tip point
lv_point_precise_t drawPart(Scene* d, float k) {
  float want = d->total * std::clamp(k, 0.f, 1.f);
  int n = 0;
  d->part[n++] = d->path[0];
  float acc = 0;
  for (int i = 1; i < d->nPath; i++) {
    if (acc + d->seg[i] >= want) {
      float f = d->seg[i] > 0 ? (want - acc) / d->seg[i] : 0;
      d->part[n].x = d->path[i - 1].x + (lv_value_precise_t)((d->path[i].x - d->path[i - 1].x) * f);
      d->part[n].y = d->path[i - 1].y + (lv_value_precise_t)((d->path[i].y - d->path[i - 1].y) * f);
      n++;
      break;
    }
    acc += d->seg[i];
    d->part[n++] = d->path[i];
  }
  lv_line_set_points(d->fil, d->part, n);
  return d->part[n - 1];
}

lv_obj_t* mkLine(lv_obj_t* p, int width, lv_color_t c, lv_opa_t opa) {
  lv_obj_t* l = lv_line_create(p);
  lv_obj_set_style_line_width(l, width, 0);
  lv_obj_set_style_line_rounded(l, true, 0);
  lv_obj_set_style_line_color(l, c, 0);
  lv_obj_set_style_line_opa(l, opa, 0);
  lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
  return l;
}
}  // namespace

lv_obj_t* filamentScene(lv_obj_t* parent, int w, int h, const std::string& hubName) {
  lv_obj_t* v = lv_obj_create(parent);
  lv_obj_remove_style_all(v);
  lv_obj_set_size(v, w, h);
  lv_obj_remove_flag(v, LV_OBJ_FLAG_SCROLLABLE);
  Scene* d = new Scene();
  d->w = w;
  d->h = h;
  d->hubName = hubName;
  lv_obj_set_user_data(v, d);
  lv_obj_add_event_cb(v, [](lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
    delete (Scene*)lv_obj_get_user_data(o);
    lv_obj_set_user_data(o, nullptr);
  }, LV_EVENT_DELETE, nullptr);

  // AMS unit (filled in by filamentSceneSet), hub / buffer, toolhead, chute
  d->unitBox = lv_obj_create(v);
  lv_obj_remove_style_all(d->unitBox);
  lv_obj_set_size(d->unitBox, w * 78 / 100, h * 40 / 100);
  lv_obj_set_pos(d->unitBox, 0, 0);
  lv_obj_set_flex_flow(d->unitBox, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(d->unitBox, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(d->unitBox, LV_OBJ_FLAG_SCROLLABLE);
  d->unitLbl = label(v, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(d->unitLbl, LV_ALIGN_TOP_RIGHT, 0, 4);

  d->tube = mkLine(v, 10, lv_color_hex(0xb8c0c8), LV_OPA_30);   // PTFE tube (translucent)
  d->fil = mkLine(v, 5, lv_color_white(), LV_OPA_COVER);         // the filament inside it

  int hubY = h * 56 / 100;
  d->hub = blk(v, w * 34 / 100, hubY - 12, w * 16 / 100, 24, 0x3a3f46, 6);
  lv_obj_set_style_border_width(d->hub, 1, 0);
  lv_obj_set_style_border_color(d->hub, lv_color_hex(0x6b7178), 0);
  d->hubLbl = label(v, hubName.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_align_to(d->hubLbl, d->hub, LV_ALIGN_OUT_LEFT_MID, -8, 0);

  int hx = w * 74 / 100, hy = h * 66 / 100;
  d->head = blk(v, hx - 26, hy, 52, 56, 0x3a3f46, 10);
  lv_obj_set_style_bg_grad_color(d->head, lv_color_hex(0x202327), 0);
  lv_obj_set_style_bg_grad_dir(d->head, LV_GRAD_DIR_VER, 0);
  lv_obj_t* fan = blk(d->head, 10, 12, 32, 32, 0x15171a, LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(fan, 1, 0);
  lv_obj_set_style_border_color(fan, lv_color_hex(0x5b6168), 0);
  d->cutter = blk(v, hx + 22, hy + 6, 14, 5, 0x9aa0a6, 2);   // cutter lever on the side
  d->nozzle = blk(v, hx - 5, hy + 56, 10, 12, 0xd4a24a, 2);
  d->chute = blk(v, hx - 70, h - 18, 34, 16, 0x2a2e33, 3);   // purge chute
  label(d->chute, "", &lv_font_montserrat_14, cMuted());
  for (auto& b : d->blobs) {
    b = blk(v, hx - 4, hy + 70, 9, 9, 0xffffff, LV_RADIUS_CIRCLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
  }
  d->tip = blk(v, 0, 0, 11, 11, 0xffffff, LV_RADIUS_CIRCLE);
  lv_obj_set_style_shadow_width(d->tip, 0 /* no shadows: costly to draw */, 0);
  lv_obj_set_style_shadow_opa(d->tip, LV_OPA_60, 0);
  return v;
}

// route: tray index (ams*4+slot / HT id / 254 ext) or -1. step: FilStep. k: progress of the current step.
void filamentSceneSet(lv_obj_t* v, const PrinterState& s, int route, FilStep step, bool unloading, float k,
                      int fromRoute) {
  Scene* d = (Scene*)lv_obj_get_user_data(v);
  if (!d) return;
  d->ticks++;
  // which spool is in play and its colour
  const AmsTray* tr = nullptr;
  trayLabel(s, route, &tr);
  lv_color_t col = tr && tr->present ? trayColor(*tr) : lv_color_hex(0xd5d9dd);
  if (route < 0) route = fromRoute;

  // unit drawing: rebuild when the route's unit or the feeding state changes
  int unitIndex = -1;
  for (size_t i = 0; i < s.ams.size(); i++) {
    int id = s.ams[i].id;
    if ((id >= 128 && route == id) || (id < 128 && route >= 0 && route < 128 && route / 4 == id)) unitIndex = (int)i;
  }
  bool moving = step == FilStep::Feeding || step == FilStep::Retracting;
  int sig = (unitIndex + 2) * 1000 + (route + 2) * 2 + (moving ? 1 : 0);
  int slotX = d->w / 4;
  if (sig != d->unitSig) {
    d->unitSig = sig;
    lv_obj_clean(d->unitBox);
    int H = lv_obj_get_height(d->unitBox);
    if (unitIndex >= 0) {
      const AmsUnit& u = s.ams[unitIndex];
      amsBodyStyle(d->unitBox, u.kind);
      int n = amsCaps(u.kind).slots;
      int tw = n == 1 ? 90 : (lv_obj_get_width(d->unitBox) - 16) / n;
      for (int i = 0; i < n; i++) {
        int idx = trayIndex(u.id, i);
        std::string tag = amsUnitName(s, unitIndex) + (n > 1 ? std::to_string(i + 1) : "");
        spoolTile(d->unitBox, u.trays[i], tw, H - 8, idx == route, false, tag, idx == route && moving);
      }
      lv_label_set_text(d->unitLbl, amsCaps(u.kind).name);
    } else {   // external spool on its holder
      amsBodyStyle(d->unitBox, AmsKind::AmsLite);
      spoolTile(d->unitBox, s.external, 90, H - 8, true, false, "Ext", moving);
      lv_label_set_text(d->unitLbl, "Spool holder");
    }
    lv_obj_update_layout(d->unitBox);
    // tube: from the slot's feeder down, along to the hub, then to the toolhead
    int sx = slotX;
    if (unitIndex >= 0) {
      const AmsUnit& u = s.ams[unitIndex];
      int n = amsCaps(u.kind).slots;
      for (int i = 0; i < n; i++)
        if (trayIndex(u.id, i) == route) {
          lv_obj_t* t = lv_obj_get_child(d->unitBox, i);
          lv_area_t a, pa;
          lv_obj_get_coords(t, &a);
          lv_obj_get_coords(v, &pa);
          sx = (a.x1 + a.x2) / 2 - pa.x1;
        }
    } else {
      sx = lv_obj_get_width(d->unitBox) / 2;
    }
    int by = lv_obj_get_height(d->unitBox);
    lv_area_t ha, hd, pa;
    lv_obj_get_coords(v, &pa);
    lv_obj_get_coords(d->hub, &ha);
    lv_obj_get_coords(d->head, &hd);
    int hubY = (ha.y1 + ha.y2) / 2 - pa.y1, hubL = ha.x1 - pa.x1 + 6, hubR = ha.x2 - pa.x1 - 6;
    int headX = (hd.x1 + hd.x2) / 2 - pa.x1, headY = hd.y1 - pa.y1 + 20;
    bool viaHub = unitIndex >= 0 && d->hubName.size();
    setVisible(d->hub, viaHub);
    setVisible(d->hubLbl, viaHub);
    int hubC = (hubL + hubR) / 2, hubTop = ha.y1 - pa.y1, mid = (by + hubTop) / 2;
    typedef lv_value_precise_t P;
    if (viaHub)   // slot feeder > down > across to the hub > through it > across > down into the toolhead
      setPath(d, {{(P)sx, (P)(by - 4)}, {(P)sx, (P)mid}, {(P)hubC, (P)mid}, {(P)hubC, (P)hubY},
                  {(P)hubR, (P)hubY}, {(P)headX, (P)hubY}, {(P)headX, (P)headY}});
    else
      setPath(d, {{(P)sx, (P)(by - 4)}, {(P)sx, (P)hubY}, {(P)headX, (P)hubY}, {(P)headX, (P)headY}});
  }

  // how much filament is in the tube for this step
  float target;
  switch (step) {
    case FilStep::Heating: target = unloading || fromRoute >= 0 ? 1.f : 0.f; break;   // old filament still in
    case FilStep::Retracting: target = 1.f - std::clamp(k, 0.f, 1.f); break;          // pulled back to the spool
    case FilStep::Feeding: target = std::clamp(0.08f + k, 0.f, 1.f); break;
    case FilStep::Purging: target = 1.f; break;
    case FilStep::Done: target = unloading ? 0.f : 1.f; break;
    default: target = d->shown; break;
  }
  d->shown += (target - d->shown) * 0.25f;
  lv_obj_set_style_line_color(d->fil, col, 0);
  lv_point_precise_t tip = drawPart(d, d->shown);
  bool tipVisible = d->shown > 0.02f && d->shown < 0.995f;
  setVisible(d->fil, d->shown > 0.02f);
  setVisible(d->tip, tipVisible);
  if (tipVisible) {
    lv_obj_set_pos(d->tip, (int)tip.x - 5, (int)tip.y - 5);
    lv_obj_set_style_bg_color(d->tip, col, 0);
    lv_obj_set_style_shadow_color(d->tip, col, 0);
  }

  // nozzle heat glow
  float noz = std::isnan(s.nozzle) ? 25 : s.nozzle;
  lv_obj_set_style_bg_color(d->nozzle, noz > 60 ? tempColor(noz) : lv_color_hex(0xd4a24a), 0);
  lv_obj_set_style_shadow_color(d->nozzle, tempColor(noz), 0);
  lv_obj_set_style_shadow_width(d->nozzle, 0 /* no shadows: costly to draw */, 0);

  // cutter snaps in at the start of retracting
  bool cut = step == FilStep::Retracting && k < 0.25f;
  lv_obj_set_x(d->cutter, lv_obj_get_x(d->head) + (cut ? 40 : 48));
  lv_obj_set_style_bg_color(d->cutter, cut ? cAmber() : lv_color_hex(0x9aa0a6), 0);

  // purge blobs fall from the nozzle into the chute, old colour then new
  bool purge = step == FilStep::Purging;
  int nx = lv_obj_get_x(d->nozzle), ny = lv_obj_get_y(d->nozzle) + 12;
  int cx = lv_obj_get_x(d->chute) + 12, cy = lv_obj_get_y(d->chute);
  for (int i = 0; i < 3; i++) {
    lv_obj_t* b = d->blobs[i];
    setVisible(b, purge);
    if (!purge) continue;
    float t = fmodf(d->ticks * 0.08f + i * 0.33f, 1.f);
    lv_obj_set_pos(b, nx + (int)((cx - nx) * t), ny + (int)((cy - ny) * t * t));
    lv_obj_set_style_bg_color(b, t < 0.5f && fromRoute >= 0 && fromRoute != route ? lv_color_hex(0x9aa0a6) : col, 0);
  }
}

}  // namespace ui
