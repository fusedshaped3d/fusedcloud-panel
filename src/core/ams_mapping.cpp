#include "ams_mapping.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace {
std::string upper(const std::string& s) {
  std::string o;
  for (char ch : s) o += (char)toupper((unsigned char)ch);
  return o;
}
// Family = leading letters/digits up to the first space, dash or '+'.
std::string family(const std::string& t) {
  std::string u = upper(t), o;
  for (char ch : u) {
    if (ch == ' ' || ch == '-' || ch == '+' || ch == '_') break;
    o += ch;
  }
  return o;
}
bool parseRgb(const std::string& s, int& r, int& g, int& b) {
  std::string h = s;
  if (!h.empty() && h[0] == '#') h.erase(0, 1);
  if (h.size() < 6) return false;
  for (int i = 0; i < 6; i++)
    if (!isxdigit((unsigned char)h[i])) return false;
  unsigned long v = strtoul(h.substr(0, 6).c_str(), nullptr, 16);
  r = (int)(v >> 16) & 255;
  g = (int)(v >> 8) & 255;
  b = (int)v & 255;
  return true;
}
constexpr int kSameColor = 60;   // below this distance colours count as "the same"
}  // namespace

std::string slotLabel(const SlotRef& r, const PrinterState& st) {
  if (r.none()) return "--";
  if (r.external()) return "Ext";
  if (r.ams >= 128) return "HT" + std::to_string(r.ams - 127);
  // Letters follow the order units are reported (A = first AMS).
  int pos = 0, idx = -1;
  for (const AmsUnit& u : st.ams) {
    if (u.id >= 128) continue;
    if (u.id == r.ams) idx = pos;
    pos++;
  }
  if (idx < 0) idx = r.ams;
  return std::string(1, (char)('A' + (idx % 26))) + std::to_string(r.slot + 1);
}

std::vector<AmsCandidate> amsCandidates(const PrinterState& st) {
  std::vector<AmsCandidate> out;
  for (const AmsUnit& u : st.ams) {
    int n = u.id >= 128 ? 1 : 4;   // AMS HT has a single slot
    for (int s = 0; s < n; s++) {
      AmsCandidate c;
      c.ref = SlotRef{u.id, s};
      c.tray = u.trays[s];
      c.label = slotLabel(c.ref, st);
      out.push_back(c);
    }
  }
  AmsCandidate ext;
  ext.ref = SlotRef{255, 0};
  ext.tray = st.external;
  ext.label = "Ext";
  out.push_back(ext);
  return out;
}

const AmsCandidate* findCandidate(const std::vector<AmsCandidate>& c, const SlotRef& r) {
  for (const AmsCandidate& x : c)
    if (x.ref == r) return &x;
  return nullptr;
}

bool filamentTypesMatch(const std::string& a, const std::string& b) {
  if (a.empty() || b.empty()) return false;
  if (upper(a) == upper(b)) return true;
  return family(a) == family(b);
}

int colorDistance(const std::string& a, const std::string& b) {
  int r1, g1, b1, r2, g2, b2;
  if (!parseRgb(a, r1, g1, b1) || !parseRgb(b, r2, g2, b2)) return -1;
  double d = std::sqrt((double)(r1 - r2) * (r1 - r2) + (double)(g1 - g2) * (g1 - g2) + (double)(b1 - b2) * (b1 - b2));
  return (int)lround(d);
}

MapIssue checkMapping(const SliceFilament& f, const SlotRef& r, const std::vector<AmsCandidate>& c) {
  if (r.none()) return MapIssue::Unmapped;
  const AmsCandidate* x = findCandidate(c, r);
  if (!x) return MapIssue::Unmapped;
  // External spool without info: the printer cannot know, trust the user.
  if (r.external() && !x->tray.present) return MapIssue::None;
  if (!x->tray.present) return MapIssue::EmptySlot;
  if (!filamentTypesMatch(f.type, x->tray.type)) return MapIssue::TypeMismatch;
  int d = colorDistance(f.color, x->tray.color);
  if (d > kSameColor) return MapIssue::ColorDiffers;
  return MapIssue::None;
}

const char* mapIssueText(MapIssue i) {
  switch (i) {
    case MapIssue::None: return "";
    case MapIssue::ColorDiffers: return "Different colour";
    case MapIssue::TypeMismatch: return "Different material";
    case MapIssue::EmptySlot: return "Slot is empty";
    case MapIssue::Unmapped: return "Pick a slot";
  }
  return "";
}

std::vector<SlotRef> autoMapAms(const std::vector<SliceFilament>& fils, const std::vector<AmsCandidate>& c) {
  std::vector<SlotRef> out(fils.size());
  // Map the heaviest filaments first so they get the best match.
  std::vector<size_t> order(fils.size());
  for (size_t i = 0; i < order.size(); i++) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return fils[a].usedG > fils[b].usedG; });
  std::vector<bool> used(c.size(), false);
  bool anyAms = false;
  for (const AmsCandidate& x : c)
    if (!x.ref.external()) anyAms = true;

  for (size_t fi : order) {
    const SliceFilament& f = fils[fi];
    int best = -1, bestScore = 1 << 30;
    for (size_t ci = 0; ci < c.size(); ci++) {
      const AmsCandidate& x = c[ci];
      if (!x.tray.present || !filamentTypesMatch(f.type, x.tray.type)) continue;
      int d = colorDistance(f.color, x.tray.color);
      int score = (d < 0 ? 300 : d) + (used[ci] ? 1000 : 0) + (x.ref.external() && anyAms ? 50 : 0);
      if (score < bestScore) {
        bestScore = score;
        best = (int)ci;
      }
    }
    if (best >= 0) {
      out[fi] = c[best].ref;
      used[best] = true;
    }
  }
  // No AMS at all and a single filament: the external spool is the only choice.
  if (!anyAms)
    for (SlotRef& r : out)
      if (r.none()) r = SlotRef{255, 0};
  return out;
}

WireMapping toWireMapping(const std::vector<SliceFilament>& fils, const std::vector<SlotRef>& map) {
  WireMapping w;
  int maxId = 0;
  for (const SliceFilament& f : fils) maxId = std::max(maxId, f.id);
  w.legacy.assign(maxId, -1);
  w.v2.assign(maxId, SlotRef{255, 255});
  for (size_t i = 0; i < fils.size() && i < map.size(); i++) {
    int idx = fils[i].id - 1;
    if (idx < 0 || idx >= maxId) continue;
    const SlotRef& r = map[i];
    if (r.none()) continue;
    if (r.external()) {
      w.legacy[idx] = 254;
      w.v2[idx] = SlotRef{255, 0};
    } else {
      w.legacy[idx] = r.ams >= 128 ? r.ams : r.ams * 4 + r.slot;
      w.v2[idx] = r;
    }
  }
  return w;
}
