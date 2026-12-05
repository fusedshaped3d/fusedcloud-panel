// Activity engine: watches printer state over time and produces
//  * events (notifications)       * job history + statistics
//  * print hours + maintenance     * automations (pause at layer, after-print actions)
//  * temperature history for the graph
// Portable C++ (no Arduino), unit-tested on a PC. Time comes in from outside.
#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "commands.h"
#include "printer_state.h"

enum class EventKind : uint8_t {
  JobStarted, JobPaused, JobResumed, JobFinished, JobFailed, NeedsUser,
  HmsAlert, BedCool, LayerPause, MaintenanceDue, Info, AmsChange
};
enum class Severity : uint8_t { Info, Success, Warning, Error };

struct Event {
  EventKind kind;
  Severity severity;
  uint32_t epoch;      // wall clock (0 if not synced)
  uint32_t uptime;     // seconds since boot
  std::string text;
};

struct JobRecord {
  std::string file;
  bool success = false;
  uint32_t durationMin = 0;
  uint32_t endEpoch = 0;
  std::string gcodeFile;   // "Metadata/plate_2.gcode" -> plate, and finds the 3MF again for Reprint
  int progress = -1;       // % reached (useful for failed prints)
  int layer = -1, totalLayers = -1;
};

struct MaintItem {
  std::string name;
  float intervalH;
  float doneAtH;       // print-hours counter when last done
};

struct Automation {
  int pauseAtLayer = -1;         // one-shot, cleared after firing
  bool fansOffAfterPrint = false;
  bool lightOffAfterPrint = false;
  int lightOffDelayMin = 10;
  int bedCoolAlertC = 35;        // 0 = off
  bool beepOnFinish = true;
};

struct TempSample { float nozzle, bed, chamber; };

class Activity {
 public:
  Activity();

  // Call every ~0.5-1 s. Returns commands to send for automations.
  std::vector<std::string> update(const PrinterState& s, uint32_t uptimeSec, uint32_t epoch, Commands& cmd);

  // events (newest last), unread counter for the bell
  const std::deque<Event>& events() const { return events_; }
  int unread() const { return unread_; }
  void markAllRead() { unread_ = 0; }
  void clearEvents() { events_.clear(); unread_ = 0; }
  // Events produced by the last update() call (for pop-ups and sounds)
  const std::vector<Event>& fresh() const { return fresh_; }

  // history + stats
  const std::deque<JobRecord>& history() const { return history_; }
  uint32_t totalJobs() const { return totalJobs_; }
  uint32_t okJobs() const { return okJobs_; }
  float printHours() const { return printSeconds_ / 3600.0f; }

  // maintenance
  std::vector<MaintItem>& maintenance() { return maint_; }
  float hoursSince(const MaintItem& m) const { return printHours() - m.doneAtH; }
  bool isDue(const MaintItem& m) const { return hoursSince(m) >= m.intervalH; }
  void markDone(size_t i);
  int dueCount() const;

  Automation& automation() { return auto_; }

  // temperature history (one sample every kTempEverySec)
  static constexpr int kTempPoints = 120;
  static constexpr uint32_t kTempEverySec = 5;
  const std::deque<TempSample>& temps() const { return temps_; }

  // current job timing
  uint32_t jobElapsedMin(uint32_t uptimeSec) const;

  // persistence (history, stats, hours, maintenance, automation settings)
  std::string save() const;
  bool load(const std::string& json);
  bool dirty() const { return dirty_; }
  void touch() { dirty_ = true; }  // settings changed, save soon
  // Add an event from outside the engine (tool sessions etc.)
  void addEvent(EventKind k, Severity sev, const std::string& text, uint32_t up, uint32_t epoch) {
    push(k, sev, text, up, epoch);
  }
  void clearDirty() { dirty_ = false; }

 private:
  void push(EventKind k, Severity sev, const std::string& text, uint32_t up, uint32_t epoch);

  std::deque<Event> events_;
  std::vector<Event> fresh_;
  int unread_ = 0;
  std::deque<JobRecord> history_;
  uint32_t totalJobs_ = 0, okJobs_ = 0;
  double printSeconds_ = 0;
  std::vector<MaintItem> maint_;
  Automation auto_;
  std::deque<TempSample> temps_;
  uint32_t lastTempAt_ = 0;

  // edge detection
  bool primed_ = false;
  JobState lastJob_ = JobState::Unknown;
  int lastStage_ = -1;
  std::vector<std::string> knownHms_;
  uint32_t lastUpdate_ = 0;
  uint32_t jobStart_ = 0;
  std::string jobFile_;
  bool watchBed_ = false;
  std::string jobGcode_;
  uint32_t lightOffAt_ = 0;
  std::vector<bool> maintWarned_;
  bool dirty_ = false;
};

