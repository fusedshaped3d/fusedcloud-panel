#include "activity.h"
#include "hms.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
constexpr size_t kMaxEvents = 40;
constexpr size_t kMaxHistory = 20;
constexpr uint32_t kMaxTickGap = 15;  // ignore gaps (sleep, reconnect) bigger than this

std::string shortName(const std::string& f) {
  std::string n = f.empty() ? "print" : f;
  return n.size() > 40 ? n.substr(0, 37) + "..." : n;
}
}  // namespace

Activity::Activity() {
  // Suggested intervals; adjust to your machines and materials.
  maint_ = {
    {"Clean build plate", 25, 0},
    {"Clean nozzle and wiper", 100, 0},
    {"Lubricate rods / rails", 200, 0},
    {"Check belt tension", 300, 0},
    {"Check the filament cutter", 400, 0},
    {"Replace AMS desiccant", 300, 0},
    {"Replace the carbon / air filter", 800, 0},
  };
  maintWarned_.assign(maint_.size(), false);
}

void Activity::push(EventKind k, Severity sev, const std::string& text, uint32_t up, uint32_t epoch) {
  Event e{k, sev, epoch, up, text};
  events_.push_back(e);
  while (events_.size() > kMaxEvents) events_.pop_front();
  fresh_.push_back(e);
  unread_++;
}

uint32_t Activity::jobElapsedMin(uint32_t up) const {
  return jobStart_ && up >= jobStart_ ? (up - jobStart_) / 60 : 0;
}

int Activity::dueCount() const {
  int n = 0;
  for (const MaintItem& m : maint_) n += isDue(m) ? 1 : 0;
  return n;
}

void Activity::markDone(size_t i) {
  if (i >= maint_.size()) return;
  maint_[i].doneAtH = printHours();
  if (i < maintWarned_.size()) maintWarned_[i] = false;
  dirty_ = true;
}

std::vector<std::string> Activity::update(const PrinterState& s, uint32_t up, uint32_t epoch, Commands& cmd) {
  std::vector<std::string> out;
  fresh_.clear();
  if (s.reports == 0) return out;
  JobState j = s.job();

  // ---- print hours (only while actually printing)
  if (lastUpdate_ && up > lastUpdate_ && up - lastUpdate_ <= kMaxTickGap && lastJob_ == JobState::Running &&
      j == JobState::Running) {
    printSeconds_ += up - lastUpdate_;
    if ((uint32_t)printSeconds_ % 600 == 0) dirty_ = true;
  }
  lastUpdate_ = up;

  // ---- temperature history
  if (!lastTempAt_ || up - lastTempAt_ >= kTempEverySec) {
    lastTempAt_ = up;
    temps_.push_back({s.nozzle, s.bed, s.chamber});
    while (temps_.size() > (size_t)kTempPoints) temps_.pop_front();
  }

  if (!primed_) {  // first report after boot: learn the state, don't announce it
    primed_ = true;
    lastJob_ = j;
    lastStage_ = s.stage;
    knownHms_ = s.hms;
    if (j == JobState::Running || j == JobState::Paused || j == JobState::Prepare) {
      jobStart_ = up;
      jobFile_ = s.file;
      jobGcode_ = s.gcodeFile;
    }
    return out;
  }

  bool wasActive = lastJob_ == JobState::Running || lastJob_ == JobState::Paused || lastJob_ == JobState::Prepare;
  bool isActive = j == JobState::Running || j == JobState::Paused || j == JobState::Prepare;

  // ---- job transitions
  if (!wasActive && isActive) {
    jobStart_ = up;
    jobFile_ = s.file;
      jobGcode_ = s.gcodeFile;
    watchBed_ = false;
    lightOffAt_ = 0;
    push(EventKind::JobStarted, Severity::Info, "Started " + shortName(s.file), up, epoch);
  }
  if (lastJob_ == JobState::Running && j == JobState::Paused) {
    if (stageNeedsUser(s.stage) && stageText(s.stage))
      push(EventKind::NeedsUser, Severity::Warning, std::string(stageText(s.stage)), up, epoch);
    else
      push(EventKind::JobPaused, Severity::Info, "Paused " + shortName(s.file), up, epoch);
  }
  if (lastJob_ == JobState::Paused && j == JobState::Running)
    push(EventKind::JobResumed, Severity::Info, "Resumed " + shortName(s.file), up, epoch);
  if (j == JobState::Paused && s.stage != lastStage_ && stageNeedsUser(s.stage) && lastJob_ == JobState::Paused &&
      stageText(s.stage))
    push(EventKind::NeedsUser, Severity::Warning, std::string(stageText(s.stage)), up, epoch);

  if (wasActive && (j == JobState::Finished || j == JobState::Failed)) {
    bool ok = j == JobState::Finished;
    JobRecord r;
    r.file = jobFile_.empty() ? s.file : jobFile_;
    r.success = ok;
    r.durationMin = jobElapsedMin(up);
    r.endEpoch = epoch;
    r.gcodeFile = !s.gcodeFile.empty() ? s.gcodeFile : jobGcode_;
    r.progress = ok ? 100 : s.progress;
    r.layer = s.layer;
    r.totalLayers = s.totalLayers;
    history_.push_back(r);
    while (history_.size() > kMaxHistory) history_.pop_front();
    totalJobs_++;
    if (ok) okJobs_++;
    dirty_ = true;
    char b[96];
    snprintf(b, sizeof b, "%s %s (%uh %02um)", ok ? "Finished" : "Failed / stopped", shortName(r.file).c_str(),
             (unsigned)(r.durationMin / 60), (unsigned)(r.durationMin % 60));
    push(ok ? EventKind::JobFinished : EventKind::JobFailed, ok ? Severity::Success : Severity::Error, b, up, epoch);
    jobStart_ = 0;

    // after-print automations
    if (ok) {
      if (auto_.fansOffAfterPrint) out.push_back(cmd.fan(Fan::Part, 0)), out.push_back(cmd.fan(Fan::Aux, 0)),
                                   out.push_back(cmd.fan(Fan::Chamber, 0));
      if (auto_.lightOffAfterPrint) lightOffAt_ = up + (uint32_t)std::max(0, auto_.lightOffDelayMin) * 60;
      // remind only if the bed was actually hot (no reminder for cold-bed prints)
      watchBed_ = auto_.bedCoolAlertC > 0 && !std::isnan(s.bed) && s.bed > auto_.bedCoolAlertC + 5;
    }
  }

  // ---- pause at layer (one-shot)
  if (auto_.pauseAtLayer > 0 && j == JobState::Running && s.layer >= auto_.pauseAtLayer) {
    out.push_back(cmd.pause());
    char b[64];
    snprintf(b, sizeof b, "Paused at layer %d as planned", s.layer);
    push(EventKind::LayerPause, Severity::Warning, b, up, epoch);
    auto_.pauseAtLayer = -1;
    dirty_ = true;
  }

  // ---- delayed light off
  if (lightOffAt_ && up >= lightOffAt_) {
    lightOffAt_ = 0;
    if (!isActive) out.push_back(cmd.light(false));
  }

  // ---- bed cool alert
  if (watchBed_ && !isActive && !std::isnan(s.bed) && s.bed <= auto_.bedCoolAlertC) {
    watchBed_ = false;
    char b[64];
    snprintf(b, sizeof b, "Bed is %d°C - part is ready to remove", (int)lroundf(s.bed));
    push(EventKind::BedCool, Severity::Success, b, up, epoch);
  }
  if (isActive) watchBed_ = false;

  // ---- new HMS codes
  for (const std::string& h : s.hms)
    if (std::find(knownHms_.begin(), knownHms_.end(), h) == knownHms_.end())
      {
        HmsInfo info = decodeHms(h);
        Severity sev = info.severity <= 2 ? Severity::Error : info.severity == 3 ? Severity::Warning : Severity::Info;
        push(EventKind::HmsAlert, sev, info.title + "  (HMS_" + h + ")", up, epoch);
      }
  knownHms_ = s.hms;

  // ---- maintenance due (once per item until marked done)
  for (size_t i = 0; i < maint_.size(); i++) {
    if (isDue(maint_[i]) && !maintWarned_[i]) {
      maintWarned_[i] = true;
      push(EventKind::MaintenanceDue, Severity::Warning, "Maintenance due: " + maint_[i].name, up, epoch);
    }
  }

  lastJob_ = j;
  lastStage_ = s.stage;
  return out;
}

std::string Activity::save() const {
  JsonDocument doc;
  doc["v"] = 1;
  doc["hours_s"] = (uint32_t)printSeconds_;
  doc["total"] = totalJobs_;
  doc["ok"] = okJobs_;
  JsonArray h = doc["hist"].to<JsonArray>();
  for (const JobRecord& r : history_) {
    JsonObject o = h.add<JsonObject>();
    o["f"] = r.file;
    o["s"] = r.success;
    o["d"] = r.durationMin;
    o["e"] = r.endEpoch;
    if (!r.gcodeFile.empty()) o["g"] = r.gcodeFile;
    if (r.progress >= 0) o["p"] = r.progress;
    if (r.totalLayers > 0) { o["l"] = r.layer; o["L"] = r.totalLayers; }
  }
  JsonArray m = doc["maint"].to<JsonArray>();
  for (const MaintItem& it : maint_) {
    JsonObject o = m.add<JsonObject>();
    o["n"] = it.name;
    o["i"] = it.intervalH;
    o["d"] = it.doneAtH;
  }
  JsonObject a = doc["auto"].to<JsonObject>();
  a["fans"] = auto_.fansOffAfterPrint;
  a["light"] = auto_.lightOffAfterPrint;
  a["lightMin"] = auto_.lightOffDelayMin;
  a["bedC"] = auto_.bedCoolAlertC;
  a["beep"] = auto_.beepOnFinish;
  std::string s;
  serializeJson(doc, s);
  return s;
}

bool Activity::load(const std::string& json) {
  JsonDocument doc;
  if (json.empty() || deserializeJson(doc, json)) return false;
  printSeconds_ = doc["hours_s"] | 0u;
  totalJobs_ = doc["total"] | 0u;
  okJobs_ = doc["ok"] | 0u;
  history_.clear();
  for (JsonObjectConst o : doc["hist"].as<JsonArrayConst>()) {
    JobRecord r;
    r.file = o["f"] | "";
    r.success = o["s"] | false;
    r.durationMin = o["d"] | 0u;
    r.endEpoch = o["e"] | 0u;
    r.gcodeFile = o["g"] | "";
    r.progress = o["p"] | -1;
    r.layer = o["l"] | -1;
    r.totalLayers = o["L"] | -1;
    history_.push_back(r);
  }
  JsonArrayConst m = doc["maint"];
  if (!m.isNull() && m.size() > 0) {
    std::vector<MaintItem> defaults = maint_;
    maint_.clear();
    for (JsonObjectConst o : m) maint_.push_back({o["n"] | "", o["i"] | 100.0f, o["d"] | 0.0f});
    for (const MaintItem& d : defaults) {   // items added in newer firmware
      bool have = false;
      for (const MaintItem& x : maint_) have |= x.name == d.name;
      if (!have) maint_.push_back({d.name, d.intervalH, printHours()});
    }
  }
  maintWarned_.assign(maint_.size(), false);
  for (size_t i = 0; i < maint_.size(); i++) maintWarned_[i] = isDue(maint_[i]);  // don't re-announce after reboot
  JsonObjectConst a = doc["auto"];
  if (!a.isNull()) {
    auto_.fansOffAfterPrint = a["fans"] | false;
    auto_.lightOffAfterPrint = a["light"] | false;
    auto_.lightOffDelayMin = a["lightMin"] | 10;
    auto_.bedCoolAlertC = a["bedC"] | 35;
    auto_.beepOnFinish = a["beep"] | true;
  }
  dirty_ = false;
  return true;
}
