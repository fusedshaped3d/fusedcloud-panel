#include "skip_pick.h"

#include <algorithm>
#include <set>

void pickColorFor(int id, uint8_t& r, uint8_t& g, uint8_t& b) {
  r = (uint8_t)(id & 0xFF);
  g = (uint8_t)((id >> 8) & 0xFF);
  b = (uint8_t)((id >> 16) & 0xFF);
}

int PickMap::objectAt(int x, int y) const {
  if (x < 0 || y < 0 || x >= w || y >= h || index.empty()) return 0;
  // look in a small radius so a tap near an edge still hits the part
  for (int r = 0; r <= 6; r += 2)
    for (int dy = -r; dy <= r; dy += (r ? r : 1))
      for (int dx = -r; dx <= r; dx += (r ? r : 1)) {
        int xx = x + dx, yy = y + dy;
        if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
        int k = index[(size_t)yy * w + xx];
        if (k >= 0) return objects[k].id;
      }
  return 0;
}

bool analysePick(const uint8_t* px, int w, int h, const std::vector<int>& known, PickMap& out) {
  out = PickMap();
  if (!px || w <= 0 || h <= 0) return false;
  std::set<int> ids(known.begin(), known.end());
  // count both byte orders against the known ids, keep the better one
  long hitA = 0, hitB = 0;
  for (long i = 0; i < (long)w * h; i += 7) {
    const uint8_t* p = px + i * 4;
    if (p[3] < 128 || (p[0] | p[1] | p[2]) == 0) continue;
    int a = p[0] | (p[1] << 8) | (p[2] << 16), b = p[2] | (p[1] << 8) | (p[0] << 16);
    if (ids.count(a)) hitA++;
    if (ids.count(b)) hitB++;
  }
  out.swapped = hitB > hitA;
  out.w = w;
  out.h = h;
  out.index.assign((size_t)w * h, -1);
  std::map<int, int> slot;   // id -> objects index
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const uint8_t* p = px + ((size_t)y * w + x) * 4;
      if (p[3] < 128 || (p[0] | p[1] | p[2]) == 0) continue;
      int id = out.swapped ? (p[2] | (p[1] << 8) | (p[0] << 16)) : (p[0] | (p[1] << 8) | (p[2] << 16));
      if (!ids.empty() && !ids.count(id)) continue;   // anti-aliased edges, background
      auto it = slot.find(id);
      int k;
      if (it == slot.end()) {
        k = (int)out.objects.size();
        slot[id] = k;
        PickObject o;
        o.id = id;
        o.x1 = o.x2 = x;
        o.y1 = o.y2 = y;
        out.objects.push_back(o);
      } else {
        k = it->second;
      }
      PickObject& o = out.objects[k];
      o.pixels++;
      o.cx += x;   // sums for now
      o.cy += y;
      o.x1 = std::min(o.x1, x);
      o.x2 = std::max(o.x2, x);
      o.y1 = std::min(o.y1, y);
      o.y2 = std::max(o.y2, y);
      out.index[(size_t)y * w + x] = (int16_t)k;
    }
  // drop specks (anti-aliasing can create a few pixels of a stray colour), finish centres
  std::vector<PickObject> keep;
  std::vector<int16_t> remap(out.objects.size(), -1);
  for (size_t k = 0; k < out.objects.size(); k++) {
    PickObject o = out.objects[k];
    if (o.pixels < 12) continue;
    o.cx = (int)(o.cx / o.pixels);
    o.cy = (int)(o.cy / o.pixels);
    remap[k] = (int16_t)keep.size();
    keep.push_back(o);
  }
  for (int16_t& v : out.index)
    if (v >= 0) v = remap[v];
  out.objects = keep;
  std::sort(out.objects.begin(), out.objects.end(), [](const PickObject& a, const PickObject& b) { return a.id < b.id; });
  // index must follow the new order
  std::map<int, int16_t> pos;
  for (size_t k = 0; k < out.objects.size(); k++) pos[out.objects[k].id] = (int16_t)k;
  for (int16_t& v : out.index)
    if (v >= 0) v = pos[keep[v].id];
  return !out.objects.empty();
}
