// AMS slot mapping for starting a print: which AMS slot (or the external
// spool) feeds each filament used by the sliced plate. Portable, unit-tested.
#pragma once
#include <string>
#include <vector>

#include "printer_state.h"
#include "zip3mf.h"

// A physical filament source on the printer.
struct SlotRef {
  int ams = -1;   // AMS unit id (0..3 AMS / AMS lite, 128+ AMS HT), 255 = external spool, -1 = none
  int slot = 0;   // tray inside the unit (0..3)
  bool none() const { return ams < 0; }
  bool external() const { return ams == 255; }
  bool operator==(const SlotRef& o) const { return ams == o.ams && slot == o.slot; }
  bool operator!=(const SlotRef& o) const { return !(*this == o); }
};

struct AmsCandidate {
  SlotRef ref;
  std::string label;   // "A1".."D4", "HT1", "Ext"
  AmsTray tray;
};

// All trays the printer reports, AMS units first, then the external spool.
// Empty trays are included (shown greyed out in the picker).
std::vector<AmsCandidate> amsCandidates(const PrinterState& st);
std::string slotLabel(const SlotRef& r, const PrinterState& st);
const AmsCandidate* findCandidate(const std::vector<AmsCandidate>& c, const SlotRef& r);

enum class MapIssue { None, ColorDiffers, TypeMismatch, EmptySlot, Unmapped };
MapIssue checkMapping(const SliceFilament& f, const SlotRef& r, const std::vector<AmsCandidate>& c);
const char* mapIssueText(MapIssue i);

// "PLA Basic" / "PLA-CF" -> "PLA" family match; case-insensitive.
bool filamentTypesMatch(const std::string& fileType, const std::string& trayType);
// RGB distance 0..441 between "#RRGGBB" / "RRGGBB" / "RRGGBBAA" strings (-1 if unparsable).
int colorDistance(const std::string& a, const std::string& b);

// Auto mapping like Bambu Studio: same type first, then the closest colour,
// each slot used once where possible. Result is parallel to `fils`;
// unmatched filaments get SlotRef{} (none) so the user has to pick.
std::vector<SlotRef> autoMapAms(const std::vector<SliceFilament>& fils, const std::vector<AmsCandidate>& c);

// Wire format: legacy "ams_mapping" array (index = filament id - 1, value =
// ams*4+slot, 254 external, -1 unused) and the newer "ams_mapping2" objects.
struct WireMapping {
  std::vector<int> legacy;
  std::vector<SlotRef> v2;   // same indexing; none() entries become {255,255}
};
WireMapping toWireMapping(const std::vector<SliceFilament>& fils, const std::vector<SlotRef>& map);
