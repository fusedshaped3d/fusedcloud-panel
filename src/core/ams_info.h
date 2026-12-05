// AMS model detection (AMS, AMS lite, AMS 2 Pro, AMS HT), what each one can
// do, connect/disconnect detection, and a tracker that follows a filament
// load/unload so the UI can animate it. Portable, unit-tested.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "printer_state.h"

struct AmsCaps {
  const char* name;
  int slots;            // 4, or 1 for AMS HT
  bool drying;          // built-in dryer
  int maxDryC;          // 0 if no dryer
  bool humiditySensor;
  bool rfid;
};
AmsCaps amsCaps(AmsKind k);
const char* amsKindName(AmsKind k);

// Signals, strongest first (all community-documented, verify with the bench tool):
//  1. get_version module: name "ams/N" | "ams_f1/N" | "n3f/N" | "n3s/N", or product_name text
//  2. unit "info" hex: low nibble 1 AMS, 2 AMS lite, 3 AMS 2 Pro, 4 AMS HT
//  3. unit id >= 128 -> AMS HT
//  4. unit reports drying data -> AMS 2 Pro
//  5. printer model A1 / A1 mini -> AMS lite, otherwise AMS
AmsKind amsKindFromModule(const std::string& moduleName, const std::string& productName);
AmsKind amsKindFromInfo(uint32_t info);
// Fills AmsUnit::kind for every unit. Call after each report.
void detectAmsKinds(PrinterState& st, const std::string& printerModel);

// Unit letter as Bambu shows it: A..D for AMS units, HT1..HT8 for AMS HT.
std::string amsUnitName(const PrinterState& st, int unitIndex);

struct AmsChange {
  bool connected;       // false = removed
  int id;
  AmsKind kind;
  std::string text;     // "AMS 2 Pro connected as AMS B"
};
// Compares two snapshots (id + kind per unit).
struct AmsSnapshot { std::vector<std::pair<int, AmsKind>> units; };
AmsSnapshot amsSnapshot(const PrinterState& st);
std::vector<AmsChange> diffAms(const AmsSnapshot& before, const AmsSnapshot& after, const PrinterState& st);

// ---- filament load / unload progress
enum class FilStep : uint8_t { Heating, Retracting, Feeding, Purging, Done, Failed };
const char* filStepText(FilStep s, bool unloading);

class FilamentChange {
 public:
  // target: ams*4+slot (AMS HT: unit id), 254 external, 255 = unload only
  void start(int target, int targetTempC, int fromTray, uint32_t nowSec);
  void cancel() { active_ = false; }
  // Feed the latest printer state; returns the current step.
  FilStep update(const PrinterState& st, uint32_t nowSec);
  bool active() const { return active_; }
  bool unloading() const { return target_ == 255; }
  int target() const { return target_; }
  int from() const { return from_; }
  FilStep step() const { return step_; }
  float stepProgress(uint32_t nowSec) const;   // 0..1 inside the current step (estimated)
  uint32_t elapsed(uint32_t nowSec) const { return nowSec - started_; }

 private:
  bool active_ = false;
  int target_ = 255, from_ = 255, temp_ = 220;
  FilStep step_ = FilStep::Heating;
  uint32_t started_ = 0, stepAt_ = 0, doneSeenAt_ = 0;
  bool sawBusy_ = false;
  size_t hmsAtStart_ = 0;
  int stageAtStart_ = -1;
  void go(FilStep s, uint32_t now);
};

// ams*4+slot for an AMS unit, or the unit id for an AMS HT (single slot).
int trayIndex(int amsId, int slot);
