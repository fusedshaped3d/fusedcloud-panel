// Long-running tool sessions: filament dryer (heated bed) and chamber heat soak.
// Portable; update() returns commands to send and a message when something happens.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "commands.h"
#include "printer_state.h"

struct ToolTick {
  std::vector<std::string> cmds;
  std::string message;   // non-empty: notify the user
  bool finished = false;
};

struct DryPreset { const char* name; int bedC; int hours; };
// Bed temperatures with the spool lying on the bed under a box/cover.
extern const DryPreset kDryPresets[];
extern const int kDryPresetCount;

class DryerSession {
 public:
  bool active() const { return active_; }
  void start(int bedC, int minutes, uint32_t now, bool enclosed);
  ToolTick stop(Commands& cmd, const char* why);
  ToolTick update(const PrinterState& s, uint32_t now, Commands& cmd);
  int remainingMin(uint32_t now) const;
  int targetC() const { return bedC_; }
  int totalMin() const { return minutes_; }

 private:
  bool active_ = false, sentStart_ = false, enclosed_ = false;
  int bedC_ = 0, minutes_ = 0;
  uint32_t start_ = 0, lastKeep_ = 0;
};

class HeatSoakSession {
 public:
  bool active() const { return active_; }
  void start(int chamberC, int bedC, uint32_t now);
  ToolTick stop(Commands& cmd, bool keepHeat);
  ToolTick update(const PrinterState& s, uint32_t now, Commands& cmd);
  int targetC() const { return chamberC_; }
  int elapsedMin(uint32_t now) const { return active_ ? (int)((now - start_) / 60) : 0; }

 private:
  bool active_ = false, sentStart_ = false;
  int chamberC_ = 0, bedC_ = 0;
  uint32_t start_ = 0;
};
