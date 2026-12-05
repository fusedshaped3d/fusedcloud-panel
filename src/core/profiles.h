// Capability profiles: one firmware for every Bambu model. The UI shows only
// what the active profile enables. New model = new table row, no UI change.
#pragma once
#include <string>
#include <cstdint>

enum class CameraKind : uint8_t { None, Jpeg6000, Rtsps, Moonraker };   // Moonraker: webcam URL from Klipper

struct Profile {
  const char* model;        // "P1S", "H2D" ...
  CameraKind camera;
  bool openFrame;           // A series, P1P
  bool auxFan;              // M106 P2
  bool chamberFan;          // M106 P3
  bool chamberLight;
  bool workLight;
  bool chamberHeat;         // X1E, H2 series
  uint8_t nozzles;          // 2 = dual nozzle
  bool toolChanger;         // H2C Vortek
  bool laserModule;         // H2D/H2S laser option
  int maxNozzleC;
  int maxBedC;
  bool verified;            // false = fields still to confirm on a real unit
};

// Exact model name lookup (case-insensitive). Unknown -> basic profile.
const Profile& profileFor(const char* model);

// Best guess from the serial-number prefix; nullptr if unknown.
// Prefixes are community-observed; the user can always override the model.
const char* guessModelFromSerial(const char* serial);

const Profile* allProfiles(int& count);

// Extra capabilities by model (kept out of the table so rows stay readable).
// Nozzle temperature to heat to before homing on printers whose nozzle touches
// the bed to find Z (X1 / H2 / X2 series); 0 = home cold.
int homeHeatC(const char* model);
bool hasMicroLidar(const char* model);          // X1C / X1E
bool hasNozzleOffsetCal(const char* model);     // dual-nozzle printers

// Build volume (mm) and how to clear the bed for drying a spool on it.
struct BuildVolume { int x, y, z; bool bedSlinger; };
BuildVolume buildVolume(const char* model);
// G-code that homes, then parks the toolhead and moves the bed out of the way
// (CoreXY: toolhead to the back, bed lowered to the bottom; bed slinger: gantry
// raised, bed centred), with the 140°C nozzle heat for homing where needed.
std::string dryingPrepareGcode(const char* model);
