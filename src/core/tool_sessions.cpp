#include "tool_sessions.h"

#include <cmath>
#include <cstdio>

const DryPreset kDryPresets[] = {
  {"PLA", 55, 6}, {"PETG", 65, 6}, {"ABS / ASA", 80, 6}, {"TPU", 60, 8}, {"PA / PC", 90, 10},
};
const int kDryPresetCount = sizeof(kDryPresets) / sizeof(kDryPresets[0]);

namespace {
constexpr uint32_t kKeepAliveSec = 300;
constexpr int kMaxDryMin = 12 * 60;
constexpr uint32_t kSoakTimeoutSec = 90 * 60;
}  // namespace

void DryerSession::start(int bedC, int minutes, uint32_t now, bool enclosed) {
  active_ = true;
  sentStart_ = false;
  bedC_ = bedC < 35 ? 35 : (bedC > 100 ? 100 : bedC);
  minutes_ = minutes < 10 ? 10 : (minutes > kMaxDryMin ? kMaxDryMin : minutes);
  start_ = now;
  lastKeep_ = now;
  enclosed_ = enclosed;
}

int DryerSession::remainingMin(uint32_t now) const {
  if (!active_) return 0;
  int left = minutes_ - (int)((now - start_) / 60);
  return left < 0 ? 0 : left;
}

ToolTick DryerSession::stop(Commands& cmd, const char* why) {
  ToolTick t;
  if (!active_) return t;
  active_ = false;
  t.cmds.push_back(cmd.bedTemp(0));
  if (enclosed_) t.cmds.push_back(cmd.fan(Fan::Chamber, 0));
  t.finished = true;
  t.message = why;
  return t;
}

ToolTick DryerSession::update(const PrinterState& s, uint32_t now, Commands& cmd) {
  ToolTick t;
  if (!active_) return t;
  if (s.isPrinting()) return stop(cmd, "Dryer stopped: a print started");
  if (!sentStart_) {
    sentStart_ = true;
    t.cmds.push_back(cmd.bedTemp(bedC_));
    // light exhaust carries moisture out of an enclosed printer
    if (enclosed_) t.cmds.push_back(cmd.fan(Fan::Chamber, 30));
    return t;
  }
  if (remainingMin(now) == 0) return stop(cmd, "Filament drying finished - bed heater off");
  // keep-alive: re-send the bed target if the printer dropped it (idle heater timeout)
  if (now - lastKeep_ >= kKeepAliveSec) {
    lastKeep_ = now;
    if (std::isnan(s.bedTarget) || (int)lroundf(s.bedTarget) != bedC_) t.cmds.push_back(cmd.bedTemp(bedC_));
  }
  return t;
}

void HeatSoakSession::start(int chamberC, int bedC, uint32_t now) {
  active_ = true;
  sentStart_ = false;
  chamberC_ = chamberC < 25 ? 25 : (chamberC > 65 ? 65 : chamberC);
  bedC_ = bedC < 60 ? 60 : (bedC > 110 ? 110 : bedC);
  start_ = now;
}

ToolTick HeatSoakSession::stop(Commands& cmd, bool keepHeat) {
  ToolTick t;
  if (!active_) return t;
  active_ = false;
  if (!keepHeat) t.cmds.push_back(cmd.bedTemp(0));
  t.finished = true;
  return t;
}

ToolTick HeatSoakSession::update(const PrinterState& s, uint32_t now, Commands& cmd) {
  ToolTick t;
  if (!active_) return t;
  if (!sentStart_) {
    sentStart_ = true;
    t.cmds.push_back(cmd.bedTemp(bedC_));
    t.cmds.push_back(cmd.fan(Fan::Chamber, 0));  // keep the heat in
    t.cmds.push_back(cmd.fan(Fan::Aux, 30));     // stir the air
    return t;
  }
  if (!std::isnan(s.chamber) && s.chamber >= chamberC_) {
    t = stop(cmd, true);  // keep the bed hot, the print can start now
    char b[80];
    snprintf(b, sizeof b, "Chamber reached %d°C - ready to print", (int)lroundf(s.chamber));
    t.message = b;
    return t;
  }
  if (now - start_ >= kSoakTimeoutSec) {
    t = stop(cmd, false);
    t.message = "Heat soak timed out - check the lid is closed";
  }
  return t;
}
