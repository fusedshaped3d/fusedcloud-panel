// Material presets for editing an AMS slot / external spool. tray_info_idx
// values are Bambu's "Generic" filament profile ids as seen in community
// tools (ha-bambulab, OpenBambuAPI) - verify with the bench tool.
#pragma once
#include <string>
#include <vector>

struct FilamentPreset {
  const char* type;        // shown + sent as tray_type
  const char* infoIdx;     // tray_info_idx (generic profile)
  int minC, maxC;          // nozzle range sent with the setting
};

const std::vector<FilamentPreset>& filamentPresets();
const FilamentPreset* presetFor(const std::string& type);   // nullptr if unknown
// Swatches for the colour picker, "RRGGBB".
const std::vector<const char*>& filamentSwatches();

// Default drying settings for a material, capped to the unit's dryer limit
// (AMS 2 Pro 65°C, AMS HT 85°C). Starting points the user can adjust.
struct AmsDryPreset { int tempC; int hours; };
AmsDryPreset amsDryingPreset(const std::string& type, int maxC);
