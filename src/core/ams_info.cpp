#include "ams_info.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace {
std::string upper(const std::string& s) {
  std::string o;
  for (char c : s) o += (char)toupper((unsigned char)c);
  return o;
}
int trailingNumber(const std::string& s) {
  size_t k = s.find_last_of('/');
  if (k == std::string::npos || k + 1 >= s.size()) return -1;
  return atoi(s.c_str() + k + 1);
}
}  // namespace

AmsCaps amsCaps(AmsKind k) {
  switch (k) {
    case AmsKind::AmsLite: return {"AMS lite", 4, false, 0, false, true};
    case AmsKind::Ams2Pro: return {"AMS 2 Pro", 4, true, 65, true, true};
    case AmsKind::AmsHt: return {"AMS HT", 1, true, 85, true, true};
    case AmsKind::Ams: return {"AMS", 4, false, 0, true, true};
    default: return {"AMS", 4, false, 0, true, true};
  }
}
const char* amsKindName(AmsKind k) { return amsCaps(k).name; }

AmsKind amsKindFromModule(const std::string& name, const std::string& product) {
  std::string p = upper(product);
  if (!p.empty()) {
    if (p.find("HT") != std::string::npos) return AmsKind::AmsHt;
    if (p.find("2 PRO") != std::string::npos || p.find("2PRO") != std::string::npos) return AmsKind::Ams2Pro;
    if (p.find("LITE") != std::string::npos) return AmsKind::AmsLite;
    if (p.find("AMS") != std::string::npos) return AmsKind::Ams;
  }
  if (!name.rfind("n3s/", 0)) return AmsKind::AmsHt;
  if (!name.rfind("n3f/", 0)) return AmsKind::Ams2Pro;
  if (!name.rfind("ams_f1/", 0)) return AmsKind::AmsLite;
  if (!name.rfind("ams/", 0)) return AmsKind::Ams;
  return AmsKind::Unknown;
}

AmsKind amsKindFromInfo(uint32_t info) {
  switch (info & 0x0F) {
    case 1: return AmsKind::Ams;
    case 2: return AmsKind::AmsLite;
    case 3: return AmsKind::Ams2Pro;
    case 4: return AmsKind::AmsHt;
    default: return AmsKind::Unknown;
  }
}

void detectAmsKinds(PrinterState& st, const std::string& model) {
  std::string m = upper(model);
  bool aSeries = m == "A1" || m == "A1 MINI" || m == "A1MINI";
  for (AmsUnit& u : st.ams) {
    AmsKind k = AmsKind::Unknown;
    for (const FirmwareModule& fm : st.firmware) {
      if (fm.name.find('/') == std::string::npos || trailingNumber(fm.name) != u.id) continue;
      AmsKind mk = amsKindFromModule(fm.name, fm.product);
      if (mk != AmsKind::Unknown) { k = mk; break; }
    }
    if (k == AmsKind::Unknown && u.info >= 0) k = amsKindFromInfo((uint32_t)u.info);
    if (k == AmsKind::Unknown && u.id >= 128) k = AmsKind::AmsHt;
    if (k == AmsKind::Unknown && (u.dryRemainMin >= 0 || !std::isnan(u.temp))) k = AmsKind::Ams2Pro;
    if (k == AmsKind::Unknown) k = aSeries && st.ams.size() == 1 ? AmsKind::AmsLite : AmsKind::Ams;
    u.kind = k;
  }
}

std::string amsUnitName(const PrinterState& st, int unitIndex) {
  if (unitIndex < 0 || unitIndex >= (int)st.ams.size()) return "";
  const AmsUnit& u = st.ams[unitIndex];
  if (u.id >= 128) return "HT" + std::to_string(u.id - 127);
  int pos = 0;
  for (int i = 0; i < unitIndex; i++)
    if (st.ams[i].id < 128) pos++;
  return std::string(1, (char)('A' + pos));
}

AmsSnapshot amsSnapshot(const PrinterState& st) {
  AmsSnapshot s;
  for (const AmsUnit& u : st.ams) s.units.push_back({u.id, u.kind});
  return s;
}

std::vector<AmsChange> diffAms(const AmsSnapshot& a, const AmsSnapshot& b, const PrinterState& st) {
  std::vector<AmsChange> out;
  auto has = [](const AmsSnapshot& s, int id) {
    for (auto& u : s.units)
      if (u.first == id) return true;
    return false;
  };
  for (size_t i = 0; i < b.units.size(); i++)
    if (!has(a, b.units[i].first)) {
      AmsChange c{true, b.units[i].first, b.units[i].second, ""};
      c.text = std::string(amsKindName(c.kind)) + " connected as " + (c.id >= 128 ? "" : "AMS ") + amsUnitName(st, (int)i);
      out.push_back(c);
    }
  for (auto& u : a.units)
    if (!has(b, u.first)) {
      AmsChange c{false, u.first, u.second, ""};
      c.text = std::string(amsKindName(u.second)) + " disconnected" +
               (u.first >= 128 ? " (HT" + std::to_string(u.first - 127) + ")" : " (AMS " + std::string(1, (char)('A' + u.first)) + ")");
      out.push_back(c);
    }
  return out;
}

int trayIndex(int amsId, int slot) { return amsId >= 128 ? amsId : amsId * 4 + slot; }

// ---------------------------------------------------------------- filament change
const char* filStepText(FilStep s, bool unloading) {
  switch (s) {
    case FilStep::Heating: return "Heating the nozzle";
    case FilStep::Retracting: return unloading ? "Cutting and pulling back" : "Unloading the old filament";
    case FilStep::Feeding: return "Feeding to the toolhead";
    case FilStep::Purging: return "Purging old colour";
    case FilStep::Done: return unloading ? "Unloaded" : "Loaded";
    case FilStep::Failed: return "Needs attention";
  }
  return "";
}

void FilamentChange::start(int target, int temp, int from, uint32_t now) {
  active_ = true;
  target_ = target;
  temp_ = temp;
  from_ = from;
  started_ = now;
  doneSeenAt_ = 0;
  sawBusy_ = false;
  hmsAtStart_ = 0;
  go(FilStep::Heating, now);
}

void FilamentChange::go(FilStep s, uint32_t now) {
  if (s == step_ && stepAt_) return;
  step_ = s;
  stepAt_ = now;
}

FilStep FilamentChange::update(const PrinterState& st, uint32_t now) {
  if (!active_) return step_;
  if (step_ == FilStep::Done || step_ == FilStep::Failed) return step_;
  if (hmsAtStart_ == 0) {
    hmsAtStart_ = st.hms.size() + 1;
    stageAtStart_ = st.stage;
  }
  bool busy = st.stage == 22 || st.stage == 24 || st.stage == 4;
  sawBusy_ |= busy;
  // only a NEW problem fails the change (loading during a runout pause is normal)
  if (st.hms.size() + 1 > hmsAtStart_ || (stageNeedsUser(st.stage) && st.stage != stageAtStart_ && st.stage != 6)) {
    go(FilStep::Failed, now);
    return step_;
  }
  bool hot = !std::isnan(st.nozzle) && st.nozzle >= temp_ - 8;
  bool unloaded = st.amsTrayNow == 255 || st.amsTrayNow < 0;
  bool atTarget = target_ != 255 && st.amsTrayNow == target_;
  if (!hot && !atTarget && step_ == FilStep::Heating) go(FilStep::Heating, now);   // stay here until hot
  else if (unloading()) {
    if (!unloaded) go(FilStep::Retracting, now);
    else if (busy) go(FilStep::Retracting, now);
    else go(FilStep::Done, now);
  } else {
    if (!atTarget && !unloaded && from_ != 255 && from_ != target_) go(FilStep::Retracting, now);
    else if (!atTarget) go(FilStep::Feeding, now);
    else if (busy || (!sawBusy_ && now - started_ < 20)) go(FilStep::Purging, now);
    else go(FilStep::Done, now);
  }
  // A real change finishes in a few minutes; give up after 8.
  if (now - started_ > 8 * 60 && step_ != FilStep::Done) go(FilStep::Failed, now);
  return step_;
}

float FilamentChange::stepProgress(uint32_t now) const {
  static const float expect[] = {25, 12, 15, 12, 1, 1};   // seconds per step (estimate)
  float e = expect[(int)step_];
  float p = (float)(now - stepAt_) / e;
  return p > 0.95f ? 0.95f : p;
}
