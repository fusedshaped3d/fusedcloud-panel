// Web demo: the real panel UI compiled to WebAssembly. Printers are simulated
// in this file and react to the same MQTT commands the panel sends a real
// printer; the printer storage is an in-memory set of 3MF files.
#include <algorithm>
#include <deque>
#include "core/fused_pair.h"
#include <ArduinoJson.h>
#include <lvgl.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Arduino.h"
#include "file_service.h"
#include "platform.h"
#include "printer_link.h"
#include "printers.h"
#include "settings.h"
#include "terminal.h"
#include "thumbnail.h"
#include "ui.h"
#include "web_files_data.h"
namespace ui { void kmodeGoTo(int page); void launcherShow(int); void launcherWifiFirst(); void uiSleepNow(); void uiWake(); bool uiAsleep(); bool uiSplashShowing(); void kmodeRun(const std::string&); void launcherOpenPrinter(int); }
static void run_g(const std::string& g);

#define EXPORT(n) __attribute__((export_name(#n)))

// ------------------------------------------------------------------ clock
static uint32_t gMs = 0;          // demo milliseconds since start
static uint32_t gUp = 5 * 3600;   // panel uptime (s)
static int gTzMin = 330;
static uint32_t gEpoch0 = 1764000000u;
static uint32_t tick() { return gMs; }

// ------------------------------------------------------------------ platform stubs
EspClass ESP;
SerialT Serial;
static PanelSettings gs;
PanelSettings& settings() { return gs; }
void settingsLoad() {}
void settingsSave() {}
void settingsFactoryReset() {}
bool wifiSetup(bool) { return true; }
void bootStep(int) {}
const char* const kPanelFirmwareVersion = "0.14.0-web";
std::string panelIp() { return "192.168.1.77"; }
int wifiRssi() { return -52; }
// simulated Wi-Fi for the setup page
namespace {
std::string wSsid = "PHEONIX-Workshop"; uint32_t wScanAt = 0, wConnAt = 0; bool wScan = false, wConn = false, wOk = true; std::string wPend;
std::vector<std::string> wSaved = {"PHEONIX-Workshop", "PHEONIX-Office"};
OtaInfo wOta; uint32_t wOtaAt = 0; std::string wOtaUrl = "https://pheonixlogos3d.in/panel/latest.json"; uint32_t wWebUntil = 0;
}
std::vector<std::string> wifiSavedList() { return wSaved; }
// ---- Fused Display pairing sim: printer 5 (Fused Trident) shows a code after demo_show_code()
std::string gSimCode;   // "" = no code showing
int gSimTries = 5;
namespace { PairProgress wPair; uint32_t wPairAt = 0; std::string wPairCode, wPairHint; }
// ---- SD card sim: a 16 GB card in memory
std::map<std::string, std::string> gSd;
SdInfo sdInfo() { SdInfo i; i.ready = true; i.total = 15931539456ULL; i.type = "SDHC"; for (auto& f : gSd) i.used += f.second.size(); i.used += 312000000ULL; return i; }
bool sdAppend(const char* p, const std::string& l) { gSd[p] += l + "\n"; return true; }
bool sdWrite(const char* p, const std::string& d) { gSd[p] = d; return true; }
bool sdRead(const char* p, std::string& o, size_t m) { auto it = gSd.find(p); if (it == gSd.end()) return false; o = it->second.substr(0, m); return true; }
std::string panelDisplayId() { return "TP-3F9A-12C0"; }
std::string panelMac() { return "24:6F:3F:9A:12:C0"; }
void fusedPairBegin(const std::string& code, const std::string& hint) {
  wPair = PairProgress(); wPair.step = PairStep::Searching; wPair.msg = "Looking for Fused OS printers on this Wi-Fi...";
  wPairAt = lv_tick_get(); wPairCode = fpair::normCode(code); wPairHint = hint;
}
PairProgress fusedPairPoll() {
  uint32_t t = lv_tick_get() - wPairAt;
  if (wPair.step == PairStep::Searching && t > 1200) { wPair.step = PairStep::Pairing; wPair.found = 1; wPair.msg = "Checking the code with 1 printer..."; }
  if (wPair.step == PairStep::Pairing && t > 2000) {
    std::string want = fpair::normCode(gSimCode);
    if (want.empty()) { wPair.step = PairStep::Failed; wPair.err = "expired"; wPair.msg = "No printer is showing this code. Open Connect phone > Display on the printer and tap Show access code."; }
    else if (want != wPairCode) {
      wPair.step = PairStep::Failed; wPair.err = --gSimTries > 0 ? "bad_code" : "locked"; wPair.triesLeft = gSimTries;
      wPair.msg = gSimTries > 0 ? "Wrong code. " + std::to_string(gSimTries) + " tries left." : "Too many wrong codes. Show a new code on the printer.";
      if (gSimTries <= 0) gSimCode.clear();
    } else {
      wPair.step = PairStep::Done; wPair.printerId = "FX-7Q2M-K9PD-3HTA"; wPair.name = "Fused Trident"; wPair.host = "192.168.1.70";
      wPair.dport = 7131; wPair.token = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8"; wPair.msg = "Paired with Fused Trident";
      gSimCode.clear();
    }
  }
  return wPair;
}
void fusedPairCancel() { wPair = PairProgress(); }
void wifiForget(const std::string& ss) { wSaved.erase(std::remove(wSaved.begin(), wSaved.end(), ss), wSaved.end()); }
OtaInfo otaInfo() {
  uint32_t t = lv_tick_get() - wOtaAt;
  if (wOta.state == OtaState::Checking && t > 1500) {
    if (wOtaUrl.empty()) { wOta.state = OtaState::Failed; wOta.message = "No update address set"; }
    else { wOta.state = OtaState::Available; wOta.latest = "0.12.0"; wOta.notes = "Faster Moonraker polling, Elegoo preview"; }
  }
  if (wOta.state == OtaState::Installing) {
    wOta.pct = std::min(100, (int)(t / 60));
    if (wOta.pct >= 100) { wOta.state = OtaState::Done; wOta.message = "Updated. Restarting..."; }
  }
  return wOta;
}
void otaCheck() { wOta = OtaInfo(); wOta.state = OtaState::Checking; wOtaAt = lv_tick_get(); }
void otaInstall() { if (wOta.state == OtaState::Available) { wOta.state = OtaState::Installing; wOta.pct = 0; wOtaAt = lv_tick_get(); } }
std::string otaManifestUrl() { return wOtaUrl; }
void otaSetManifestUrl(const std::string& u) { wOtaUrl = u; }
void otaAllowWebUpload(bool on) { wWebUntil = on ? lv_tick_get() + 600000 : 0; }
bool otaWebUploadAllowed() { return wWebUntil && (int32_t)(wWebUntil - lv_tick_get()) > 0; }
void wifiScanStart() { wScan = true; wScanAt = lv_tick_get(); }
bool wifiScanResult(std::vector<WifiNet>& out) {
  if (!wScan || lv_tick_get() - wScanAt < 1500) return false;
  wScan = false;
  out = {{"PHEONIX-Workshop", -48, true}, {"PHEONIX-Office", -61, true}, {"Airtel_5G_Home", -70, true},
         {"JioFiber-2.4G", -76, true}, {"Guest", -82, false}, {"Printer-Lab", -88, true}};
  return true;
}
void wifiConnectTo(const std::string& ssid, const std::string& pass) { wPend = ssid; wConn = true; wConnAt = lv_tick_get(); wOk = pass.size() >= 8 || ssid == "Guest"; }
WifiState wifiState() {
  if (wConn) {
    if (lv_tick_get() - wConnAt < 2500) return WifiState::Connecting;
    wConn = false;
    if (wOk) {
      wSsid = wPend;
      wSaved.erase(std::remove(wSaved.begin(), wSaved.end(), wSsid), wSaved.end());
      wSaved.insert(wSaved.begin(), wSsid);
    } else { wSsid = ""; return WifiState::Failed; }
  }
  return wSsid.empty() ? WifiState::Off : WifiState::Connected;
}
std::string wifiSsid() { return wSsid; }
uint32_t freeHeapKb() { return 182; }
uint32_t freePsramKb() { return 6420; }
uint32_t uptimeSec() { return gUp; }
void panelRestart() {}
void setBacklightPct(uint8_t) {}
int displayPclkMhz() { return 14; }
void displaySetPclkMhz(int) {}
void timeSyncBegin(int) {}
uint32_t epochNow() { return gEpoch0 + gMs / 1000; }
bool localTimeHM(int m, char* out, size_t n) {
  uint32_t e = epochNow() + (gTzMin + m) * 60;
  int mins = (e / 60) % (24 * 60);
  snprintf(out, n, "%02d:%02d", mins / 60, mins % 60);
  return true;
}
std::string fmtEpoch(uint32_t e) {
  if (!e) return "";
  time_t t = (time_t)e + gTzMin * 60;
  struct tm tm;
  gmtime_r(&t, &tm);
  static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  char b[32];
  snprintf(b, sizeof b, "%d %s %02d:%02d", tm.tm_mday, mon[tm.tm_mon], tm.tm_hour, tm.tm_min);
  return b;
}
static std::map<std::string, std::string> gStore;
std::string storeLoad(const char* k) { return gStore[k]; }
void storeSave(const char* k, const std::string& v) { gStore[k] = v; }
void beep(int) {}
void beepLoop() {}

// ------------------------------------------------------------------ simulated printers
struct SimJob {
  std::string file, gcode;
  int phase = 0;            // 0 none, 1 prepare, 2 running, 3 paused
  float progress = 0;       // 0..100
  int totalMin = 60, layers = 200;
  uint32_t phaseMs = 0;
  int prepStage = 2;
};
struct SimFil {           // filament change in progress
  bool on = false;
  int target = 255, temp = 220;
  uint32_t ms = 0;
};
struct Sim {
  std::string model;
  float nozzle = 27, bed = 25, chamber = 26;
  float nozzleT = 0, bedT = 0, chamberT = 0;
  int fanPart = 0, fanAux = 0, fanCham = 0;   // 0..15
  bool chamberLight = true, workLight = false;
  int speed = 2, stage = 255, trayNow = 255, trayTar = 255;
  std::string state = "IDLE";
  SimJob job;
  SimFil fil;
  int calib = 0;
  uint32_t calibMs = 0;
  std::vector<std::string> hms;
  long printError = 0;
  std::string amsJson;
  std::string acks;
  std::vector<std::pair<uint32_t, std::string>> pendingReports;   // delayed printer answers
  uint32_t rfidUntil = 0;
  std::vector<int> skipped;
  long homeFlag = 0;                       // bit0 X, bit1 Y, bit2 Z homed
  int homePhase = 0;                       // 0 none, 1 heating, 2 XY, 3 Z
  uint32_t homeMs = 0;
  int homeRestore = -1;
  std::vector<int> calSeq;                 // calibration stages still to run
  uint32_t calStepMs = 0;
};
static Sim sims[4];

static void report(int i, const std::string& json) {
  PrinterState& s = printers().slot(i).link.state();
  s.applyReport(json.c_str(), json.size());
}

static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

// Report every unit (ids only, so the panel keeps their data) with extra fields for one unit.
static std::string amsPatch(int i, int unitId, const std::string& unitExtra) {
  const PrinterState& st = printers().slot(i).link.state();
  std::string j = "{\"print\":{\"ams\":{\"ams\":[";
  bool first = true;
  for (const AmsUnit& u : st.ams) {
    j += std::string(first ? "" : ",") + "{\"id\":\"" + std::to_string(u.id) + "\"";
    if (u.id == unitId && !unitExtra.empty()) j += "," + unitExtra;
    j += "}";
    first = false;
  }
  return j + "]}}}";
}

static void simCommand(int i, const std::string& json) {
  Sim& s = sims[i];
  JsonDocument d;
  if (deserializeJson(d, json)) return;
  JsonObject root = d.as<JsonObject>();
  std::string section = root.begin() != root.end() ? root.begin()->key().c_str() : "print";
  JsonObject p = d[section];
  std::string cmd = p["command"] | "";
  std::string seq = p["sequence_id"] | "0";
  if (cmd == "pause" && s.job.phase == 2) { s.job.phase = 3; s.state = "PAUSE"; s.stage = 16; }
  else if (cmd == "resume" && s.job.phase == 3) { s.job.phase = 2; s.state = "RUNNING"; s.stage = 0; s.hms.clear(); s.printError = 0; }
  else if (cmd == "stop" && s.job.phase) { s.job.phase = 0; s.state = "FAILED"; s.stage = 255; s.nozzleT = s.bedT = 0; s.hms.clear(); s.printError = 0; }
  else if (cmd == "print_speed") s.speed = clampi(atoi((const char*)(p["param"] | "2")), 1, 4);
  else if (cmd == "ledctrl") {
    bool on = std::string(p["led_mode"] | "off") == "on";
    if (std::string(p["led_node"] | "") == "work_light") s.workLight = on; else s.chamberLight = on;
  } else if (cmd == "gcode_line") {
    std::string g = p["param"] | "";
    size_t pos = 0;
    bool homeAfter = false;
    while (pos < g.size()) {
      size_t e = g.find('\n', pos);
      std::string line = g.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
      pos = e == std::string::npos ? g.size() : e + 1;
      auto num = [&](char k) { size_t a = line.find(std::string(" ") + k); return a == std::string::npos ? -1 : atoi(line.c_str() + a + 2); };
      if (!line.rfind("M104", 0) || !line.rfind("M109", 0)) s.nozzleT = std::max(0, num('S'));
      else if (!line.rfind("M140", 0) || !line.rfind("M190", 0)) s.bedT = std::max(0, num('S'));
      else if (!line.rfind("M141", 0)) s.chamberT = std::max(0, num('S'));
      else if (!line.rfind("M106", 0)) {
        int fan = num('P'), v = clampi(num('S'), 0, 255) * 15 / 255;
        if (fan == 2) s.fanAux = v; else if (fan == 3) s.fanCham = v; else s.fanPart = v;
      } else if (!line.rfind("G28", 0) && s.job.phase == 0) {
        s.homePhase = s.nozzleT >= 100 && s.nozzle < s.nozzleT - 5 ? 1 : 2;
        s.homeMs = 0;
        s.homeFlag = 0;
        homeAfter = true;
      }
      if (!line.rfind("M104", 0) && homeAfter) s.homeRestore = std::max(0, num('S'));
    }
    if (s.homeRestore >= 0 && s.homePhase) s.nozzleT = std::max(s.nozzleT, 140.0f);
  } else if (cmd == "project_file" && s.job.phase == 0) {
    std::string url = p["url"] | "";
    std::string name = p["subtask_name"] | "";
    s.job = SimJob();
    s.skipped.clear();
    s.job.file = name.size() > 4 ? name.substr(0, name.size() - 4) : name;
    s.job.gcode = p["param"] | "Metadata/plate_1.gcode";
    s.job.phase = 1;
    s.job.totalMin = 45 + (int)(name.size() * 7) % 90;
    s.job.layers = 120 + (int)(name.size() * 13) % 200;
    s.state = "PREPARE";
    s.stage = 2;
    s.bedT = 60;
    s.nozzleT = 140;
    JsonArray m = p["ams_mapping"];
    for (JsonVariant v : m)
      if (v.as<int>() >= 0) { s.trayNow = v.as<int>(); break; }
    s.hms.clear();
    s.printError = 0;
  } else if (cmd == "ams_change_filament") {
    s.fil.on = true;
    s.fil.target = p["target"] | 255;
    s.fil.temp = p["tar_temp"] | 220;
    s.fil.ms = 0;
    s.nozzleT = s.fil.temp;
    s.trayTar = s.fil.target;
  } else if (cmd == "calibration") {
    int opt = p["option"] | 0;
    s.calSeq.clear();
    s.calSeq.push_back(13);
    if (opt & (1 | 4)) s.calSeq.push_back(2);
    if (opt & 1) s.calSeq.push_back(12);
    if (opt & 4) s.calSeq.push_back(1);
    if (opt & 2) s.calSeq.push_back(3);
    if (opt & 8) s.calSeq.push_back(25);
    s.calStepMs = 0;
    s.homeFlag = 0;
    s.state = "IDLE";
  } else if (cmd == "ams_filament_setting") {
    int amsId = p["ams_id"] | 0, tray = p["tray_id"] | 0;
    std::string type = p["tray_type"] | "PLA", color = p["tray_color"] | "FFFFFFFF";
    const PrinterState& st = printers().slot(i).link.state();
    std::string j;
    if (amsId == 255) {
      j = "{\"print\":{\"vt_tray\":{\"id\":\"254\",\"tray_type\":\"" + type + "\",\"tray_color\":\"" + color + "\"}}}";
    } else {
      int sl = p["slot_id"] | tray % 4;
      (void)st;
      j = amsPatch(i, amsId, "\"tray\":[{\"id\":\"" + std::to_string(sl) + "\",\"tray_type\":\"" + type + "\",\"tray_color\":\"" + color +
                                 "\",\"remain\":-1,\"tray_info_idx\":\"" + std::string(p["tray_info_idx"] | "") + "\"}]");
    }
    s.pendingReports.push_back({gMs + 600, j});
  } else if (cmd == "ams_filament_drying") {
    int unit = p["ams_id"] | 0, mode = p["mode"] | 0, temp = p["temp"] | 0, hours = p["duration"] | 0;
    if (mode == 1)
      s.pendingReports.push_back({gMs + 800, amsPatch(i, unit, "\"dry_time\":\"" + std::to_string(hours * 60) + "\",\"dry_temp\":\"" +
                                                             std::to_string(temp) + "\",\"temp\":\"" + std::to_string(temp - 6) + "\"")});
    else
      s.pendingReports.push_back({gMs + 800, amsPatch(i, unit, "\"dry_time\":\"0\",\"temp\":\"30.0\"")});
  } else if (cmd == "extrusion_cali_get") {
    s.pendingReports.push_back({gMs + 300, R"({"print":{"command":"extrusion_cali_get","nozzle_diameter":"0.4","filaments":[
      {"cali_idx":1,"filament_id":"GFL99","name":"Generic PLA 0.4","k_value":"0.020"},
      {"cali_idx":2,"filament_id":"GFA00","name":"Bambu PLA Basic white","k_value":"0.018"},
      {"cali_idx":3,"filament_id":"GFG99","name":"Generic PETG 0.4","k_value":"0.042"},
      {"cali_idx":4,"filament_id":"GFG99","name":"Overture PETG blue","k_value":"0.038"},
      {"cali_idx":5,"filament_id":"GFU99","name":"TPU 95A","k_value":"0.080"}]}})"});
  } else if (cmd == "extrusion_cali_sel" || cmd == "extrusion_cali_set") {
    int amsId = p["ams_id"] | 0, slot = p["slot_id"] | 0, tray = p["tray_id"] | 0;
    float k = 0.02f;
    int cali = cmd == "extrusion_cali_sel" ? (int)(p["cali_idx"] | -1) : -1;
    static const float ks[] = {0.02f, 0.020f, 0.018f, 0.042f, 0.038f, 0.080f};
    if (cmd == "extrusion_cali_set") k = p["k_value"] | 0.02f;
    else if (cali >= 0 && cali <= 5) k = ks[cali];
    char b[160];
    if (cmd == "extrusion_cali_set") { amsId = tray == 254 ? 255 : tray / 4; slot = tray % 4; }
    if (amsId == 255 || tray == 254) {
      snprintf(b, sizeof b, "{\"print\":{\"vt_tray\":{\"id\":\"254\",\"k\":%.3f,\"cali_idx\":%d}}}", k, cali);
      s.pendingReports.push_back({gMs + 500, b});
    } else {
      snprintf(b, sizeof b, "\"tray\":[{\"id\":\"%d\",\"k\":%.3f,\"cali_idx\":%d}]", slot, k, cali);
      s.pendingReports.push_back({gMs + 500, amsPatch(i, amsId, b)});
    }
  } else if (cmd == "ams_get_rfid") {
    s.stage = 255;
    s.rfidUntil = gMs + 2500;     // "reading" for a moment
  } else if (cmd == "skip_objects") {
    for (JsonVariant v : p["obj_list"].as<JsonArray>()) s.skipped.push_back(v.as<int>());
  } else if (cmd == "clean_print_error") {
    s.hms.clear(); s.printError = 0;
  }
  if (cmd != "pushall" && cmd != "get_version" && !cmd.empty()) {
    std::string ack = "{\"" + section + "\":{\"command\":\"" + cmd + "\",\"sequence_id\":\"" + seq + "\",\"result\":\"success\"}}";
    report(i, ack);
    if (i == printers().activeIndex()) terminal().onMessage(ack.c_str(), ack.size(), gUp);
  }
}

static float approach(float cur, float target, float upPerS, float downPerS, float ms) {
  float amb = 26;
  float goal = target > 0 ? target : amb;
  float rate = (goal > cur ? upPerS : downPerS) * ms / 1000.0f;
  if (fabsf(goal - cur) <= rate) return goal + (target > 0 ? (float)((gMs / 700) % 3) * 0.2f - 0.2f : 0);
  return cur + (goal > cur ? rate : -rate);
}

static void simStep(int i, uint32_t ms) {
  Sim& s = sims[i];
  for (size_t k = 0; k < s.pendingReports.size();) {
    if (gMs >= s.pendingReports[k].first) {
      report(i, s.pendingReports[k].second);
      s.pendingReports.erase(s.pendingReports.begin() + k);
    } else {
      k++;
    }
  }
  s.nozzle = approach(s.nozzle, s.nozzleT, 22, 6, ms);
  s.bed = approach(s.bed, s.bedT, 3.5f, 0.8f, ms);
  float chamberGoal = s.chamberT > 0 ? s.chamberT : (s.bed > 50 ? 26 + (s.bed - 26) * 0.25f : 26);
  s.chamber = approach(s.chamber, chamberGoal, 0.3f, 0.2f, ms);

  // print job
  SimJob& j = s.job;
  if (j.phase == 1) {
    j.phaseMs += ms;
    if (s.bed < s.bedT - 2) s.stage = 2;
    else if (j.phaseMs < 9000) s.stage = 1;   // bed leveling
    else { s.nozzleT = 220; s.stage = s.nozzle < 215 ? 7 : 14; }
    if (j.phaseMs > 9000 && s.nozzle >= 218) { j.phase = 2; s.state = "RUNNING"; s.stage = 0; s.fanPart = 0; }
  } else if (j.phase == 2) {
    float rate = 100.0f / 240000.0f * (s.speed == 1 ? 0.6f : s.speed == 3 ? 1.4f : s.speed == 4 ? 2.0f : 1.0f);
    j.progress += rate * ms;
    if (j.progress > 2 && s.fanPart == 0) s.fanPart = 15;
    if (s.fanAux == 0 && j.progress > 5 && s.model != "A1" && s.model != "A1 mini") s.fanAux = 6;
    if (j.progress >= 100) {
      j.progress = 100; j.phase = 0; s.state = "FINISH"; s.stage = 255;
      s.nozzleT = 0; s.bedT = 0; s.fanPart = 0; s.fanAux = 0;
    }
  }
  // filament change: heat -> retract -> feed -> purge
  if (s.fil.on) {
    s.fil.ms += ms;
    bool unload = s.fil.target == 255;
    s.stage = unload ? 22 : 24;
    if (s.nozzle < s.fil.temp - 5) s.fil.ms = std::min<uint32_t>(s.fil.ms, 500);
    else if (s.fil.ms > 2500 && s.trayNow != 255 && s.trayNow != s.fil.target) s.trayNow = 255;
    if (!unload && s.fil.ms > 6000) s.trayNow = s.fil.target;
    if (s.fil.ms > (unload ? 5000u : 10000u)) {
      s.fil.on = false;
      s.stage = 255;
      s.trayTar = 255;
      s.nozzleT = 0;
    }
  }
  if (s.homePhase) {
    s.homeMs += ms;
    if (s.homePhase == 1) {
      s.stage = 7;
      if (s.nozzle >= s.nozzleT - 3) { s.homePhase = 2; s.homeMs = 0; }
    } else if (s.homePhase == 2) {
      s.stage = 13;
      if (s.homeMs > 2500) { s.homeFlag |= 3; s.homePhase = 3; s.homeMs = 0; }
    } else {
      s.stage = 13;
      if (s.homeMs > 2500) {
        s.homeFlag |= 4;
        s.homePhase = 0;
        s.stage = 255;
        if (s.homeRestore >= 0) { s.nozzleT = s.homeRestore; s.homeRestore = -1; }
      }
    }
  }
  if (!s.calSeq.empty()) {
    s.calStepMs += ms;
    int st = s.calSeq.front();
    s.stage = st;
    bool next = false;
    if (st == 2) { s.bedT = 60; next = s.bed >= 58; }
    else next = s.calStepMs > (st == 13 ? 2500u : st == 1 ? 7000u : 5000u);
    if (st == 13 && next) s.homeFlag = 7;
    if (next) {
      s.calSeq.erase(s.calSeq.begin());
      s.calStepMs = 0;
      if (s.calSeq.empty()) { s.stage = 255; s.bedT = 0; }
    }
  }
  if (s.calib) {
    s.calibMs += ms;
    if (s.calib == 13) { if (s.calibMs > 4000) { s.calib = 0; s.stage = 255; } }
    else if (s.calibMs > 6000) {
      s.calibMs = 0;
      s.calib = s.calib == 1 ? 3 : s.calib == 3 ? 25 : 0;
      s.stage = s.calib ? s.calib : 255;
    }
  }
}

static std::string simReport(int i) {
  Sim& s = sims[i];
  JsonDocument d;
  JsonObject p = d["print"].to<JsonObject>();
  p["command"] = "push_status";
  p["gcode_state"] = s.state;
  p["stg_cur"] = s.stage;
  p["nozzle_temper"] = roundf(s.nozzle * 10) / 10;
  p["nozzle_target_temper"] = s.nozzleT;
  p["bed_temper"] = roundf(s.bed * 10) / 10;
  p["bed_target_temper"] = s.bedT;
  p["chamber_temper"] = roundf(s.chamber * 10) / 10;
  p["spd_lvl"] = s.speed;
  p["cooling_fan_speed"] = std::to_string(s.fanPart);
  p["big_fan1_speed"] = std::to_string(s.fanAux);
  p["big_fan2_speed"] = std::to_string(s.fanCham);
  p["print_error"] = s.printError;
  p["home_flag"] = s.homeFlag;
  JsonArray h = p["hms"].to<JsonArray>();
  for (const std::string& code : s.hms) {
    unsigned a, b, c, e;
    if (sscanf(code.c_str(), "%4X_%4X_%4X_%4X", &a, &b, &c, &e) == 4) {
      JsonObject o = h.add<JsonObject>();
      o["attr"] = (long)((a << 16) | b);
      o["code"] = (long)((c << 16) | e);
    }
  }
  JsonArray l = p["lights_report"].to<JsonArray>();
  JsonObject c1 = l.add<JsonObject>();
  c1["node"] = "chamber_light";
  c1["mode"] = s.chamberLight ? "on" : "off";
  JsonObject c2 = l.add<JsonObject>();
  c2["node"] = "work_light";
  c2["mode"] = s.workLight ? "on" : "off";
  JsonArray so = p["s_obj"].to<JsonArray>();
  for (int id : s.skipped) so.add(id);
  if (s.job.phase || s.state == "FINISH" || s.state == "FAILED") {
    p["subtask_name"] = s.job.file;
    p["gcode_file"] = s.job.gcode;
    p["mc_percent"] = (int)s.job.progress;
    p["mc_remaining_time"] = (int)(s.job.totalMin * (100 - s.job.progress) / 100);
    p["layer_num"] = (int)(s.job.layers * s.job.progress / 100);
    p["total_layer_num"] = s.job.layers;
  }
  JsonObject ams = p["ams"].to<JsonObject>();
  ams["tray_now"] = std::to_string(s.trayNow);
  ams["tray_tar"] = std::to_string(s.trayTar);
  std::string out;
  serializeJson(d, out);
  return out;
}


// ------------------------------------------------------------------ Klipper printers (simulated Moonraker)
#include "moonraker.h"
struct KSim {
  bool fused = false, used = false;
  std::string name, state = "standby", file;
  float progress = 0, dur = 0, speedFactor = 1;
  float ext[2] = {25, 25}, extT[2] = {0, 0}, bed = 25, bedT = 0, chamber = 28, fan = 0, aux = 0, light = 1;
  int tools = 1, activeTool = 0, layer = 0, layers = 0;
  std::string homed = "";
  std::vector<std::string> objects, excluded;
  std::string guard = "watching", guardAlert = "";
  int health = 96;
  std::vector<std::string> healthAlerts;
  int dryTemp = 0, dryLeft = 0;
  float dryer = 25;
  bool plr = false;
  std::string message;
  std::string klippy = "ready";
  // full Klipper / Fused screens
  struct CLine { double t; std::string type, msg; };
  std::vector<CLine> console;
  double clock = 1000;
  bool guardEnabled = true;
  float threshold = 0.6f;
  std::map<std::string, std::pair<bool, std::string>> checks;
  float led = 1.0f;
  bool pairing = false;
  std::vector<std::string> maintDone;
  std::vector<std::vector<float>> mesh;
  float pos[4] = {150, 150, 10, 0}, zoff = 0, flow = 1;
  bool relative = false;
  std::string afcLane = "lane2";
  float rLen = 0.8f, rSpeed = 35;
  std::deque<std::pair<uint32_t, std::string>> later;   // timed console lines: a calibration in progress
  bool busy() const { return !later.empty(); }
  void sayAt(uint32_t ms, const std::string& m) { later.push_back({lv_tick_get() + ms, m}); }
  void say(const std::string& m, const char* type = "response") { console.push_back({clock += 0.01, type, m}); if (console.size() > 100) console.erase(console.begin()); }
};
static KSim ksims[6];

static std::string ksimList(const KSim& k) {
  std::string o = R"({"result":{"objects":["webhooks","print_stats","virtual_sdcard","display_status","heater_bed","toolhead","gcode_move","fan","idle_timeout","exclude_object","configfile","extruder")";
  if (k.tools > 1) o += R"(,"extruder1")";
  if (!k.fused) o += R"(,"firmware_retraction")";
  if (!k.fused) o += R"(,"AFC","AFC_BoxTurtle Turtle_1","AFC_stepper lane1","AFC_stepper lane2","AFC_stepper lane3","AFC_stepper lane4")";
  o += R"(,"temperature_sensor chamber","fan_generic aux_fan","led case_light","gcode_macro PRINT_START","gcode_macro PRINT_END","gcode_macro LOAD_FILAMENT","gcode_macro UNLOAD_FILAMENT","gcode_macro CLEAN_NOZZLE")";
  o += R"(,"bed_mesh","probe","quad_gantry_level")";
  if (k.fused) o += R"(,"resonance_tester","adxl345","tmc2209 stepper_x","tmc2209 stepper_y","gcode_macro FUSED_PA_SCAN","gcode_macro FUSED_TOOL_CAL","gcode_macro FUSED_STEP_CHECK","heater_generic dryer","save_variables","gcode_macro _FUSED_GUARD","gcode_macro _FUSED_HEALTH","gcode_macro _FUSED_MAINT","gcode_macro _FUSED_DRY","gcode_macro _FUSED_TOOLS","gcode_macro _FUSED_PLR","gcode_macro FUSED_SELFTEST","gcode_macro FUSED_RESONANCE_TEST","gcode_macro FUSED_BELT_TEST","gcode_macro FUSED_MOTOR_NOISE","gcode_macro FUSED_MESH","gcode_macro FUSED_SETUP","gcode_macro FUSED_DRY","gcode_macro FUSED_DRY_STOP","gcode_macro FUSED_PLR_RESUME","gcode_macro FUSED_PLR_CLEAR","gcode_macro FUSED_GUARD_DISMISS","gcode_macro FUSED_LIGHTS_ON","gcode_macro FUSED_LIGHTS_OFF")";
  return o + "]}}";
}
static std::string ksimQuery(const KSim& k) {
  JsonDocument d;
  JsonObject st = d["result"]["status"].to<JsonObject>();
  st["webhooks"]["state"] = k.klippy;
  st["webhooks"]["state_message"] = k.klippy == "ready" ? "Printer is ready" : "MCU 'mcu' shutdown: Timer too close";
  st["print_stats"]["state"] = k.state;
  st["print_stats"]["filename"] = k.file;
  st["print_stats"]["print_duration"] = k.dur;
  st["print_stats"]["info"]["current_layer"] = k.layer;
  st["print_stats"]["info"]["total_layer"] = k.layers;
  st["display_status"]["progress"] = k.progress;
  st["display_status"]["message"] = k.message;
  st["virtual_sdcard"]["progress"] = k.progress;
  for (int t = 0; t < k.tools; t++) {
    std::string n = t ? "extruder" + std::to_string(t) : "extruder";
    st[n]["temperature"] = k.ext[t];
    st[n]["target"] = k.extT[t];
  }
  st["heater_bed"]["temperature"] = k.bed;
  st["heater_bed"]["target"] = k.bedT;
  st["temperature_sensor chamber"]["temperature"] = k.chamber;
  st["fan"]["speed"] = k.fan;
  st["fan_generic aux_fan"]["speed"] = k.aux;
  JsonArray cd = st["led case_light"]["color_data"].to<JsonArray>();
  JsonArray c0 = cd.add<JsonArray>();
  for (int i = 0; i < 4; i++) c0.add(i == 3 ? 0.f : k.light);
  st["toolhead"]["homed_axes"] = k.homed;
  st["toolhead"]["extruder"] = k.activeTool ? "extruder" + std::to_string(k.activeTool) : std::string("extruder");
  st["gcode_move"]["speed_factor"] = k.speedFactor;
  st["gcode_move"]["extrude_factor"] = k.flow;
  { JsonArray ho = st["gcode_move"]["homing_origin"].to<JsonArray>(); ho.add(0); ho.add(0); ho.add(k.zoff); ho.add(0); }
  { JsonArray ps = st["toolhead"]["position"].to<JsonArray>(); for (float v : k.pos) ps.add(v); }
  if (!k.mesh.empty()) {
    JsonObject bm = st["bed_mesh"].to<JsonObject>();
    bm["profile_name"] = "default";
    JsonArray pm = bm["probed_matrix"].to<JsonArray>();
    for (auto& r : k.mesh) { JsonArray a = pm.add<JsonArray>(); for (float v : r) a.add(v); }
    JsonArray mn = bm["mesh_min"].to<JsonArray>(); mn.add(25); mn.add(25);
    JsonArray mx = bm["mesh_max"].to<JsonArray>(); mx.add(275); mx.add(275);
  }
  JsonArray objs = st["exclude_object"]["objects"].to<JsonArray>();
  if (k.state == "printing" || k.state == "paused")
    for (const char* n : {"gear_left", "gear_right", "hub_cap", "spacer"}) objs.add<JsonObject>()["name"] = n;
  JsonArray ex = st["exclude_object"]["excluded_objects"].to<JsonArray>();
  for (auto& e : k.excluded) ex.add(e);
  st["exclude_object"]["current_object"] = k.state == "printing" ? "gear_left" : "";
  st["configfile"]["settings"]["printer"]["kinematics"] = "corexy";
  st["configfile"]["settings"]["bed_mesh"]["probe_count"][0] = 5;
  st["configfile"]["settings"]["bed_mesh"]["probe_count"][1] = 5;
  st["configfile"]["settings"]["gcode_macro print_start"]["gcode"] = "{% set BED = params.BED|default(60)|float %}\n{% set EXTRUDER = params.EXTRUDER|default(220)|float %}\n{% set CHAMBER = params.CHAMBER|default(0) %}\nM190 S{BED}";
  st["configfile"]["settings"]["gcode_macro load_filament"]["gcode"] = "{% set temp = params.TEMP|default(230)|int %}\n{% set len = params.LENGTH|default(100) %}\nM109 S{temp}";
  st["configfile"]["settings"]["gcode_macro unload_filament"]["gcode"] = "{% set temp = params.TEMP|default(230)|int %}\nM109 S{temp}";
  st["configfile"]["settings"]["gcode_macro clean_nozzle"]["gcode"] = "G1 X10 Y300";
  if (!k.fused) {
    st["firmware_retraction"]["retract_length"] = k.rLen;
    st["firmware_retraction"]["retract_speed"] = k.rSpeed;
    st["firmware_retraction"]["unretract_extra_length"] = 0;
    st["firmware_retraction"]["unretract_speed"] = 30;
    st["AFC"]["current_load"] = k.afcLane;
    st["AFC"]["current_state"] = "Idle";
    const char* mats[] = {"PLA", "PETG", "ABS", ""};
    const char* cols[] = {"#E53935", "#1E88E5", "#FDD835", ""};
    for (int i = 0; i < 4; i++) {
      JsonObject l = st["AFC_stepper lane" + std::to_string(i + 1)].to<JsonObject>();
      l["unit"] = "Turtle_1"; l["material"] = mats[i]; l["color"] = cols[i];
      l["prep"] = i < 3; l["load"] = k.afcLane == "lane" + std::to_string(i + 1); l["map"] = "T" + std::to_string(i);
      l["weight"] = i < 3 ? 900 - i * 210 : 0;
    }
  }
  st["idle_timeout"]["state"] = k.busy() ? "Printing" : (k.state == "printing" ? "Printing" : "Ready");
  if (k.fused) {
    JsonObject g = st["gcode_macro _FUSED_GUARD"].to<JsonObject>();
    g["enabled"] = k.guardEnabled;
    g["threshold"] = k.threshold;
    g["state"] = k.guardEnabled ? k.guard : "idle";
    g["score"] = k.guard == "alert" ? 0.82 : 0.04;
    g["last_alert"] = k.guardAlert;
    for (const char* c : {"spaghetti", "first_layer", "plate", "foreign", "detach", "layer_shift", "fans", "heaters", "stall", "door"}) {
      bool on = strcmp(c, "layer_shift") && strcmp(c, "door");
      std::string act = strcmp(c, "door") ? "pause" : "notify";
      if (k.checks.count(c)) { on = k.checks.at(c).first; act = k.checks.at(c).second; }
      g["checks_cfg"][c]["on"] = on;
      g["checks_cfg"][c]["action"] = act;
      g["checks"][c] = k.guard == "alert" && !strcmp(c, "spaghetti") ? "alert" : on ? "ok" : "off";
    }
    st["gcode_macro _FUSED_HEALTH"]["score"] = k.health;
    JsonArray ha = st["gcode_macro _FUSED_HEALTH"]["alerts"].to<JsonArray>();
    for (auto& a : k.healthAlerts) ha.add(a);
    JsonArray due = st["gcode_macro _FUSED_MAINT"]["due"].to<JsonArray>();
    JsonArray tasks = st["gcode_macro _FUSED_MAINT"]["tasks"].to<JsonArray>();
    struct T { const char* id; const char* n; float p; const char* l; };
    for (T t : {T{"wiper", "Clean the nozzle wiper", 1.04f, "2 h overdue"}, T{"rails", "Lubricate the linear rails", 0.72f, "in 56 h"},
                T{"belts", "Check belt tension", 0.41f, "in 118 h"}, T{"nozzle", "Inspect the nozzle (abrasive use)", 0.33f, "in 1.4 km"},
                T{"filter", "Replace the chamber filter", 0.12f, "in 440 h"}}) {
      bool done = std::find(k.maintDone.begin(), k.maintDone.end(), t.id) != k.maintDone.end();
      JsonArray r = tasks.add<JsonArray>();
      r.add(t.id); r.add(t.n); r.add(done ? 0.0f : t.p); r.add(done ? "just done" : t.l);
      if (!done && t.p >= 1) due.add(t.id);
    }
    JsonObject ln = st["gcode_macro _FUSED_LINK"].to<JsonObject>();
    ln["state"] = "online";
    JsonArray dv = ln["devices"].to<JsonArray>(); dv.add("Vignesh phone");
    if (k.pairing) { ln["pair"]["txt"] = "fused/link_pair_url.txt"; ln["pair"]["expires"] = 1764900600; }
    else ln["pair"].to<JsonObject>();
    st["gcode_macro _FUSED_LED"]["brightness"] = k.led;
    st["gcode_macro _FUSED_DRY"]["temp"] = k.dryTemp;
    st["gcode_macro _FUSED_DRY"]["left"] = k.dryLeft;
    st["heater_generic dryer"]["temperature"] = k.dryer;
    st["gcode_macro _FUSED_TOOLS"]["spools"]["0"]["type"] = "PLA";
    st["gcode_macro _FUSED_TOOLS"]["spools"]["0"]["color"] = "F97316";
    st["gcode_macro _FUSED_TOOLS"]["spools"]["1"]["type"] = "PETG";
    st["gcode_macro _FUSED_TOOLS"]["spools"]["1"]["color"] = "3B82F6";
    JsonObject v = st["save_variables"]["variables"].to<JsonObject>();
    v["plr_active"] = k.plr;
    v["plr_layer"] = 57;
    v["plr_z"] = 11.4;
    v["plr_file"] = "lamp_shade.gcode";
  }
  std::string out;
  serializeJson(d, out);
  return out;
}
static void ksimGcode(KSim& k, const std::string& script) {
  size_t pos = 0;
  while (pos < script.size()) {
    size_t nl = script.find('\n', pos);
    std::string l = script.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = nl == std::string::npos ? script.size() : nl + 1;
    auto num = [&](const char* key) { size_t i = l.find(key); return i == std::string::npos ? -1.f : (float)atof(l.c_str() + i + strlen(key)); };
    k.say(l, "command");
    if (l.rfind("SET_GCODE_VARIABLE MACRO=_FUSED_GUARD VARIABLE=enabled", 0) == 0) { k.guardEnabled = l.find("True") != std::string::npos; k.say(std::string("Fused Guard ") + (k.guardEnabled ? "on" : "off")); continue; }
    if (l.rfind("SET_GCODE_VARIABLE MACRO=_FUSED_GUARD VARIABLE=threshold", 0) == 0) { k.threshold = num("VALUE="); continue; }
    if (l.rfind("SET_GCODE_VARIABLE MACRO=_FUSED_GUARD VARIABLE=checks_cfg", 0) == 0) {
      size_t p = 0;
      while ((p = l.find("\": {\"on\": ", p)) != std::string::npos) {
        size_t q = l.rfind('"', p - 1);
        std::string name = l.substr(q + 1, p - q - 1);
        bool on = l.compare(p + 10, 4, "True") == 0;
        size_t a = l.find("\"action\": \"", p);
        std::string act = a == std::string::npos ? "pause" : l.substr(a + 11, l.find('"', a + 11) - a - 11);
        k.checks[name] = {on, act};
        p += 10;
      }
      k.say("Fused Guard checks updated");
      continue;
    }
    if (l.rfind("FUSED_LED_BRIGHTNESS", 0) == 0) { k.led = num("VALUE="); continue; }
    if (l.rfind("FUSED_MAINT_DONE", 0) == 0) { k.maintDone.push_back(l.substr(l.find("TASK=") + 5)); k.say("Fused Maint: marked done"); continue; }
    if (l == "FUSED_LINK_PAIR") { k.pairing = true; k.say("Fused Link: pairing code ready (5 min)"); continue; }
    if (l.rfind("SET_GCODE_OFFSET Z_ADJUST=", 0) == 0) { k.zoff += num("Z_ADJUST="); continue; }
    if (l.rfind("M221", 0) == 0) { k.flow = num(" S") / 100.f; continue; }
    if (l == "G91") { k.relative = true; continue; }
    if (l == "G90") { k.relative = false; continue; }
    if (l.rfind("G1 ", 0) == 0 || l.rfind("G0 ", 0) == 0) {
      const char* ax[] = {" X", " Y", " Z", " E"};
      for (int a = 0; a < 4; a++) { float v = num(ax[a]); if (l.find(ax[a]) != std::string::npos) k.pos[a] = k.relative ? k.pos[a] + v : v; }
      continue;
    }
    if (l.rfind("FUSED_T T=", 0) == 0 || (l.size() == 2 && l[0] == 'T' && isdigit((unsigned char)l[1]))) {
      int t = l[0] == 'T' ? l[1] - '0' : (int)num("T=");
      if (t >= 0 && t < k.tools) { k.activeTool = t; k.say("Tool T" + std::to_string(t) + " active"); }
      continue;
    }
    if (l.rfind("BED_MESH_CALIBRATE", 0) == 0 || l == "FUSED_MESH") {
      k.homed = "xyz";
      k.say("// Probing mesh 5 x 5");
      for (int i = 0; i < 25; i++) {
        char b[64];
        snprintf(b, sizeof b, "// probe at %d.000,%d.000 is z=%.6f", 20 + (i % 5) * 70, 20 + (i / 5) * 70, 1.9 + 0.01 * (i % 7));
        k.sayAt(300 + i * 220, b);
      }
      k.sayAt(300 + 25 * 220 + 100, "MESHDONE");
      continue;
    }
    if (l.rfind("SHAPER_CALIBRATE", 0) == 0) {
      int n = 0;
      for (int ax = 0; ax < 2; ax++)
        for (int f = 5; f <= 133; f += 16) k.sayAt(200 + (n++) * 300, "Testing frequency " + std::to_string(f) + ".00 Hz");
      k.sayAt(200 + n * 300, "Recommended shaper_type_x = mzv, shaper_freq_x = 58.2 Hz");
      k.sayAt(300 + n * 300, "Recommended shaper_type_y = ei, shaper_freq_y = 41.6 Hz");
      continue;
    }
    if (l.rfind("PID_CALIBRATE", 0) == 0) {
      for (int i = 0; i < 8; i++) k.sayAt(300 + i * 500, "sample:" + std::to_string(i + 1) + " pwm:0.5000 asymmetry:0.0300 tolerance:n/a");
      k.sayAt(4500, "PID parameters: pid_Kp=22.865 pid_Ki=1.320 pid_Kd=99.034");
      continue;
    }
    if (l.find("QUAD_GANTRY_LEVEL") != std::string::npos) {
      for (int r = 1; r <= 3; r++) k.sayAt(r * 900, "// Retries: " + std::to_string(r) + "/5 Probed points range: " + std::to_string(0.4 / r) + " tolerance: 0.0075");
      k.sayAt(3600, "// Gantry-level ... within tolerance");
      continue;
    }
    if (l == "FUSED_SELFTEST") { for (const char* m : {"Self-test: heaters OK", "Self-test: fans OK (part fan 12% slow)", "Self-test: steppers OK", "Self-test: probe OK", "Self-test: camera OK", "Self-test finished: 1 warning"}) k.say(m); continue; }
    if (l == "FUSED_BELT_TEST") { k.say("Belt test: A 112 Hz, B 104 Hz"); k.say("Tighten belt B by about 1/4 turn"); continue; }
    if (l.rfind("FUSED_RESONANCE_TEST", 0) == 0) { k.say("Resonance lab: X mzv @ 58.2 Hz, Y ei @ 41.6 Hz"); k.say("Max accel suggested 7400 mm/s2"); continue; }
    if (l.rfind("SET_RETRACTION", 0) == 0) {
      if (l.find("RETRACT_LENGTH=") != std::string::npos && l.find("UNRETRACT") == std::string::npos) k.rLen = num("RETRACT_LENGTH=");
      if (l.find(" RETRACT_SPEED=") != std::string::npos) k.rSpeed = num(" RETRACT_SPEED=");
      continue;
    }
    if (l.rfind("CHANGE_TOOL LANE=", 0) == 0) { k.afcLane = l.substr(17); k.sayAt(400, "AFC: " + k.afcLane + " loaded"); continue; }
    if (l == "TOOL_UNLOAD") { k.afcLane = ""; k.say("AFC: unloaded"); continue; }
    if (l == "M112") { k.klippy = "shutdown"; k.say("!! Emergency stop", "response"); continue; }
    if (l.rfind("M104", 0) == 0) { float t = num(" S"); int tt = l.find(" T") != std::string::npos ? (int)num(" T") : k.activeTool; if (tt < k.tools) k.extT[tt] = t; }
    else if (l.rfind("M140", 0) == 0) k.bedT = num(" S");
    else if (l.rfind("M106", 0) == 0) k.fan = num(" S") / 255.f;
    else if (l.rfind("SET_FAN_SPEED", 0) == 0) k.aux = num("SPEED=");
    else if (l.rfind("M220", 0) == 0) k.speedFactor = num(" S") / 100.f;
    else if (l.rfind("G28", 0) == 0) { k.homed = "xyz"; k.message = "Homed"; }
    else if (l == "FUSED_LIGHTS_ON" || l.find("WHITE=1") != std::string::npos) k.light = 1;
    else if (l == "FUSED_LIGHTS_OFF" || l.find("WHITE=0") != std::string::npos) k.light = 0;
    else if (l.rfind("EXCLUDE_OBJECT NAME=", 0) == 0) k.excluded.push_back(l.substr(20));
    else if (l.rfind("FUSED_DRY_STOP", 0) == 0) { k.dryTemp = 0; k.dryLeft = 0; }
    else if (l.rfind("FUSED_DRY", 0) == 0) { k.dryTemp = (int)num("TEMP="); k.dryLeft = (int)(num("HOURS=") * 60); }
    else if (l == "FUSED_GUARD_DISMISS") { k.guard = "watching"; k.guardAlert = ""; }
    else if (l == "FUSED_PLR_RESUME" && k.plr) { k.plr = false; k.state = "printing"; k.file = "lamp_shade.gcode"; k.progress = 0.48f; k.dur = 3000; k.layer = 57; k.layers = 120; k.extT[0] = 215; k.bedT = 60; k.homed = "xyz"; }
    else if (l == "FUSED_PLR_CLEAR") k.plr = false;
    else if (l.rfind("FUSED_", 0) == 0 || l.rfind("SHAPER", 0) == 0 || l.rfind("BED_MESH", 0) == 0) k.message = "Running " + l;
    else k.message = l;
  }
}
static void ksimRequest(int i, const MrRequest& r) {
  KSim& k = ksims[i];
  if (r.path == "/printer/gcode/script") {
    JsonDocument d;
    deserializeJson(d, r.body);
    ksimGcode(k, d["script"] | "");
  } else if (r.path == "/printer/print/pause" && k.state == "printing") k.state = "paused";
  else if (r.path == "/printer/print/resume" && k.state == "paused") k.state = "printing";
  else if (r.path == "/printer/print/cancel") { k.state = "cancelled"; k.extT[0] = 0; k.bedT = 0; }
  else if (r.path == "/printer/firmware_restart" || r.path == "/printer/restart") { k.klippy = "ready"; k.say("// Klipper restarted"); }
  else if (r.path == "/printer/emergency_stop") { k.klippy = "shutdown"; k.state = "error"; k.extT[0] = k.extT[1] = 0; k.bedT = 0; k.homed = ""; k.say("!! Emergency stop"); }
  else if (r.path == "/machine/update/full") k.say("Updating... (simulated) all components up to date");
  else if (r.path.rfind("/printer/print/start?filename=", 0) == 0) {
    k.file = r.path.substr(30); k.state = "printing"; k.progress = 0; k.dur = 0; k.layer = 1; k.layers = 150; k.extT[0] = 215; k.bedT = 60; k.excluded.clear();
  }
}
static bool gPower[3] = {true, false, true};
static std::string ksimFetch(int i, const std::string& path) {
  if (path.rfind("/machine/device_power/devices", 0) == 0) {
    std::string o = R"({"result":{"devices":[)";
    const char* n[] = {"printer", "lights", "enclosure_fan"};
    for (int j = 0; j < 3; j++) o += std::string(j ? "," : "") + R"({"device":")" + n[j] + R"(","status":")" + (gPower[j] ? "on" : "off") + R"("})";
    return o + "]}}";
  }
  if (path.rfind("/server/history/list", 0) == 0)
    return R"({"result":{"jobs":[{"filename":"gearbox_v4.gcode","status":"in_progress","start_time":1764900000,"print_duration":4600,"filament_used":8200},
      {"filename":"calibration/cube.gcode","status":"completed","start_time":1764800000,"print_duration":1500,"filament_used":2100},
      {"filename":"lamp_shade.gcode","status":"cancelled","start_time":1764700000,"print_duration":3000,"filament_used":5400},
      {"filename":"phone_stand.gcode","status":"completed","start_time":1764600000,"print_duration":5400,"filament_used":9800}]}})";
  KSim& k = ksims[i];
  if (path.rfind("/server/gcode_store", 0) == 0) {
    JsonDocument d;
    JsonArray a = d["result"]["gcode_store"].to<JsonArray>();
    for (auto& c : k.console) { JsonObject o = a.add<JsonObject>(); o["time"] = c.t; o["type"] = c.type; o["message"] = c.msg; }
    std::string out; serializeJson(d, out); return out;
  }
  if (path.rfind("/printer/gcode/help", 0) == 0)
    return R"({"result":{"G28":"Home axes","PRINT_START":"Heat, home, mesh and purge before a print","PRINT_END":"Park, cool down, motors off","LOAD_FILAMENT":"Heat and load filament. TEMP=","UNLOAD_FILAMENT":"Tip and unload filament. TEMP=","CLEAN_NOZZLE":"Wipe the nozzle on the brush","FUSED_SELFTEST":"Fused self-test","FUSED_DRY":"Dry filament. TEMP= HOURS=","FUSED_RESONANCE_TEST":"Resonance lab. AXIS="}})";
  if (path.rfind("/machine/update/status", 0) == 0)
    return R"({"result":{"version_info":{"system":{"package_count":3},"klipper":{"version":"v0.13.0-120","remote_version":"v0.13.0-131"},"moonraker":{"version":"v0.9.3-40","remote_version":"v0.9.3-40"},"fused-os":{"version":"v0.17.9","remote_version":"v0.18.0"},"crowsnest":{"version":"v4.1.12","remote_version":"v4.1.12"}}}})";
  if (path.rfind("/server/files/config/", 0) == 0)
    return k.pairing ? "https://fused-relay.pheonixlogos3d.workers.dev/#pair=fused%3A%2F%2Fpair%3Fv%3D1%26id%3Ddemo" : "";
  return "";
}
static void ksimStep(int i, int ms) {
  KSim& k = ksims[i];
  float dt = ms / 1000.f;
  while (!k.later.empty() && (int32_t)(lv_tick_get() - k.later.front().first) >= 0) {
    std::string m = k.later.front().second;
    k.later.pop_front();
    if (m == "MESHDONE") {
      k.mesh.assign(5, std::vector<float>(5));
      for (int y = 0; y < 5; y++) for (int x = 0; x < 5; x++) k.mesh[y][x] = 0.08f * (x - 2) - 0.05f * (y - 2) + 0.03f * ((x * 7 + y * 3) % 5 - 2);
      m = "// Mesh Bed Leveling Complete";
    }
    k.say(m);
  }
  for (int t = 0; t < k.tools; t++) k.ext[t] += (std::max(25.f, k.extT[t]) - k.ext[t]) * std::min(1.f, dt * 0.8f);
  k.bed += (std::max(25.f, k.bedT) - k.bed) * std::min(1.f, dt * 0.5f);
  k.dryer += ((k.dryTemp > 0 ? k.dryTemp : 25) - k.dryer) * std::min(1.f, dt * 0.3f);
  if (k.state == "printing") {
    k.dur += dt;
    k.progress = std::min(1.f, k.progress + dt * 0.0006f * k.speedFactor);
    k.layer = std::max(1, (int)(k.progress * k.layers));
    if (k.progress >= 1) { k.state = "complete"; k.extT[0] = 0; k.bedT = 0; }
  }
}
// ------------------------------------------------------------------ PrinterLink (simulated)
void PrinterLink::begin(const String& host, const String& serial, const String& code, int index,
                        const std::string& kind, int) {
  host_ = host; serial_ = serial; code_ = code; index_ = index;
  klipper_ = kind == "klipper";
  state_ = PrinterState();
  state_.klipper.isKlipper = klipper_;
  status_ = host.isEmpty() ? LinkStatus::Off : LinkStatus::Online;
  if (klipper_ && index >= 0 && index < 6) {
    ksims[index].used = true;
    std::string l = ksimList(ksims[index]);
    moonrakerApplyList(l.data(), l.size(), state_);
    std::string cams = R"({"result":{"webcams":[{"enabled":true,"stream_url":"/webcam/?action=stream","snapshot_url":"/webcam/?action=snapshot"}]}})";
    moonrakerApplyWebcams(cams.data(), cams.size(), state_, host.c_str());
  }
}
void PrinterLink::end() { status_ = LinkStatus::Off; }
void PrinterLink::loop() {}
bool PrinterLink::klipperGet(const std::string& path) {
  if (!klipper_) return false;
  std::string b = ksimFetch(index_, path);
  bool okk = !b.empty() && moonrakerApplyFetch(path, b.data(), b.size(), state_);
  return true;
}
bool PrinterLink::klipperPost(const std::string& path, const std::string& body) {
  if (!klipper_) return false;
  MrRequest r; r.ok = true; r.path = path; r.body = body;
  if (logging_) terminal().sent(path + " " + body, gUp);
  if (path.rfind("/machine/device_power/device?device=", 0) == 0) {
    const char* n[] = {"printer", "lights", "enclosure_fan"};
    for (int j = 0; j < 3; j++) if (path.find(std::string("device=") + n[j] + "&") != std::string::npos) gPower[j] = path.find("action=on") != std::string::npos;
    return true;
  }
  ksimRequest(index_, r);
  return true;
}
bool PrinterLink::send(const std::string& j) {
  if (klipper_) {
    MrRequest r = moonrakerTranslate(j, state_);
    if (logging_) terminal().sent(r.ok ? r.path + " " + r.body : j, gUp);
    if (!r.ok) { lastError_ = r.why; return false; }
    if (!r.refreshOnly) ksimRequest(index_, r);
    return true;
  }
  if (logging_) terminal().sent(j, gUp);
  if (index_ >= 0 && index_ < 4) simCommand(index_, j);
  return true;
}

// ------------------------------------------------------------------ printer storage (in memory)
namespace {
std::set<std::string> gDeleted;

bool openMem(const WebFile& f, std::vector<ZipEntry>& entries) {
  if (!f.data || f.size < 22) return false;
  size_t tail = f.size < 66000 ? f.size : 66000;
  ZipDirInfo info;
  if (!zipFindEocd(f.data + f.size - tail, tail, info)) return false;
  return zipParseCentralDir(f.data + info.cdOffset, info.cdSize, entries);
}
bool readEntry(const WebFile& f, const ZipEntry& e, std::vector<uint8_t>& out) {
  uint32_t off = zipLocalDataOffset(f.data + e.localOffset, 64);
  if (!off) return false;
  return zipDecode(e, f.data + e.localOffset + off, e.compSize, out, [](const uint8_t*, size_t, uint8_t*, size_t) { return false; });
}
const WebFile* findFile(const std::string& path) {
  for (size_t i = 0; i < kWebFileCount; i++)
    if (path == kWebFiles[i].path && !gDeleted.count(path)) return &kWebFiles[i];
  return nullptr;
}
bool loadDetails(const std::string& path, FileDetails& d) {
  d.path = path;
  d.plates.clear(); d.slice.clear(); d.thumbs.clear();
  const WebFile* f = findFile(path);
  if (!f) { d.ok = false; d.error = "file not found"; return false; }
  d.size = f->size;
  if (!f->data) { d.plates = {1}; d.thumbs.resize(1); d.ok = true; return true; }
  std::vector<ZipEntry> entries;
  if (!openMem(*f, entries)) { d.ok = false; d.error = "not a valid 3MF file"; return false; }
  d.plates = plateNumbers(entries);
  const ZipEntry* si = zipFind(entries, "Metadata/slice_info.config");
  std::vector<uint8_t> xml;
  if (si && readEntry(*f, *si, xml)) d.slice = parseSliceInfo(std::string(xml.begin(), xml.end()));
  for (int p : d.plates) {
    std::vector<uint8_t> png;
    const ZipEntry* e = plateThumbnail(entries, p);
    if (e) readEntry(*f, *e, png);
    d.thumbs.push_back(png);
  }
  d.ok = true;
  return true;
}

class MemFiles : public FileService {
  int mr_ = 0;
  bool klipperNow() { return printers().hasAny() && printers().active().cfg.isKlipper(); }
  // Klipper printers: G-code files as Moonraker lists them (parsed by the real core code);
  // pictures borrowed from the demo 3MFs
  struct KFile { const char* name; uint64_t size; int sec; float g; int pic; };
  std::vector<KFile> kfiles() {
    return {{"gearbox_v4.gcode", 4200000, 11400, 64.2f, 0}, {"lamp_shade.gcode", 2600000, 8800, 41.0f, 1},
            {"cable_chain.gcode", 900000, 2700, 12.4f, 2}, {"calibration_cube.gcode", 300000, 1500, 7.5f, 3}};
  }
  bool kpng(int pic, std::vector<uint8_t>& png) {
    int seen = 0;
    for (size_t i = 0; i < kWebFileCount; i++) {
      FileThumb t;
      const WebFile& f = kWebFiles[i];
      std::vector<ZipEntry> entries;
      if (!f.data || !openMem(f, entries)) continue;
      if (seen++ != pic) continue;
      const ZipEntry* pe = nullptr;
      fileThumbFrom(entries, {}, t, pe);
      return pe && readEntry(f, *pe, png);
    }
    return false;
  }
 public:
  void setMoonraker(int port) override { mr_ = port; }
  void setPrinter(const std::string&, const std::string&) override {}
  void requestList(const std::string& dir0) override {
    if (klipperNow()) {
      std::string j = R"({"result":{"dirs":[{"dirname":"tools"}],"files":[)";
      int k = 0;
      for (auto& f : kfiles()) j += std::string(k ? "," : "") + "{\"filename\":\"" + f.name + "\",\"size\":" + std::to_string(f.size) + ",\"modified\":" + std::to_string(1764900000 - 3600 * k++) + "}";
      j += "]}}";
      FileListing l;
      if (dir0 == "/" || dir0.empty()) moonrakerParseDir(j.data(), j.size(), "/", l);
      else { l.ok = true; l.dir = dir0; }
      l.version = listing_.version + 1;
      listing_ = l;
      return;
    }
    std::string dir = dir0.empty() ? "/" : dir0;
    if (dir.size() > 1 && dir.back() == '/') dir.pop_back();
    FileListing l;
    l.dir = dir;
    l.ok = true;
    std::set<std::string> dirs;
    std::string prefix = dir == "/" ? "/" : dir + "/";
    for (size_t i = 0; i < kWebFileCount; i++) {
      std::string p = kWebFiles[i].path;
      if (gDeleted.count(p) || p.rfind(prefix, 0) != 0) continue;
      std::string rest = p.substr(prefix.size());
      size_t slash = rest.find('/');
      if (slash != std::string::npos) { dirs.insert(rest.substr(0, slash)); continue; }
      RemoteFile f;
      f.name = rest;
      f.size = kWebFiles[i].size;
      f.date = kWebFiles[i].date;
      l.files.push_back(f);
    }
    if (dir == "/") dirs.insert("timelapse");
    std::vector<RemoteFile> out;
    for (const std::string& d : dirs) { RemoteFile f; f.name = d; f.isDir = true; f.date = "11-24 08:00"; out.push_back(f); }
    for (auto& f : l.files) out.push_back(f);
    l.files = out;
    l.version = listing_.version + 1;
    listing_ = l;
  }
  void requestDetails(const std::string& path, uint64_t) override {
    FileDetails d;
    if (klipperNow()) {
      for (auto& f : kfiles())
        if (path == std::string("/") + f.name) {
          d.ok = true; d.path = path; d.plates = {1};
          SlicePlate sp; sp.index = 1; sp.predictionSec = f.sec; sp.weightG = f.g; d.slice = {sp};
          std::vector<uint8_t> png; kpng(f.pic, png); d.thumbs = {png};
        }
      d.version = details_.version + 1;
      details_ = d;
      return;
    }
    loadDetails(path, d);
    d.version = details_.version + 1;
    details_ = d;
  }
  void requestDelete(const std::string& path) override { gDeleted.insert(path); }
  void requestJobPreview(const std::string& sub, const std::string& gf) override {
    FileDetails d;
    if (klipperNow()) {
      std::string n = sub.substr(sub.find_last_of('/') == std::string::npos ? 0 : sub.find_last_of('/') + 1);
      for (auto& f : kfiles())
        if (n == f.name) { d.ok = true; d.plates = {1}; std::vector<uint8_t> png; kpng(f.pic, png); d.thumbs = {png}; }
      d.version = job_.version + 1;
      job_ = d;
      return;
    }
    for (const std::string& c : jobFileCandidates(sub, gf))
      if (findFile(c) && loadDetails(c, d)) break;
    d.version = job_.version + 1;
    job_ = d;
  }
  FileDetails jobPreview() override { return job_; }
  void requestThumbs(const std::vector<std::pair<std::string, uint64_t>>& list) override {
    for (const auto& it : list) {
      if (thumbs_.has(it.first)) continue;
      FileThumb t;
      if (klipperNow()) {
        for (auto& f : kfiles())
          if (it.first == std::string("/") + f.name) { t.predictionSec = f.sec; t.weightG = f.g; t.plates = 1; kpng(f.pic, t.png); }
        t.ok = true;
        thumbs_.put(it.first, t);
        continue;
      }
      const WebFile* f = findFile(it.first);
      std::vector<ZipEntry> entries;
      if (f && f->data && openMem(*f, entries)) {
        std::vector<SlicePlate> slice;
        const ZipEntry* si = zipFind(entries, "Metadata/slice_info.config");
        std::vector<uint8_t> xml;
        if (si && readEntry(*f, *si, xml)) slice = parseSliceInfo(std::string(xml.begin(), xml.end()));
        const ZipEntry* pic = nullptr;
        fileThumbFrom(entries, slice, t, pic);
        if (pic) readEntry(*f, *pic, t.png);
      }
      t.ok = true;
      thumbs_.put(it.first, t);
    }
  }
  bool thumb(const std::string& path, FileThumb& out) override { return thumbs_.get(path, out); }
  void requestSkipData(const std::string& sub, const std::string& gf) override {
    SkipData d;
    int plate = plateFromGcodeFile(gf);
    for (const std::string& c : jobFileCandidates(sub, gf)) {
      const WebFile* f = findFile(c);
      std::vector<ZipEntry> entries;
      if (!f || !f->data || !openMem(*f, entries)) continue;
      std::vector<SlicePlate> slice;
      const ZipEntry* si = zipFind(entries, "Metadata/slice_info.config");
      std::vector<uint8_t> xml;
      if (si && readEntry(*f, *si, xml)) slice = parseSliceInfo(std::string(xml.begin(), xml.end()));
      const ZipEntry *top = nullptr, *pick = nullptr;
      skipDataFrom(entries, slice, plate, d, top, pick);
      if (top) readEntry(*f, *top, d.topPng);
      if (pick) readEntry(*f, *pick, d.pickPng);
      d.path = c;
      d.ok = true;
      break;
    }
    if (!d.ok) d.error = "job file not found";
    d.version = skip_.version + 1;
    skip_ = d;
  }
  SkipData skipData() override { return skip_; }
  uint32_t thumbsVersion() override { return thumbs_.version(); }
  FileListing listing() override { return listing_; }
  FileDetails details() override { return details_; }

 private:
  FileListing listing_;
  FileDetails details_, job_;
  ThumbCache thumbs_;
  SkipData skip_;
};
MemFiles gFiles;
}  // namespace
FileService& files() { return gFiles; }

// Running-job model picture: same idea as thumbnail_fetch.cpp on the panel.
void thumbnailLoop(const std::string& file) {
  static std::string shown;
  static int shownSlot = -1;
  std::string key = file + "#" + activePrinter().state().gcodeFile;
  if (key == shown && shownSlot == printers().activeIndex()) return;
  shown = key;
  shownSlot = printers().activeIndex();
  if (file.empty()) { thumbnailSetPng(nullptr, 0); return; }
  files().requestJobPreview(file, activePrinter().state().gcodeFile);
  FileDetails d = files().jobPreview();
  int plate = plateFromGcodeFile(activePrinter().state().gcodeFile);
  for (size_t k = 0; k < d.plates.size(); k++)
    if (d.plates[k] == plate && k < d.thumbs.size() && !d.thumbs[k].empty()) {
      thumbnailSetPng(d.thumbs[k].data(), d.thumbs[k].size());
      return;
    }
  thumbnailSetPng(nullptr, 0);
}

// ------------------------------------------------------------------ display + touch
static uint16_t fb16[800 * 480];
static uint32_t fbRgba[800 * 480];
static int dirty = 1;
static void flush(lv_display_t* disp, const lv_area_t* a, uint8_t* px) {
  int w = lv_area_get_width(a);
  for (int y = a->y1; y <= a->y2; y++) {
    const uint16_t* src = (const uint16_t*)px + (y - a->y1) * w;
    for (int x = 0; x < w; x++) {
      uint16_t c = src[x];
      uint32_t r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
      fbRgba[y * 800 + a->x1 + x] = 0xFF000000u | (b << 16) | (g << 8) | r;
    }
  }
  dirty = 1;
  lv_display_flush_ready(disp);
}
static int tx = 0, ty = 0, tdown = 0;
static void readTouch(lv_indev_t*, lv_indev_data_t* d) {
  d->point.x = tx;
  d->point.y = ty;
  d->state = tdown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ------------------------------------------------------------------ scenario
static void seed() {
  settings().printerName = "Workshop P1S";
  settings().model = "P1S";
  settings().host = "192.168.1.60";
  settings().serial = "01P00A123456789";
  settings().accessCode = "12345678";
  printers().begin();
  printers().add({"Farm H2D", "192.168.1.61", "0948AD000000001", "abcd1234", "H2D"});
  printers().add({"Desk A1", "192.168.1.62", "03919A000000002", "a1a1a1a1", "A1"});
  printers().add({"Studio X1C", "192.168.1.63", "00M09A000000003", "x1x1x1x1", "X1C"});
  {
    PrinterEntry f{"Fused Trident", "192.168.1.70", "", "", "Fused OS"};
    f.kind = "klipper";
    KSim& k = ksims[4];
    k.fused = true; k.tools = 2; k.state = "printing"; k.file = "gearbox_v4.gcode"; k.progress = 0.62f; k.dur = 7400;
    k.layers = 210; k.extT[0] = 220; k.ext[0] = 220; k.extT[1] = 150; k.ext[1] = 150; k.bedT = 65; k.bed = 65; k.homed = "xyz"; k.fan = 0.8f;
    k.healthAlerts = {"Part fan spins 12% slower than learned"};
    printers().add(f);
    PrinterEntry v{"Voron 2.4", "192.168.1.71", "", "", "Klipper"};
    v.kind = "klipper";
    KSim& k2 = ksims[5];
    k2.tools = 1; k2.state = "standby";
    printers().add(v);
  }
  printers().setActive(0);
  sims[0].model = "P1S";
  sims[1].model = "H2D";
  sims[2].model = "A1";
  sims[3].model = "X1C";
  report(0, R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.08.02.00"},{"name":"ams/0","sw_ver":"00.00.06.49","product_name":"AMS"},{"name":"n3f/1","sw_ver":"00.00.07.10","product_name":"AMS 2 PRO"}]}})");
  report(0, R"({"print":{"nozzle_diameter":"0.4","nozzle_type":"hardened_steel","wifi_signal":"-48dBm","ams":{"tray_now":"255","ams_exist_bits":"3","ams":[
    {"id":"0","humidity":"4","info":"1001","tray":[{"id":"0","tray_type":"PETG","tray_color":"F97316FF","remain":62},{"id":"1","tray_type":"PLA","tray_color":"FFFFFFFF","remain":90},{"id":"2","tray_type":"PLA","tray_color":"111111FF","remain":15},{"id":"3","tray_type":"PLA","tray_color":"3B82F6FF","remain":48}]},
    {"id":"1","humidity":"5","humidity_raw":"18","temp":"31.5","info":"1003","tray":[{"id":"0","tray_type":"PETG","tray_color":"3B82F6FF","remain":80},{"id":"1","tray_type":"TPU","tray_color":"22C55EFF","remain":55},{"id":"2","tray_type":""},{"id":"3","tray_type":"PLA","tray_color":"F5F5F5FF","remain":100}]}]},
    "vt_tray":{"id":"254","tray_type":"PLA","tray_color":"A855F7FF"}}})");
  report(1, R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.01.00.00"},{"name":"n3f/0","product_name":"AMS 2 PRO"},{"name":"n3s/128","product_name":"AMS HT"}]}})");
  report(1, R"({"print":{"nozzle_diameter":"0.4","ams":{"tray_now":"1","ams_exist_bits":"1","ams":[
    {"id":"0","humidity":"3","humidity_raw":"34","temp":"28.0","info":"2003","tray":[{"id":"0","tray_type":"ASA","tray_color":"111111FF","remain":40},{"id":"1","tray_type":"ASA","tray_color":"E5E7EBFF","remain":0},{"id":"2","tray_type":"PLA","tray_color":"EF4444FF","remain":70},{"id":"3","tray_type":"PLA","tray_color":"FDE047FF","remain":66}]},
    {"id":"128","humidity":"5","humidity_raw":"12","temp":"55.0","dry_time":"95","info":"2004","tray":[{"id":"0","tray_type":"PA-CF","tray_color":"2B2B2BFF","remain":75}]}]}}})");
  report(3, R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.09.00.00"},{"name":"ams/0","product_name":"AMS"}]}})");
  report(3, R"({"print":{"nozzle_diameter":"0.4","nozzle_type":"hardened_steel","wifi_signal":"-55dBm","ams":{"tray_now":"0","ams":[
    {"id":"0","humidity":"2","info":"1001","tray":[{"id":"0","tray_type":"PLA","tray_color":"161616FF","remain":72},{"id":"1","tray_type":"PLA","tray_color":"FFFFFFFF","remain":40},{"id":"2","tray_type":"PETG","tray_color":"0EA5E9FF","remain":88},{"id":"3","tray_type":"ABS","tray_color":"DC2626FF","remain":64}]}]},
    "vt_tray":{"id":"254","tray_type":""}}})");
  report(2, R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.04.00.00"},{"name":"ams_f1/0","product_name":"AMS Lite"}]}})");
  report(2, R"({"print":{"nozzle_diameter":"0.4","ams":{"tray_now":"2","ams":[
    {"id":"0","info":"1002","tray":[{"id":"0","tray_type":"PLA","tray_color":"FFFFFFFF","remain":85},{"id":"1","tray_type":"PLA","tray_color":"F97316FF","remain":50},{"id":"2","tray_type":"PETG","tray_color":"22C55EFF","remain":33},{"id":"3","tray_type":"PLA","tray_color":"111111FF","remain":70}]}]}}})");
  // H2D paused for filament runout, A1 printing cable clips
  sims[1].job.file = "Gear housing v3";
  sims[1].job.gcode = "Metadata/plate_1.gcode";
  sims[1].job.phase = 3;
  sims[1].job.progress = 71;
  sims[1].job.totalMin = 140;
  sims[1].job.layers = 560;
  sims[1].state = "PAUSE";
  sims[1].stage = 6;
  sims[1].nozzle = 260; sims[1].nozzleT = 260; sims[1].bed = 100; sims[1].bedT = 100; sims[1].chamber = 48;
  sims[1].trayNow = 1;
  sims[1].hms = {"0700_2000_0002_0001"};
  sims[2].job.file = "Cable clips x20";
  sims[2].job.gcode = "Metadata/plate_1.gcode";
  sims[2].job.phase = 2;
  sims[2].job.progress = 38;
  sims[2].job.totalMin = 27;
  sims[2].job.layers = 110;
  sims[2].state = "RUNNING";
  sims[2].stage = 0;
  sims[2].nozzle = 240; sims[2].nozzleT = 240; sims[2].bed = 70; sims[2].bedT = 70;
  sims[2].fanPart = 15;
  sims[2].trayNow = 2;
  for (int i = 0; i < 4; i++) {   // temperatures known before the history, so reminders fire now, not later
    report(i, simReport(i));
    report(i, R"({"print":{"gcode_state":"IDLE"}})");
  }
  // a little print history on each printer
  struct Past { int slot; const char* file; int minutes; const char* end; };
  const Past past[] = {{0, "Phone stand", 73, "FINISH"}, {0, "Benchy", 49, "FINISH"}, {0, "Bracket set v2", 12, "FAILED"},
                       {0, "Gear housing v3", 141, "FINISH"}, {1, "Benchy", 38, "FINISH"}, {2, "Phone stand", 70, "FINISH"},
                       {3, "Bracket set v2", 84, "FINISH"}};
  for (int i = 0; i < 4; i++) printers().slot(i).activity.update(printers().slot(i).link.state(), gUp, epochNow() - 86400, printers().slot(i).link.cmd());
  uint32_t ep = epochNow() - 3 * 86400;
  for (const Past& x : past) {
    PrinterSlot& sl = printers().slot(x.slot);
    report(x.slot, std::string(R"({"print":{"gcode_state":"RUNNING","subtask_name":")") + x.file + R"(","gcode_file":"Metadata/plate_1.gcode"}})");
    sl.activity.update(sl.link.state(), gUp, ep, sl.link.cmd());
    for (int m = 0; m < x.minutes * 6; m++) { gUp += 10; ep += 10; sl.activity.update(sl.link.state(), gUp, ep, sl.link.cmd()); }
    report(x.slot, std::string(R"({"print":{"gcode_state":")") + x.end + R"("}})");
    sl.activity.update(sl.link.state(), gUp, ep, sl.link.cmd());
    report(x.slot, R"({"print":{"gcode_state":"IDLE","subtask_name":""}})");
    sl.activity.update(sl.link.state(), gUp, ep, sl.link.cmd());
    ep += 9 * 3600;
  }
  for (int i = 0; i < 4; i++) { printers().slot(i).activity.markAllRead(); printers().slot(i).activity.clearEvents(); }
  sims[1].homeFlag = 7;
  sims[2].homeFlag = 7;
  for (int i = 0; i < 4; i++) report(i, simReport(i));
  // discovered printers for "Add printer"
  printers().onDiscoveryPacket("NOTIFY * HTTP/1.1\r\nLocation: 192.168.1.70\r\nNT: urn:bambulab-com:device:3dprinter:1\r\nUSN: 01S00C000000777\r\nDevModel.bambu.com: C11\r\nDevName.bambu.com: Garage P1P\r\nDevSignal.bambu.com: -61\r\n", gUp);
  printers().onDiscoveryPacket("NOTIFY * HTTP/1.1\r\nLocation: 192.168.1.71\r\nNT: urn:bambulab-com:device:3dprinter:1\r\nUSN: 00M09A350000123\r\nDevModel.bambu.com: BL-P001\r\nDevName.bambu.com: Office X1C\r\n", gUp);
}

// ------------------------------------------------------------------ exports
extern "C" {
EXPORT(demo_init) void demo_init(int tzMin, int epoch) {
  gTzMin = tzMin;
  if (epoch > 0) gEpoch0 = (uint32_t)epoch;
  lv_init();
  lv_tick_set_cb(tick);
  lv_display_t* d = lv_display_create(800, 480);
  static uint8_t buf[800 * 120 * 2];
  lv_display_set_buffers(d, buf, nullptr, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  lv_indev_t* in = lv_indev_create();
  lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(in, readTouch);
  seed();
  uiBegin();
}
EXPORT(demo_step) void demo_step(int ms) {
  static uint32_t acc = 0, upAcc = 0;
  gMs += ms;
  upAcc += ms;
  while (upAcc >= 1000) { upAcc -= 1000; gUp++; }
  for (int i = 0; i < printers().count(); i++) {
    if (printers().slot(i).link.isKlipper()) ksimStep(i, ms);
    else if (i < 4) simStep(i, ms);
  }
  acc += ms;
  if (acc >= 250) {
    acc = 0;
    for (int i = 0; i < printers().count(); i++) {
      PrinterLink& l = printers().slot(i).link;
      if (l.isKlipper()) {
        std::string q = ksimQuery(ksims[i]);
        moonrakerApplyQuery(q.data(), q.size(), l.state());
        if (i == printers().activeIndex()) l.klipperGet(moonrakerConsolePath());
      } else if (i < 4) {
        report(i, simReport(i));
      }
    }
  }
  printers().loop();
  if (printers().hasAny()) thumbnailLoop(activePrinter().state().file);
  lv_timer_handler();
}
EXPORT(demo_touch) void demo_touch(int x, int y, int down) { tx = x; ty = y; tdown = down; }
EXPORT(demo_fb) uint32_t* demo_fb() { return fbRgba; }
EXPORT(demo_dirty) int demo_dirty() { int d = dirty; dirty = 0; return d; }
// Demo controls (buttons beside the screen)
EXPORT(demo_runout) void demo_runout() {
  int i = printers().activeIndex();
  Sim& s = sims[i];
  if (s.job.phase == 2) { s.job.phase = 3; s.state = "PAUSE"; s.stage = 6; s.hms = {"0700_2000_0002_0001"}; }
}
EXPORT(demo_clog) void demo_clog() {
  int i = printers().activeIndex();
  Sim& s = sims[i];
  if (s.job.phase == 2) { s.job.phase = 3; s.state = "PAUSE"; s.stage = 35; s.hms = {"0300_1A00_0002_0001"}; }
}
EXPORT(demo_kpage) void demo_kpage(int p) { ui::kmodeGoTo(p); }
EXPORT(demo_launcher) void demo_launcher(int b) { ui::launcherShow(b); }
EXPORT(demo_kmesh) void demo_kmesh(int which) {
  static const char* g[] = {"BED_MESH_CALIBRATE", "SHAPER_CALIBRATE", "PID_CALIBRATE HEATER=extruder TARGET=220", "G28\nQUAD_GANTRY_LEVEL"};
  ui::kmodeRun(g[which & 3]);
}
EXPORT(demo_openp) void demo_openp(int i) { ui::launcherOpenPrinter(i); }
EXPORT(demo_sleep) void demo_sleep() { ui::uiSleepNow(); }
EXPORT(demo_show_code) void demo_show_code() { gSimCode = "K7Q2-M9PD"; gSimTries = 5; }
EXPORT(demo_first_start) void demo_first_start() { wSsid.clear(); wSaved.clear(); ui::launcherWifiFirst(); }
static void run_g(const std::string& g) { activePrinter().send(activePrinter().cmd().gcode(g)); }
EXPORT(demo_fused_alert) void demo_fused_alert() {   // spaghetti on the Fused printer
  ksims[4].guard = "alert"; ksims[4].guardAlert = "spaghetti"; if (ksims[4].state == "printing") ksims[4].state = "paused";
}
EXPORT(demo_fused_powercut) void demo_fused_powercut() {
  KSim& k = ksims[4]; k.state = "standby"; k.file = ""; k.progress = 0; k.extT[0] = k.extT[1] = 0; k.bedT = 0; k.homed = ""; k.plr = true;
}
EXPORT(demo_faster) void demo_faster() {
  for (int i = 0; i < 4; i++) if (sims[i].job.phase == 2) sims[i].job.progress = std::min(99.0f, sims[i].job.progress + 10);
}
EXPORT(demo_plug_ams) void demo_plug_ams() {
  int i = printers().activeIndex();
  PrinterState& st = printers().slot(i).link.state();
  bool hasHt = false;
  for (const AmsUnit& u : st.ams) hasHt |= u.id >= 128;
  std::string j;
  if (!hasHt) {   // add an AMS HT next to what is there
    j = R"({"print":{"ams":{"ams":[)";
    for (size_t k = 0; k < st.ams.size(); k++) j += "{\"id\":\"" + std::to_string(st.ams[k].id) + "\"},";
    j += R"({"id":"128","humidity":"5","humidity_raw":"15","temp":"27.0","info":"2004","tray":[{"id":"0","tray_type":"PA-CF","tray_color":"2B2B2BFF","remain":90}]}]}}})";
  } else {        // unplug it again
    j = R"({"print":{"ams":{"ams":[)";
    bool first = true;
    for (const AmsUnit& u : st.ams)
      if (u.id < 128) { j += std::string(first ? "" : ",") + "{\"id\":\"" + std::to_string(u.id) + "\"}"; first = false; }
    j += "]}}}";
  }
  report(i, j);
}
}
// the largest setup Bambu allows on H2D: 4 AMS 2 Pro (ids 0-3) + 8 AMS HT (ids 128-135)
extern "C" EXPORT(demo_full_ams) void demo_full_ams(int printer) {
  static const char* cols[] = {"E8E8E8FF","161616FF","D32F2FFF","1E88E5FF","43A047FF","FDD835FF","FB8C00FF","8E24AAFF"};
  static const char* types[] = {"PLA","PETG","ABS","PLA","PA-CF","TPU","ASA","PC"};
  std::string j = R"({"print":{"ams":{"ams_exist_bits":"f","ams":[)";
  for (int a = 0; a < 4; a++) {
    j += "{\"id\":\"" + std::to_string(a) + "\",\"humidity\":\"3\",\"humidity_raw\":\"" + std::to_string(18 + a * 6) + "\",\"temp\":\"26.0\",\"info\":\"1003\",\"tray\":[";
    for (int t = 0; t < 4; t++) j += std::string(t ? "," : "") + "{\"id\":\"" + std::to_string(t) + "\",\"tray_type\":\"" + types[(a + t) % 4] + "\",\"tray_color\":\"" + cols[(a * 4 + t) % 8] + "\",\"remain\":" + std::to_string(30 + ((a * 4 + t) * 13) % 70) + "}";
    j += "]},";
  }
  for (int h = 0; h < 8; h++)
    j += std::string(h ? "," : "") + "{\"id\":\"" + std::to_string(128 + h) + "\",\"humidity\":\"5\",\"humidity_raw\":\"" + std::to_string(12 + h * 3) + "\",\"temp\":\"27.0\",\"info\":\"2004\",\"tray\":[{\"id\":\"0\",\"tray_type\":\"" + types[4 + h % 4] + "\",\"tray_color\":\"" + cols[h] + "\",\"remain\":" + std::to_string(40 + h * 7) + "}]}";
  j += "]}}}";
  printers().setActive(printer);
  report(printer, j);
}
namespace ui { void filamentAnimOpen(int printerIndex, int target, int tempC); }
extern "C" EXPORT(demo_test_load) void demo_test_load(int printer, int target) {
  printers().setActive(printer);
  PrinterLink& l = printers().slot(printer).link;
  l.send(target == 255 ? l.cmd().amsUnload(220) : l.cmd().amsLoadTarget(target, 220));
  ui::filamentAnimOpen(printer, target, 220);
}

// ------------------------------------------------------------------ pop-up audit (tests only)
#include "ui_internal.h"
namespace {
int auditFails = 0, auditChecks = 0;
void pump(int ms) { for (int t = 0; t < ms; t += 16) demo_step(16); }
bool gExact = false;   // tapText("=Skip") matches the whole label only
lv_obj_t* findText(lv_obj_t* root, const char* text) {
  if (!root) return nullptr;
  if (lv_obj_check_type(root, &lv_label_class) && !lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) {
    const char* t = lv_label_get_text(root);
    if (t && (gExact ? strcmp(t, text) == 0 : strstr(t, text) != nullptr)) return root;
  }
  for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++)
    if (lv_obj_t* r = findText(lv_obj_get_child(root, i), text)) return r;
  return nullptr;
}
void firstText(lv_obj_t* o, std::string& out);
bool tapText(lv_obj_t* root, const char* text) {
  gExact = text[0] == '=';
  if (gExact) text++;
  lv_obj_t* l = nullptr;
  if (root == lv_layer_top()) {   // the topmost overlay is what a finger hits
    for (int i = (int)lv_obj_get_child_count(root) - 1; i >= 0 && !l; i--) l = findText(lv_obj_get_child(root, i), text);
  } else {
    l = findText(root, text);
  }
  gExact = false;
  if (!l) { printf("    (no '%s' on screen)\n", text); return false; }
  lv_obj_t* target = lv_obj_get_parent(l);
  if (!lv_obj_has_flag(target, LV_OBJ_FLAG_CLICKABLE)) target = l;
  lv_obj_scroll_to_view_recursive(target, LV_ANIM_OFF);   // a finger scrolls first
  pump(30);
  lv_area_t a;
  lv_obj_get_coords(target, &a);
  tx = (a.x1 + a.x2) / 2; ty = (a.y1 + a.y2) / 2;
  for (int tries = 0; tries < 3; tries++) {   // still covered / clipped: scroll a bit more, like a finger would
    lv_point_t pt = {tx, ty};
    lv_obj_t* hit = lv_indev_search_obj(lv_layer_top(), &pt);
    bool ok = false;
    for (lv_obj_t* o = hit; o; o = lv_obj_get_parent(o)) if (o == target) ok = true;
    for (lv_obj_t* o = target; o && !ok; o = lv_obj_get_parent(o)) if (o == hit && lv_obj_check_type(o, &lv_button_class)) ok = true;
    if (ok || !hit) break;
    lv_obj_t* sc = lv_obj_get_parent(target);
    while (sc && !(lv_obj_has_flag(sc, LV_OBJ_FLAG_SCROLLABLE) && lv_obj_get_scroll_bottom(sc) > 0)) sc = lv_obj_get_parent(sc);
    if (!sc) break;
    lv_obj_scroll_by_bounded(sc, 0, -100, LV_ANIM_OFF);
    pump(30);
    lv_obj_get_coords(target, &a);
    tx = (a.x1 + a.x2) / 2; ty = (a.y1 + a.y2) / 2;
  }
  if (getenv("TAPDBG")) {
    lv_point_t pt = {tx, ty};
    lv_obj_t* hit = lv_indev_search_obj(lv_layer_top(), &pt);
    std::string ht; firstText(hit, ht);
    lv_area_t ha; if (hit) lv_obj_get_coords(hit, &ha);
    printf("    tap %s at %d,%d hits %p '%s' [%d,%d %d,%d] parent=%p top=%p kids=%d target %p\n", text, (int)tx, (int)ty, (void*)hit, ht.c_str(),
           hit ? (int)ha.x1 : 0, hit ? (int)ha.y1 : 0, hit ? (int)ha.x2 : 0, hit ? (int)ha.y2 : 0, hit ? (void*)lv_obj_get_parent(hit) : nullptr, (void*)lv_layer_top(), hit ? (int)lv_obj_get_child_count(hit) : 0, (void*)target);
  }
  tdown = 1; pump(80); tdown = 0; pump(450);
  return true;
}
// Blocking overlays only (toasts are not clickable and fade by themselves).
int overlays() {
  int n = 0;
  for (uint32_t i = 0; i < lv_obj_get_child_count(lv_layer_top()); i++) {
    lv_obj_t* o = lv_obj_get_child(lv_layer_top(), i);
    if (!lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) n++;
  }
  return n;
}
void firstText(lv_obj_t* o, std::string& out);
void firstText(lv_obj_t* o, std::string& out) {
  if (!out.empty() || !o) return;
  if (lv_obj_check_type(o, &lv_label_class)) { out = lv_label_get_text(o); return; }
  for (uint32_t i = 0; i < lv_obj_get_child_count(o) && out.empty(); i++) firstText(lv_obj_get_child(o, i), out);
}
void allText(lv_obj_t* o, std::string& out, int depth = 0) {
  if (!o) return;
  if (lv_obj_check_type(o, &lv_label_class)) { out += "|"; out += lv_label_get_text(o); }
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) allText(lv_obj_get_child(o, i), out, depth + 1);
}
void dumpTop() {
  for (uint32_t i = 0; i < lv_obj_get_child_count(lv_layer_top()); i++) {
    lv_obj_t* o = lv_obj_get_child(lv_layer_top(), i);
    std::string t;
    allText(o, t);
    for (char& ch : t) if ((unsigned char)ch >= 0x80) ch = '?';
    printf("      top[%u] clickable=%d hidden=%d kids=%u first='%s'\n", (unsigned)i, (int)lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE),
           (int)lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN), (unsigned)lv_obj_get_child_count(o), t.substr(0, 120).c_str());
  }
}
void check(bool ok, const char* what) {
  auditChecks++;
  if (!ok) auditFails++;
  printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) dumpTop();
}
}  // namespace


// ---------------------------------------------------------------- camera (simulated)
#include "camera_service.h"
#include "cam_frames.h"
namespace {
struct WebCam { bool on = false; CamSource src = CamSource::Printer; std::string host, url; uint32_t start = 0, last = 0, seq = 0;
  int idx = 0; CamStatus st; std::vector<uint8_t> frame; } wcam;
void webCamPump() {
  if (!wcam.on) return;
  uint32_t now = lv_tick_get();
  bool printerCam = false;
  for (int i = 0; i < printers().count(); i++)
    if (printers().slot(i).cfg.host == wcam.host)
      printerCam = profileFor(printers().slot(i).cfg.model.c_str()).camera == CameraKind::Jpeg6000;
  if (wcam.src == CamSource::Printer && !printerCam) { wcam.st.message = "Camera port 6000 not reachable"; return; }
  if (now - wcam.start < 1200) { wcam.st.message = "Waiting for the first picture..."; return; }
  uint32_t period = wcam.src == CamSource::Printer ? 1000 : 250;
  if (wcam.last && now - wcam.last < period) return;
  wcam.idx = (wcam.idx + 1) % 8;
  const uint8_t* d = wcam.src == CamSource::Printer ? cam_printer[wcam.idx] : cam_external[wcam.idx];
  size_t n = wcam.src == CamSource::Printer ? cam_printer_len[wcam.idx] : cam_external_len[wcam.idx];
  wcam.frame.assign(d, d + n);
  if (wcam.last) { float dt = (now - wcam.last) / 1000.f; wcam.st.fps = wcam.st.fps ? wcam.st.fps * 0.7f + 0.3f / dt : 1 / dt; }
  wcam.last = now; wcam.seq++; wcam.st.frames++; wcam.st.lastFrameMs = now; wcam.st.connected = true; wcam.st.message = "";
}
}
void cameraStart(CamSource src, const std::string& host, const std::string&, const std::string& url) {
  wcam = WebCam(); wcam.on = true; wcam.src = src; wcam.host = host; wcam.url = url; wcam.start = lv_tick_get();
  wcam.st.running = true; wcam.st.message = "Connecting...";
}
void cameraStop() { wcam = WebCam(); }
bool cameraFrame(uint32_t& seq, std::vector<uint8_t>& jpeg) {
  webCamPump();
  if (!wcam.on || wcam.seq == seq || wcam.frame.empty()) return false;
  jpeg = wcam.frame; seq = wcam.seq; return true;
}
CamStatus cameraStatus() { return wcam.st; }
uint32_t cameraNowMs() { return lv_tick_get(); }
extern "C" void demo_full_ams(int printer);
extern "C" void demo_fused_alert();
extern "C" void demo_fused_powercut();
extern "C" EXPORT(demo_audit) int demo_audit() {
  using namespace ui;
  pump(800);
  pump(3200);   // FusedCloud start-up animation (2.5 s minimum)
  check(!ui::uiSplashShowing(), "start-up animation ends by itself");
  // S. sleep: clock screen, touch wakes and the touch does not press anything
  {
    ui::uiSleepNow(); pump(400);
    check(ui::uiAsleep() && findText(lv_layer_sys(), "Touch to wake") == nullptr, "sleep now shows the clock");
    int act = printers().activeIndex();
    lv_obj_t* sr = lv_obj_get_child(lv_layer_sys(), -1);
    lv_obj_send_event(sr, LV_EVENT_PRESSED, nullptr); pump(300);
    check(!ui::uiAsleep() && printers().activeIndex() == act && launcherOpen(), "touch wakes; the waking touch presses nothing");
  }
  // L. one home screen: brands -> printers -> open; home button comes back
  check(launcherOpen() && findText(lv_layer_top(), "My printers") != nullptr, "panel starts on the home screen");
  check(findText(lv_layer_top(), "Bambu Lab") && findText(lv_layer_top(), "Klipper / Fused OS"), "brand cards for Bambu and Klipper");
  tapText(lv_layer_top(), "=Bambu Lab"); pump(500);
  check(findText(lv_layer_top(), printers().slot(0).cfg.name.c_str()) && !findText(lv_layer_top(), "Voron 2.4"), "Bambu list shows only Bambu printers");
  tapText(lv_layer_top(), printers().slot(3).cfg.name.c_str()); pump(800);
  check(!launcherOpen() && printers().activeIndex() == 3 && !kmodeOpen(), "tapping a Bambu printer opens the Bambu screens");
  launcherShow(0); pump(400);
  tapText(lv_layer_top(), LV_SYMBOL_LEFT "  Bambu Lab"); pump(400);
  check(findText(lv_layer_top(), "My printers") != nullptr, "back goes to the brands");
  tapText(lv_layer_top(), "=Klipper / Fused OS"); pump(500);
  check(findText(lv_layer_top(), "Voron 2.4") && !findText(lv_layer_top(), printers().slot(0).cfg.name.c_str()), "Klipper list shows only Klipper printers");
  tapText(lv_layer_top(), "Voron 2.4"); pump(800);
  check(!launcherOpen() && kmodeOpen() && printers().activeIndex() == 5, "tapping a Klipper printer opens the Klipper screen");
  tapText(lv_layer_top(), LV_SYMBOL_HOME "  Voron 2.4"); pump(500);
  check(launcherOpen() && findText(lv_layer_top(), "Fused Trident") != nullptr, "home button on the Klipper screen opens the printer list");
  launcherShow(-1); pump(300);
  tapText(lv_layer_top(), LV_SYMBOL_SETTINGS); pump(400);
  tapText(lv_layer_top(), "=Updates"); pump(400);
  tapText(lv_layer_top(), "Check for updates"); pump(2200);
  check(otaInfo().state == OtaState::Available && findText(lv_layer_top(), "0.12.0") != nullptr, "update check finds a new version");
  tapText(lv_layer_top(), "Install"); pump(300); tapText(lv_layer_top(), "=Install"); pump(400);
  check(otaInfo().state == OtaState::Installing, "install starts after confirming");
  pump(6500);
  check(otaInfo().state == OtaState::Done, "update finishes");
  demo_first_start(); pump(2200);
  check(findText(lv_layer_top(), "Welcome! Connect") != nullptr && findText(lv_layer_top(), "JioFiber-2.4G") != nullptr, "first start: Wi-Fi setup with scanned networks");
  tapText(lv_layer_top(), "PHEONIX-Office"); pump(300);
  check(findText(lv_layer_top(), "Password for") != nullptr, "secure network asks for the password");
  tapText(lv_layer_top(), "=Cancel"); pump(300);
  tapText(lv_layer_top(), "Guest"); pump(3500);
  check(wifiSsid() == "Guest" && findText(lv_layer_top(), "My printers") != nullptr, "after Wi-Fi connects the home screen follows");
  check(!wifiSavedList().empty() && wifiSavedList()[0] == "Guest", "joined network is saved");
  wSsid = "PHEONIX-Workshop";
  // P. pair a Fused OS printer by access code (no IP)
  launcherShow(1); pump(400);
  tapText(lv_layer_top(), "Pair Fused OS printer"); pump(400);
  std::function<lv_obj_t*(lv_obj_t*)> findTa = [&](lv_obj_t* o) -> lv_obj_t* {
    if (lv_obj_check_type(o, &lv_textarea_class) && lv_textarea_get_placeholder_text(o) && !strcmp(lv_textarea_get_placeholder_text(o), "XXXX-XXXX")) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (lv_obj_t* r = findTa(lv_obj_get_child(o, i))) return r;
    return nullptr;
  };
  lv_obj_t* codeTa = findTa(lv_layer_top());
  check(codeTa && findText(lv_layer_top(), "TP-3F9A-12C0") != nullptr, "pair screen: code field and this display's ID");
  if (!codeTa) { printf("audit: %d checks, %d failed\n", auditChecks, auditFails); return auditFails; }
  lv_textarea_set_text(codeTa, "k7q2m9pd"); pump(200);
  check(std::string(lv_textarea_get_text(codeTa)) == "K7Q2-M9PD", "code is upper-cased with a dash");
  tapText(lv_layer_top(), "=" LV_SYMBOL_OK "  Pair"); pump(2600);
  check(findText(lv_layer_top(), "No printer is showing this code") != nullptr, "no code on the printer: clear message");
  demo_show_code();
  lv_textarea_set_text(codeTa, "AAAA-BBBB"); pump(100);
  tapText(lv_layer_top(), "=" LV_SYMBOL_OK "  Pair"); pump(2600);
  check(findText(lv_layer_top(), "Wrong code. 4 tries left.") != nullptr, "wrong code: tries left shown");
  lv_textarea_set_text(codeTa, "K7Q2-M9PD"); pump(100);
  tapText(lv_layer_top(), "=" LV_SYMBOL_OK "  Pair"); pump(2800);
  {
    int fi = -1;
    for (int i = 0; i < printers().count(); i++) if (printers().slot(i).cfg.serial == "FX-7Q2M-K9PD-3HTA") fi = i;
    check(fi == 4 && printers().count() == 6 && printers().slot(4).cfg.fusedPaired() && printers().slot(4).cfg.port == 7131,
          "right code: the IP-based Fused Trident is upgraded to a paired printer (ID + key)");
    check(kmodeOpen() && printers().activeIndex() == 4, "paired printer opens on the Klipper screen");
    launcherShow(1); pump(400);
    check(findText(lv_layer_top(), LV_SYMBOL_OK " Paired by code") != nullptr, "printer card shows it is paired");
  }
  launcherOpenPrinter(0); pump(800);
  check(!launcherOpen() && printers().activeIndex() == 0, "open printer 1 for the rest of the audit");
  // 0. the H2D runout dialog may be up at start: Later must close it and it must stay closed
  if (overlays()) { tapText(lv_layer_top(), "Later"); }
  check(overlays() == 0, "start: no overlay left after 'Later'");
  pump(3000);
  check(overlays() == 0, "error dialog does not pop up again by itself");

  // 1. error dialog: Later / Stop->Cancel / Resume
  errorDialog(1); pump(400);
  check(findText(lv_layer_top(), "Filament ran out") != nullptr, "error dialog shows the plain-language title");
  tapText(lv_layer_top(), "Stop"); pump(200);
  check(findText(lv_layer_top(), "Stop print?") != nullptr, "Stop asks for confirmation");
  tapText(lv_layer_top(), "Cancel");
  check(findText(lv_layer_top(), "Stop print?") == nullptr, "Cancel closes the confirmation");
  check(findText(lv_layer_top(), "Filament ran out") != nullptr, "...and the error dialog stays open");
  tapText(lv_layer_top(), "Later");
  check(overlays() == 0, "Later closes the error dialog");
  errorDialog(1); pump(300);
  tapText(lv_layer_top(), "Resume"); pump(1500);
  check(overlays() == 0, "Resume closes the dialog");
  check(printers().slot(1).link.state().gcodeState == "RUNNING", "Resume really resumed the H2D");
  pump(3000);
  check(overlays() == 0, "no dialog comes back after resuming");

  // 2. notifications panel
  showNotifications(); pump(300);
  check(overlays() == 1, "notifications open");
  tapText(lv_layer_top(), LV_SYMBOL_CLOSE);
  check(overlays() == 0, "notifications close with X");

  // 3. generic pop-up (job finished) -> OK
  printers().setActive(0); pump(300);
  sims[0].job = SimJob(); sims[0].job.file = "Benchy"; sims[0].job.phase = 2; sims[0].job.progress = 99.5f;
  sims[0].state = "RUNNING"; sims[0].nozzleT = 220; sims[0].bedT = 60;
  pump(1500); sims[0].job.progress = 100; pump(2500);
  bool up = findText(lv_layer_top(), "OK") != nullptr;
  check(up, "finished pop-up appears");
  dumpTop();
  if (up) tapText(lv_layer_top(), "OK");
  check(overlays() == 0, "OK closes the finished pop-up");
  pump(2000);
  check(overlays() == 0, "finished pop-up does not return");

  // 4. printer switcher + add-printer editor
  showPrinterSwitcher(); pump(300);
  check(overlays() >= 1, "printer switcher opens");
  tapText(lv_layer_top(), "Add printer"); pump(300);
  check(findText(lv_layer_top(), "Cancel") != nullptr || findText(lv_layer_top(), LV_SYMBOL_CLOSE) != nullptr, "editor opens");
  if (!tapText(lv_layer_top(), "Cancel")) tapText(lv_layer_top(), LV_SYMBOL_CLOSE);
  pump(300);
  if (overlays()) { lv_obj_t* top = lv_obj_get_child(lv_layer_top(), 0); lv_area_t a; lv_obj_get_coords(top, &a); tx = 790; ty = 470; tdown = 1; pump(80); tdown = 0; pump(400); }
  check(overlays() == 0, "switcher/editor fully closed");

  // 5. filament animation: Hide, then finishes in the background
  demo_test_load(0, 1); pump(1200);
  check(findText(lv_layer_top(), "Loading") != nullptr, "load animation opens");
  tapText(lv_layer_top(), "Hide");
  check(overlays() == 0, "Hide closes the animation");
  pump(18000);
  printf("    tray_now=%d stage=%d nozzle=%.0f\n", printers().slot(0).link.state().amsTrayNow, printers().slot(0).link.state().stage, printers().slot(0).link.state().nozzle);
  check(printers().slot(0).link.state().amsTrayNow == 1, "filament still loaded after hiding (A2)");
  demo_test_load(0, 255); pump(9000);
  check(findText(lv_layer_top(), "Filament unloaded") != nullptr, "unload reaches Done");
  tapText(lv_layer_top(), "OK");
  check(overlays() == 0, "Done closes the animation");

  // 6. PIN dialog cancel
  pinDialog("Test", [](const std::string&) {}); pump(300);
  check(overlays() == 1, "PIN dialog opens");
  lv_obj_t* pad = nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(lv_layer_top()); i++) pad = lv_obj_get_child(lv_layer_top(), i);
  tx = 270; ty = 400; tdown = 1; pump(80); tdown = 0; pump(400);   // bottom-left key = X
  check(overlays() == 0, "PIN dialog closes with X");

  // 7. toasts go away by themselves
  toast("Hello", cBlue()); pump(200);
  check(findText(lv_layer_top(), "Hello") != nullptr || findText(lv_screen_active(), "Hello") != nullptr, "toast shows");
  pump(5000);
  check(findText(lv_layer_top(), "Hello") == nullptr && findText(lv_screen_active(), "Hello") == nullptr, "toast disappears");

  // 8. AMS plugged in: toast, no stuck overlay
  demo_plug_ams(); pump(1500);
  check(findText(lv_layer_top(), "AMS HT connected") != nullptr || findText(lv_screen_active(), "AMS HT connected") != nullptr, "AMS HT plug-in is announced");
  pump(5000);
  demo_plug_ams(); pump(1500);
  check(findText(lv_layer_top(), "disconnected") != nullptr || findText(lv_screen_active(), "disconnected") != nullptr, "AMS HT removal is announced");
  pump(5000);
  check(overlays() == 0, "no overlay left at the end");
  // 9. numpad: Cancel closes; preset + Set really sets the nozzle target
  printers().setActive(0); pump(300);
  for (int k = 0; k < 4 && overlays(); k++) tapText(lv_layer_top(), "OK");   // pop-ups from the earlier steps
  editHeater(0); pump(300);
  check(findText(lv_layer_top(), "Nozzle target") != nullptr, "numpad opens from a temperature");
  tapText(lv_layer_top(), "Cancel");
  check(overlays() == 0, "numpad Cancel closes it");
  editHeater(0); pump(300);
  tapText(lv_layer_top(), "250");
  tapText(lv_layer_top(), "Set"); pump(1500);
  check(overlays() == 0, "numpad Set closes it");
  check((int)lroundf(printers().slot(0).link.state().nozzleTarget) == 250, "nozzle target is now 250");
  editHeater(1); pump(300);
  tapText(lv_layer_top(), "C"); tapText(lv_layer_top(), "Set"); pump(1500);
  if (findText(lv_layer_top(), "Finished")) tapText(lv_layer_top(), "OK");   // H2D job ended meanwhile
  check(overlays() == 0 && (int)lroundf(printers().slot(0).link.state().bedTarget) == 0, "C then Set turns the bed off");
  // 10. colour picker + hex pad
  std::string picked;
  colorPickerDialog("3B82F6", [&picked](const std::string& h) { picked = h; }); pump(300);
  check(findText(lv_layer_top(), "Custom colour") != nullptr, "colour picker opens");
  tapText(lv_layer_top(), "#3B82F6"); pump(300);
  check(findText(lv_layer_top(), "Colour code (hex)") != nullptr, "hex pad opens from the code");
  tapText(lv_layer_top(), "Cancel"); pump(300);
  check(findText(lv_layer_top(), "Custom colour") != nullptr && findText(lv_layer_top(), "Colour code (hex)") == nullptr, "hex Cancel returns to the picker");
  tapText(lv_layer_top(), "Use colour"); pump(300);
  if (findText(lv_layer_top(), "Finished")) tapText(lv_layer_top(), "OK");
  check(overlays() == 0 && picked == "3B82F6", "Use colour closes and returns the exact colour");
  editHeater(0); pump(300); tapText(lv_layer_top(), "0"); tapText(lv_layer_top(), "Set"); pump(500);
  // 11. skip parts: opens with the plate, list toggles, Close closes, Skip really skips
  printers().setActive(2); pump(500);
  skipObjectsDialog(); pump(800);
  check(findText(lv_layer_top(), "Clip 1") != nullptr, "skip parts lists the job's parts");
  tapText(lv_layer_top(), "Close"); pump(300);
  check(overlays() == 0, "skip parts Close closes it");
  skipObjectsDialog(); pump(800);
  tapText(lv_layer_top(), "Clip 2"); pump(200);
  check(findText(lv_layer_top(), "Skip 1") != nullptr, "selecting a part enables Skip 1");
  tapText(lv_layer_top(), "Skip 1"); pump(300);
  tapText(lv_layer_top(), "=Skip"); pump(1500);
  bool skipped2 = false;
  for (int id : printers().slot(2).link.state().skippedObjects) skipped2 |= id == 2;
  check(skipped2, "printer reports Clip 2 skipped");
  check(findText(lv_layer_top(), "1 already skipped") != nullptr, "dialog shows it as skipped");
  tapText(lv_layer_top(), "Close"); pump(300);
  if (findText(lv_layer_top(), "Finished")) tapText(lv_layer_top(), "OK");
  check(overlays() == 0, "nothing left open after skipping");
  // 12. homing on the X1C: heats first, then homes; step view follows; all axes homed at the end
  for (int k = 0; k < 4 && overlays(); k++) tapText(lv_layer_top(), "OK");
  printers().setActive(3); pump(500);
  homeAll(); pump(300);
  check(findText(lv_layer_top(), "nozzle heats to 140") != nullptr, "X1C home asks to heat the nozzle first");
  tapText(lv_layer_top(), "=Home all"); pump(1500);
  check(findText(lv_layer_top(), "Heat the nozzle to 140") != nullptr, "step view starts with heating on X1C");
  check(printers().slot(3).link.state().stage == 7, "printer is heating (stage 7) before homing");
  pump(16000);
  const PrinterState& x = printers().slot(3).link.state();
  check(x.homedX() && x.homedY() && x.homedZ(), "X1C reports X, Y and Z homed");
  check(findText(lv_layer_top(), "Done") != nullptr, "step view reaches Done");
  check((int)lroundf(x.nozzleTarget) == 0, "nozzle target restored (off) after homing");
  for (int k = 0; k < 4 && overlays(); k++) { tapText(lv_layer_top(), "=OK"); pump(300); }   // step view + any print-finished notice
  check(overlays() == 0, "OK closes the step view");
  // 13. calibration with lidar on the X1C runs every step in order
  actionMonitorCalibration(true, true, true, false);
  send(activePrinter().cmd().calibration(true, true, true, false));
  pump(2000);
  check(findText(lv_layer_top(), "Calibrate the micro lidar") != nullptr, "X1C calibration lists the lidar step");
  bool sawLidar = false, sawLevel = false;
  for (int k = 0; k < 160; k++) {
    pump(250);
    int stg = printers().slot(3).link.state().stage;
    sawLidar |= stg == 12;
    sawLevel |= stg == 1;
  }
  check(sawLidar && sawLevel, "printer ran lidar and bed leveling");
  pump(4000);
  check(findText(lv_layer_top(), "Done") != nullptr, "calibration step view reaches Done");
  tapText(lv_layer_top(), "=OK"); pump(300);
  // 14. a pop-up that arrives while a dialog is open waits for it to close
  for (int k = 0; k < 4 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  send(activePrinter().cmd().startFile("/Benchy.3mf", 1, false)); pump(16000);   // X1C prints, then finishes below
  for (int k = 0; k < 4 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  colorPickerDialog("FFFFFF", [](const std::string&) {}); pump(300);
  sims[3].job.progress = 99.9f; pump(4000);
  check(findText(lv_layer_top(), "Custom colour") != nullptr && overlays() == 1, "pop-up does not cover the open dialog");
  tapText(lv_layer_top(), "Cancel"); pump(1500);
  check(findText(lv_layer_top(), "Finished") != nullptr, "held-back pop-up shows after the dialog closes");
  tapText(lv_layer_top(), "=OK"); pump(300);
  // 15. toolhead tile follows load / unload; empty after unload
  for (int k = 0; k < 4 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  printers().setActive(0); pump(300);
  send(activePrinter().cmd().amsLoadTarget(2, 220)); pump(20000);
  openFilament(); pump(800);
  check(printers().slot(0).link.state().amsTrayNow == 2, "P1S loaded A3");
  check(findText(lv_screen_active(), "A3  ") != nullptr, "toolhead tile shows A3 in the extruder");
  send(activePrinter().cmd().amsUnload(220)); pump(20000);
  check(printers().slot(0).link.state().amsTrayNow == 255, "unload empties the toolhead");
  check(findText(lv_screen_active(), "Empty") != nullptr, "toolhead tile shows Empty after unload");
  // 16. AMS drying flow unloads first when that unit feeds the toolhead
  send(activePrinter().cmd().amsLoadTarget(5, 220)); pump(20000);   // B2 (AMS 2 Pro, id 1)
  dryingFlowAms(0, 1, 55, 2, "PETG", false); pump(1500);
  check(findText(lv_layer_top(), "Unload the filament from the toolhead") != nullptr, "drying flow unloads first");
  pump(20000);
  check(printers().slot(0).link.state().amsTrayNow == 255, "printer unloaded before drying");
  pump(3000);
  check(findText(lv_layer_top(), "Drying - ") != nullptr, "dryer started after unloading");
  tapText(lv_layer_top(), "=Stop drying"); pump(300); tapText(lv_layer_top(), "=Stop"); pump(1500);
  check(findText(lv_layer_top(), "in the AMS") == nullptr, "stop closes the drying flow");
  check(printers().slot(0).link.state().ams[1].dryRemainMin == 0, "dryer stopped on the printer");
  for (int k = 0; k < 6 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  // 17. H2D with 4 AMS + 8 AMS HT: every unit reachable
  demo_full_ams(1); pump(1500);
  openFilament(); pump(800);
  check(printers().slot(1).link.state().ams.size() == 12, "H2D reports 12 units (tabs checked by screenshot)");
  // 18. camera: P1S printer cam is live; X1C explains + external camera works
  for (int k = 0; k < 6 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  printers().setActive(0); pump(300);
  cameraOpen(0); pump(3500);
  check(findText(lv_layer_top(), "Live") != nullptr, "P1S camera is live");
  tapText(lv_layer_top(), "Close"); pump(400);
  check(!cameraIsOpen() && cameraStatus().running == false, "closing the camera stops the stream");
  printers().setActive(3); pump(300);
  cameraOpen(3); pump(800);
  check(findText(lv_layer_top(), "H.264") != nullptr, "X1C explains its camera can't be decoded");
  printers().setCameraUrl(3, "http://192.168.1.80:81/stream");
  tx = 705; ty = 28; tdown = 1; pump(80); tdown = 0; pump(2500);   // "External" segment
  check(findText(lv_layer_top(), "Live") != nullptr, "external camera is live on the X1C");
  tapText(lv_layer_top(), "Close"); pump(400);
  printers().setCameraUrl(3, "");
  // 19. farm view lists every printer; tap makes it active
  for (int k = 0; k < 6 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  goTo(Page::Farm); pump(1200);
  for (int k = 0; k < 6 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  pump(300);
  check(findText(lv_screen_active(), "6 printers") != nullptr, "farm summary counts 6 printers");
  check(findText(lv_screen_active(), "Farm H2D") != nullptr, "farm shows the H2D card");
  { lv_obj_t* l = findText(lv_screen_active(), "Desk A1"); if (l) { lv_area_t a; lv_obj_get_coords(l, &a); printf("    DeskA1 at %d,%d hidden=%d parent=%s\n", a.x1, a.y1, lv_obj_has_flag(l, LV_OBJ_FLAG_HIDDEN), lv_obj_has_flag(lv_obj_get_parent(l), LV_OBJ_FLAG_CLICKABLE) ? "clickable" : "no"); } }
  tapText(lv_screen_active(), "Desk A1"); pump(800);
  check(printers().activeIndex() == 2, "tapping a farm card switches printer");
  // 20. theme + accent apply and survive the rebuild
  applyTheme(3, 2); pump(1200);
  check(settings().theme == 3 && settings().accent == 2, "theme and accent saved");
  check(lv_color_to_u32(cBg()) == lv_color_to_u32(lv_color_hex(kThemes[3].bg)), "background follows the theme");
  applyTheme(0, 0); pump(1200);
  // 21. Wi-Fi: wrong password fails, right one connects
  wifiConnectTo("PHEONIX-Office", "short"); pump(3000);
  check(wifiState() == WifiState::Failed, "bad password does not connect");
  wifiConnectTo("PHEONIX-Office", "goodpassword"); pump(3000);
  check(wifiState() == WifiState::Connected && wifiSsid() == "PHEONIX-Office", "Wi-Fi connects with the right password");
  // 22. Klipper / Fused OS printer: same screens, Moonraker commands
  for (int k = 0; k < 6 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  printers().setActive(4); pump(800);
  check(activePrinter().isKlipper() && st().klipper.fused, "Fused Trident is a Klipper printer with Fused OS");
  check(st().job() == JobState::Running && st().progress > 50, "Klipper print shows as printing with progress");
  goTo(Page::Home); pump(500);
  check(findText(lv_screen_active(), "Part fan spins") != nullptr, "Fused health warning shown on Home");
  send(activePrinter().cmd().pause()); pump(800);
  check(st().job() == JobState::Paused, "Pause works on Klipper");
  send(activePrinter().cmd().resume()); pump(800);
  check(st().job() == JobState::Running, "Resume works on Klipper");
  send(activePrinter().cmd().light(false, "chamber_light")); pump(800);
  check(st().chamberLight == 0, "light off through FUSED_LIGHTS_OFF");
  send(activePrinter().cmd().fan(Fan::Aux, 50)); pump(800);
  check(st().fanAuxPct == 50, "aux fan through SET_FAN_SPEED");
  check(!send(activePrinter().cmd().amsUnload(220)), "AMS command is refused on Klipper");
  check(findText(lv_layer_top(), "Bambu feature") != nullptr, "and the panel says why");
  send(activePrinter().cmd().skipObjects({2})); pump(800);
  check(st().klipper.excluded.size() == 1 && st().klipper.excluded[0] == "hub_cap", "exclude object by name");
  demo_fused_alert(); pump(1200);
  check(st().hasError() && st().job() == JobState::Paused, "AI Guard alert pauses and raises an error");
  check(klipperCenterOpen(), "Guard alert opens the Klipper screen");
  check(findText(lv_layer_top(), "Spaghetti detected") != nullptr, "Klipper screen names the alert");
  kmodeGoTo(7); pump(500);
  { bool hit = tapText(lv_layer_top(), "Resume"); pump(1200);
    printf("    tap=%d guard=%s state=%s klippy=%s\n", hit, st().klipper.guardState.c_str(), st().gcodeState.c_str(), st().klipper.klippyState.c_str()); }
  check(!st().hasError() && st().job() == JobState::Running, "Resume dismisses the alert and continues");
  demo_fused_powercut(); pump(1200);
  kmodeGoTo(7); pump(600);
  check(findText(lv_layer_top(), "stopped at layer 57") != nullptr, "power-loss save offered after a power cut");
  if (!tapText(lv_layer_top(), "=Hide")) tapText(lv_layer_top(), "=OK");   // progress card of the previous macro
  pump(200);
  tapText(lv_layer_top(), "Resume print"); pump(300); tapText(lv_layer_top(), "=Resume"); pump(1200);
  check(st().job() == JobState::Running && st().layer >= 57, "FUSED_PLR_RESUME continues the print");
  cameraOpen(4); pump(2500);
  check(findText(lv_layer_top(), "Live") != nullptr, "Klipper camera from Moonraker's webcam");
  tapText(lv_layer_top(), "Close"); pump(400);
  printers().setActive(5); pump(600);
  check(activePrinter().isKlipper() && !st().klipper.fused, "Voron is plain Klipper");
  kmodeGoTo(6); pump(600);
  check(findText(lv_layer_top(), "Quad gantry level") != nullptr && findText(lv_layer_top(), "Self-test") == nullptr, "plain Klipper gets standard calibrations");
  printers().setActive(0); pump(400);
  // 23. Klipper screen: opens for Klipper printers, every page works
  for (int k = 0; k < 6 && overlays(); k++) tapText(lv_layer_top(), "=OK");
  printers().setActive(4); pump(800);
  check(kmodeOpen(), "Klipper screen opens for a Klipper printer");
  kmodeGoTo(4); pump(600);
printf("    help=%d macros=%d\n", (int)st().klipper.help.size(), (int)st().klipper.macros.size());
  check(!st().klipper.help.empty() && findText(lv_layer_top(), "Heat and load filament") != nullptr, "macros show their descriptions");
  kmodeGoTo(5); pump(300);
  run_g("M114"); pump(800);
  check(findText(lv_layer_top(), "> M114") != nullptr, "console shows sent commands");
  kmodeGoTo(6); pump(300);
  run_g("BED_MESH_CALIBRATE"); pump(7000);
  check(st().klipper.mesh.size() == 5 && findText(lv_layer_top(), "Range") != nullptr, "bed mesh height map");
  kmodeGoTo(7); pump(400);
  tapText(lv_layer_top(), "Layer shift"); pump(800);
  bool ls = false;
  for (auto& c : st().klipper.guardChecks) if (c.name == "layer_shift") ls = c.on;
  check(ls, "tapping a Guard check turns it on");
  tapText(lv_layer_top(), "Connect a phone"); pump(1500);
  check(!st().klipper.pairUrl.empty(), "phone pairing code fetched for the QR");
  kmodeGoTo(8); pump(600);
  printf("    updates=%d\n", (int)st().klipper.updates.size());
  check(findText(lv_layer_top(), "fused-os") != nullptr, "update list loaded");
  printers().setActive(0); pump(800);
  check(!kmodeOpen(), "switching to a Bambu printer closes the Klipper screen");
  printers().setActive(5); pump(800);
  check(kmodeOpen() && findText(lv_layer_top(), "KLIPPER") != nullptr, "plain Klipper gets the Klipper screen too");
  printers().setActive(0); pump(600);
  // M. macros with parameters, calibration progress, multi-material
  for (int k = 0; k < 6 && overlays() > 1; k++) tapText(lv_layer_top(), "=OK");
  launcherOpenPrinter(5); pump(1500);
  kmodeGoTo(4); pump(600);
  check(st().klipper.paramsFor("print_start") && st().klipper.paramsFor("print_start")->size() == 3 && findText(lv_layer_top(), "PRINT_START") != nullptr,
        "macro parameters read from the config");
  tapText(lv_layer_top(), "PRINT_START"); pump(400);
  check(findText(lv_layer_top(), "CHAMBER") != nullptr && findText(lv_layer_top(), "EXTRUDER") != nullptr, "macro dialog has one field per parameter");
  tapText(lv_layer_top(), "=" LV_SYMBOL_PLAY "  Run"); pump(800);
  {
    bool sent = false;
    for (auto& l : st().klipper.console) if (l.cmd && l.text == "PRINT_START BED=60 EXTRUDER=220 CHAMBER=0") sent = true;
    check(sent, "macro runs with its default parameters filled in");
  }
  for (int k = 0; k < 3; k++) { if (!tapText(lv_layer_top(), "=Hide")) tapText(lv_layer_top(), "=OK"); pump(100); }
  ui::kmodeRun("BED_MESH_CALIBRATE"); pump(2000);
  check(findText(lv_layer_top(), "Bed mesh") != nullptr && findText(lv_layer_top(), "probe at") != nullptr, "calibration card follows the probing live");
  pump(6000);
  check(findText(lv_layer_top(), "Bed mesh  -  done") != nullptr, "calibration card says done");
  tapText(lv_layer_top(), "=OK"); pump(300);
  kmodeGoTo(0); pump(600);
  tapText(lv_layer_top(), "BoxTurtle"); pump(500);
  check(findText(lv_layer_top(), "lane1") != nullptr && findText(lv_layer_top(), "PLA   Filament in") != nullptr, "multi-material lanes with colour, material and state");
  tapText(lv_layer_top(), "=lane3"); pump(300); tapText(lv_layer_top(), "=Use"); pump(1500);
  {
    const auto& k = st().klipper;
    check(k.mmuCurrent >= 0 && k.mmuLanes[k.mmuCurrent].name == "lane3", "using a lane loads it (AFC CHANGE_TOOL)");
  }
  for (int k = 0; k < 4 && overlays() > 1; k++) { tapText(lv_layer_top(), "=Close"); pump(200); }
  launcherOpenPrinter(0); pump(800);
  printf("audit: %d checks, %d failed\n", auditChecks, auditFails);
  fflush(stdout);
  return auditFails;
}
extern "C" EXPORT(demo_open) void demo_open(int what) {
  if (what == 1) ui::editHeater(0);
  else if (what == 2) ui::colorPickerDialog("F97316", [](const std::string&) {});
  else if (what == 3) { ui::goTo(ui::Page::Prepare); }
  else if (what == 4) ui::hexpadDialog("F97316", [](const std::string&) {});
  else if (what == 5) { ui::send(activePrinter().cmd().homeHeated(140, 0), "Homing"); ui::actionMonitorHome(); }
  else if (what == 7) ui::openFilament();
  else if (what == 11) ui::cameraOpen(printers().activeIndex());
  else if (what == 12) ui::machineShow(6);
  else if (what == 14) ui::goTo(ui::Page::Settings);
  else if (what == 15) ui::goTo(ui::Page::Farm);
  else if (what == 16) ui::machineShow(5);
  else if (what == 21) ui::printerEditor(4);
  else if (what == 17) ui::klipperCenter(printers().activeIndex(), 0);
  else if (what == 18) ui::klipperCenter(printers().activeIndex(), 1);
  else if (what == 19) ui::klipperCenter(printers().activeIndex(), 2);
  else if (what == 20) ui::klipperCenter(printers().activeIndex(), 3);
  else if (what == 13) ui::machineShow(7);
  else if (what == 9) ui::dryingFlowBed(printers().activeIndex(), 65, 4, "PLA");
  else if (what == 10) ui::dryingFlowAms(printers().activeIndex(), 1, 55, 2, "PETG", true);
  else if (what == 8) {   // gallery of printer art for every family
    static const char* models[] = {"A1 mini","A1","A2L","P1P","P1S","P2S","X1C","X1E","H2S","H2D","H2C","X2D"};
    lv_obj_t* g = lv_obj_create(lv_layer_top());
    lv_obj_set_size(g, 800, 480); lv_obj_set_style_bg_color(g, lv_color_hex(0x101214), 0);
    lv_obj_set_style_pad_all(g, 6, 0); lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(g, 6, 0);
    for (const char* m : models) {
      lv_obj_t* cell = lv_obj_create(g); lv_obj_set_size(cell, 188, 150);
      lv_obj_set_style_bg_opa(cell, 0, 0); lv_obj_set_style_border_width(cell, 0, 0); lv_obj_set_style_pad_all(cell, 0, 0);
      lv_obj_t* a = ui::printerArt(cell, 150, 124, m); lv_obj_align(a, LV_ALIGN_TOP_MID, 0, 0);
      PrinterState fake; fake.chamberLight = 1; fake.stage = 0; fake.gcodeState = "IDLE"; fake.nozzle = 30; fake.bed = 30;
      ui::printerArtSet(a, fake);
      lv_obj_t* l = lv_label_create(cell); lv_label_set_text(l, m); lv_obj_set_style_text_color(l, lv_color_white(), 0);
      lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
  }
  else if (what == 6) { ui::send(activePrinter().cmd().calibration(true, true, true, true), "Calibration"); ui::actionMonitorCalibration(true, true, true, true); }
}
extern "C" EXPORT(demo_switch) void demo_switch(int i) {
  for (int k = 0; k < 4 && lv_obj_get_child_count(lv_layer_top()); k++) lv_obj_clean(lv_layer_top());
  printers().setActive(i);
  ui::goTo(ui::Page::Home);
}
