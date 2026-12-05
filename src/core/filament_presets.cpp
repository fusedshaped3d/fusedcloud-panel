#include "filament_presets.h"

const std::vector<FilamentPreset>& filamentPresets() {
  static const std::vector<FilamentPreset> p = {
      {"PLA", "GFL99", 190, 230},     {"PLA-CF", "GFL98", 210, 240}, {"PETG", "GFG99", 220, 270},
      {"PETG-CF", "GFG98", 240, 270}, {"ABS", "GFB99", 240, 280},    {"ASA", "GFB98", 240, 280},
      {"TPU", "GFU99", 200, 250},     {"PA", "GFN99", 260, 290},     {"PA-CF", "GFN98", 260, 300},
      {"PC", "GFC99", 260, 290},      {"PVA", "GFS99", 190, 230},    {"Support", "GFS98", 190, 240},
  };
  return p;
}

const FilamentPreset* presetFor(const std::string& type) {
  for (const FilamentPreset& f : filamentPresets())
    if (type == f.type) return &f;
  return nullptr;
}

const std::vector<const char*>& filamentSwatches() {
  static const std::vector<const char*> s = {
      "FFFFFF", "F5F5F5", "9CA3AF", "4B5563", "111111", "EF4444", "F97316", "F59E0B", "FDE047",
      "84CC16", "22C55E", "14B8A6", "06B6D4", "3B82F6", "6366F1", "A855F7", "EC4899", "8B5A2B",
  };
  return s;
}

AmsDryPreset amsDryingPreset(const std::string& type, int maxC) {
  AmsDryPreset d{55, 8};
  std::string t = type;
  if (t.rfind("PETG", 0) == 0) d = {65, 8};
  else if (t.rfind("TPU", 0) == 0) d = {65, 8};
  else if (t.rfind("ABS", 0) == 0 || t.rfind("ASA", 0) == 0) d = {80, 8};
  else if (t.rfind("PA", 0) == 0 || t.rfind("PC", 0) == 0) d = {80, 12};
  else if (t.rfind("PVA", 0) == 0 || t == "Support") d = {55, 8};
  if (maxC > 0 && d.tempC > maxC) d.tempC = maxC;
  return d;
}
