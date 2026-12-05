// Screen sleep: when to show the clock, when to switch the screen off, when to wake.
#pragma once
#include <cstdint>

enum class SleepStyle : uint8_t { Clock = 0, Off = 1, ClockThenOff = 2 };
enum class SleepState : uint8_t { Awake, Clock, Off };

struct SleepInput {
  uint32_t idleMs = 0;          // since the last touch
  uint16_t afterSec = 120;      // 0 = never sleep
  SleepStyle style = SleepStyle::ClockThenOff;
  bool printing = false;        // any printer printing / paused
  bool stayOnPrinting = true;   // never fully dark while printing (clock with progress instead)
  bool attention = false;       // an alert / pop-up wants the user: stay awake
  uint32_t msSinceAttention = 0xFFFFFFFF;
};

constexpr uint32_t kClockThenOffSec = 600;   // ClockThenOff: clock for 10 minutes, then dark

inline SleepState sleepDecide(const SleepInput& in) {
  if (in.afterSec == 0 || in.attention) return SleepState::Awake;
  if (in.msSinceAttention < 60000) return SleepState::Awake;   // fresh alert: keep it readable for a minute
  uint32_t after = (uint32_t)in.afterSec * 1000u;
  if (in.idleMs < after) return SleepState::Awake;
  SleepState s = SleepState::Clock;
  if (in.style == SleepStyle::Off) s = SleepState::Off;
  else if (in.style == SleepStyle::ClockThenOff && in.idleMs >= after + kClockThenOffSec * 1000u) s = SleepState::Off;
  if (s == SleepState::Off && in.printing && in.stayOnPrinting) s = SleepState::Clock;
  return s;
}

// Backlight for a state (percent). The Waveshare board only does on/off: 0 = off, anything else = on.
inline uint8_t sleepBacklight(SleepState s, uint8_t brightness) {
  if (s == SleepState::Off) return 0;
  if (s == SleepState::Clock) return brightness > 30 ? 30 : brightness;
  return brightness;
}
