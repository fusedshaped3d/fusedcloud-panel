#include "profiles.h"

#include <cctype>
#include <cstring>

namespace {
using C = CameraKind;
// model        camera     open  aux  chFan chLt wkLt chHeat noz tool laser maxN maxB verified
const Profile kProfiles[] = {
  {"A1 mini",   C::Jpeg6000, true,  false, false, false, false, false, 1, false, false, 300, 80,  true},
  {"A1",        C::Jpeg6000, true,  false, false, false, false, false, 1, false, false, 300, 100, true},
  {"A2L",       C::Jpeg6000, true,  false, false, false, false, false, 1, false, false, 300, 100, false},
  {"P1P",       C::Jpeg6000, true,  false, false, false, false, false, 1, false, false, 300, 100, true},
  {"P1S",       C::Jpeg6000, false, true,  true,  true,  false, false, 1, false, false, 300, 100, true},
  {"P2S",       C::Rtsps,    false, true,  true,  true,  false, false, 1, false, false, 300, 110, false},
  {"X1C",       C::Rtsps,    false, true,  true,  true,  false, false, 1, false, false, 300, 110, true},
  {"X1E",       C::Rtsps,    false, true,  true,  true,  false, true,  1, false, false, 320, 120, true},
  {"X2D",       C::Rtsps,    false, true,  true,  true,  false, false, 2, false, false, 300, 110, false},
  {"H2D",       C::Rtsps,    false, true,  true,  true,  false, true,  2, false, true,  350, 120, false},
  {"H2D Pro",   C::Rtsps,    false, true,  true,  true,  false, true,  2, false, true,  350, 120, false},
  {"H2S",       C::Rtsps,    false, true,  true,  true,  false, true,  1, false, true,  350, 120, false},
  {"Fused OS",  C::Moonraker, false, true, true,  true,  false, false, 1, false, false, 300, 120, true},
  {"Klipper",   C::Moonraker, false, true, true,  true,  false, false, 1, false, false, 300, 120, true},
  {"H2C",       C::Rtsps,    false, true,  true,  true,  false, true,  1, true,  true,  350, 120, false},
};
// Used when the model is unknown: status + basic controls only.
const Profile kBasic = {"Unknown", C::None, false, false, false, false, false, false, 1, false, false, 300, 100, false};

bool ieq(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b)
    if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b)) return false;
  return *a == *b;
}

struct Prefix { const char* prefix; const char* model; };
// Community-observed serial prefixes (verify; newer models not listed yet).
const Prefix kPrefixes[] = {
  {"00M", "X1C"}, {"03W", "X1E"}, {"01S", "P1P"}, {"01P", "P1S"},
  {"030", "A1 mini"}, {"039", "A1"},
};
}  // namespace

const Profile& profileFor(const char* model) {
  if (model) {
    for (const Profile& p : kProfiles)
      if (ieq(p.model, model)) return p;
    if (ieq(model, "X1 Carbon") || ieq(model, "X1")) return profileFor("X1C");
  }
  return kBasic;
}

const char* guessModelFromSerial(const char* serial) {
  if (!serial) return nullptr;
  for (const Prefix& p : kPrefixes)
    if (std::strncmp(serial, p.prefix, std::strlen(p.prefix)) == 0) return p.model;
  return nullptr;
}

const Profile* allProfiles(int& count) {
  count = sizeof(kProfiles) / sizeof(kProfiles[0]);
  return kProfiles;
}

int homeHeatC(const char* model) {
  static const char* hot[] = {"X1C", "X1E", "X2D", "H2D", "H2D Pro", "H2S", "H2C"};
  for (const char* m : hot)
    if (ieq(model, m)) return 140;
  return 0;
}
bool hasMicroLidar(const char* model) { return ieq(model, "X1C") || ieq(model, "X1E"); }
bool hasNozzleOffsetCal(const char* model) { return profileFor(model).nozzles >= 2; }

BuildVolume buildVolume(const char* m) {
  if (ieq(m, "A1 mini")) return {180, 180, 180, true};
  if (ieq(m, "A1") || ieq(m, "A2L")) return {256, 256, 256, true};
  if (ieq(m, "H2S")) return {340, 320, 340, false};
  if (ieq(m, "H2D") || ieq(m, "H2D Pro") || ieq(m, "H2C")) return {350, 320, 325, false};
  return {256, 256, 256, false};   // P1P, P1S, P2S, X1C, X1E, X2D
}

std::string dryingPrepareGcode(const char* model) {
  BuildVolume v = buildVolume(model);
  int hot = homeHeatC(model);
  std::string g;
  if (hot) g += "M109 S" + std::to_string(hot) + "\n";
  g += "G28\nG90\n";
  if (hot) g += "M104 S0\n";
  if (v.bedSlinger) {   // raise the gantry, bring the bed to the middle so the spool sits under nothing
    g += "G1 Z" + std::to_string(v.z - 10) + " F900\n";
    g += "G1 Y" + std::to_string(v.y / 2) + " F6000\n";
  } else {              // toolhead to the back (away from the spool), bed down to the bottom
    g += "G1 X" + std::to_string(v.x / 2) + " Y" + std::to_string(v.y - 6) + " F9000\n";
    g += "G1 Z" + std::to_string(v.z - 10) + " F900\n";
  }
  g += "M400";
  return g;
}
