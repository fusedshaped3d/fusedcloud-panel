// Printer state model: merges full and partial MQTT reports into one struct.
// Portable C++ (no Arduino headers) so it is unit-tested on a PC.
#pragma once
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct AmsTray {
  bool present = false;
  std::string type;   // "PLA", "PETG" ...
  std::string color;  // "RRGGBBAA"
  int remainPct = -1; // -1 = unknown (non-RFID spool)
  float k = NAN;      // pressure advance (flow dynamics) currently used for this slot
  int caliIdx = -1;   // selected flow-dynamics profile, -1 = default
  std::string infoIdx;    // tray_info_idx (filament profile id, e.g. GFA00)
  std::string subBrands;  // tray_sub_brands (e.g. "Bambu PLA Basic")
};

// One saved flow-dynamics (pressure advance) profile from extrusion_cali_get.
struct KProfile {
  int caliIdx = -1;
  std::string filamentId, name;
  float k = NAN;
};

enum class AmsKind : uint8_t { Unknown, Ams, AmsLite, Ams2Pro, AmsHt };

struct AmsUnit {
  int id = 0;                 // 0..3 AMS / AMS lite / AMS 2 Pro, 128..135 AMS HT
  int humidity = -1;          // Bambu index 1 (wet) .. 5 (dry)
  int humidityPct = -1;       // humidity_raw (AMS 2 Pro / HT)
  float temp = NAN;           // AMS 2 Pro / HT internal temperature
  int dryRemainMin = -1;      // dry_time: minutes left while drying
  int dryTargetC = -1;        // drying target when reported
  long info = -1;             // raw "info" bits (type in the low nibble)
  AmsKind kind = AmsKind::Unknown;
  AmsTray trays[4];
};

struct FirmwareModule {
  std::string name;   // "ota", "mc", "ams/0" ...
  std::string version;
  std::string product;  // product_name, e.g. "AMS 2 PRO" (newer firmware)
};

enum class JobState { Unknown, Idle, Prepare, Running, Paused, Finished, Failed };

// Klipper / Moonraker printers (and Fused OS on top of Klipper). Empty for Bambu.
struct KlipperTool { std::string name, type, color; float temp = NAN, target = NAN; };
struct FusedCheck { std::string name; bool on = false; std::string action, state; };
struct KlipperInfo {
  bool isKlipper = false;
  std::string klippyState;        // ready | startup | shutdown | error
  std::string klippyMessage;      // why Klipper is not ready
  std::string kinematics;         // corexy, cartesian, ...
  std::string hostname, softwareVersion;
  std::vector<std::string> objects;          // printer.objects.list (decides what to query)
  std::vector<std::string> macros;           // user macros (no leading _)
  struct MacroParam { std::string name, def; };
  std::vector<std::pair<std::string, std::vector<MacroParam>>> macroParams;   // from the config (params.X|default(Y))
  const std::vector<MacroParam>* paramsFor(const std::string& m) const {
    for (auto& p : macroParams)
      if (eqNoCase(p.first, m)) return &p.second;
    return nullptr;
  }
  static bool eqNoCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
      if (toupper((unsigned char)a[i]) != toupper((unsigned char)b[i])) return false;
    return true;
  }
  std::string idleState;                     // idle_timeout: Ready | Printing (a command is running) | Idle
  int meshPoints = 0;                        // bed_mesh probe_count x * y
  bool fwRetraction = false;
  float retractLen = 0, retractSpeed = 0, unretractExtra = 0, unretractSpeed = 0;
  std::vector<std::pair<std::string, bool>> power;   // Moonraker power devices: name, on
  // mainboard / toolhead boards (Klipper "mcu" objects) and the host computer
  struct McuInfo { std::string name, chip, version; float freqMhz = 0; int loadPct = -1; };
  std::vector<McuInfo> mcus;
  std::string hostCpu, hostOs;
  int hostMemMb = 0;
  uint32_t boardsVersion = 0;
  struct HistJob { std::string file, status; long start = 0; int durSec = 0; float filMm = 0; };
  std::vector<HistJob> history;
  uint32_t powerVersion = 0, historyVersion = 0;
  std::vector<std::string> fans;             // fan_generic / controller / heater fans by name
  std::string lightObject;                   // led / neopixel / output_pin used as the light
  std::vector<KlipperTool> tools;            // extruder, extruder1 ...
  int activeTool = 0;
  std::string mmu;                           // backend: "", happy_hare, afc, toolchanger, smuff, bmcu, chameleon, generic
  // Multi-material: every lane / gate / tool the printer reports, whatever the hardware
  struct MmuLane {
    std::string name;        // "Gate 0", "lane1", "T0"
    std::string unit;        // unit / box it belongs to
    std::string material, color;   // color "RRGGBB" or ""
    int status = -1;         // -1 unknown, 0 empty, 1 filament present, 2 buffered / ready
    bool active = false;     // the one in use now
    int tool = -1;           // mapped tool (T#), -1 none
    float weight = -1;       // grams left, if known
  };
  struct MmuUnit { std::string name, model; int lanes = 0; };
  std::string mmuModel;            // "ERCF v2", "BoxTurtle", "StealthChanger / toolchanger" ...
  std::vector<MmuUnit> mmuUnits;
  std::vector<MmuLane> mmuLanes;
  std::string mmuAction;           // "Loading", "Idle" ...
  std::string mmuFilament;         // "Loaded" / "Unloaded" / lane name
  int mmuCurrent = -1;             // index into mmuLanes
  uint32_t mmuVersion = 0;
  std::string webcamSnapshot, webcamStream;  // absolute URLs (MJPEG stream / JPEG snapshot)
  std::vector<std::string> excludeObjects, excluded;
  std::string currentObject;
  std::string lastMessage;                   // display_status.message / M117
  // Fused OS (present when its gcode_macro _FUSED_* objects exist)
  bool fused = false;
  std::string fusedVersion;
  std::string guardState;                    // idle | watching | alert
  float guardScore = 0;
  std::string guardAlert;
  std::vector<FusedCheck> guardChecks;
  int healthScore = -1;
  std::vector<std::string> healthAlerts;
  std::vector<std::string> maintDue;
  bool plrAvailable = false;                 // a power-loss save exists
  int plrLayer = -1;
  float plrZ = NAN;
  std::string plrFile;
  bool dryer = false;                        // heater named "dryer"
  int dryTemp = 0, dryLeftMin = 0;
  uint32_t version = 0;                      // bumps when objects / macros change
  // motion
  float pos[4] = {NAN, NAN, NAN, NAN};       // toolhead.position X Y Z E
  float zOffset = 0;                         // gcode_move.homing_origin Z (babystep)
  float speedFactor = 1, flowFactor = 1;
  float speedWeighted = 0, lastPrintDur = 0;   // time-weighted speed during this print (remaining-time estimate)
  // bed mesh
  std::vector<std::vector<float>> mesh;      // probed_matrix (rows = Y)
  float meshMin[2] = {0, 0}, meshMax[2] = {0, 0};
  std::string meshProfile;
  // console (Moonraker gcode store), newest last
  struct Line { double t; bool cmd; std::string text; };
  std::vector<Line> console;
  double consoleLast = 0;
  uint32_t consoleVersion = 0;
  // macro descriptions from /printer/gcode/help
  std::vector<std::pair<std::string, std::string>> help;
  // Fused extras
  bool guardEnabled = true;
  float guardThreshold = 0.6f;
  struct MaintTask { std::string id, name, label; float pct = 0; };
  std::vector<MaintTask> maintTasks;
  std::string linkState, linkPairTxt, pairUrl;
  long linkPairExpires = 0;
  int linkDevices = 0;
  float ledBrightness = -1;
  // update manager
  struct Update { std::string name, version, remote; bool available = false; };
  std::vector<Update> updates;
  uint32_t updatesVersion = 0;
  std::string helpFor(const std::string& macro) const {   // Klipper's help keys are upper case
    for (auto& h : help) if (eqNoCase(h.first, macro)) return h.second;
    return "";
  }
};

struct PrinterState {
  KlipperInfo klipper;
  std::string gcodeState;  // raw: IDLE, PREPARE, RUNNING, PAUSE, FINISH, FAILED
  std::string file;
  std::string gcodeFile;                        // raw gcode_file (path on SD / plate inside a 3MF)
  int progress = -1, remainingMin = -1, layer = -1, totalLayers = -1;
  int stage = -1;                               // stg_cur, see stageText()
  float nozzle = NAN, nozzleTarget = NAN, bed = NAN, bedTarget = NAN, chamber = NAN;
  int speedLevel = -1;                          // 1 silent .. 4 ludicrous
  int fanPartPct = -1, fanAuxPct = -1, fanChamberPct = -1;
  int chamberLight = -1;                        // -1 unknown, 0 off, 1 on
  int workLight = -1;
  std::string wifi;
  long printError = 0;
  std::vector<std::string> hms;                 // "0300_0100_0001_0001"
  std::vector<AmsUnit> ams;
  int amsTrayNow = -1;                          // loaded slot: ams*4+tray, 254 external, 255 none
  AmsTray external;                             // external spool (vt_tray)
  int amsTrayTarget = -1, amsTrayPrev = -1;     // tray_tar / tray_pre during a filament change
  long amsStatus = -1;                          // ams_status: main << 8 | sub
  long amsExistBits = -1;                       // which AMS ports are connected
  long homeFlag = -1;                           // home_flag bits (homed axes, options, door...)
  bool homedX() const { return homeFlag >= 0 && (homeFlag & 1); }
  bool homedY() const { return homeFlag >= 0 && (homeFlag & 2); }
  bool homedZ() const { return homeFlag >= 0 && (homeFlag & 4); }
  bool homedKnown() const { return homeFlag >= 0; }
  // AI / print options as reported (-1 = not reported by this printer = not supported)
  int optSpaghetti = -1, optFirstLayer = -1, optPlateMarker = -1, optAutoRecovery = -1, optSound = -1,
      optTangle = -1, optDoorOpen = -1;
  std::string haltSensitivity;
  std::vector<int> skippedObjects;              // s_obj: identify_ids already skipped in this job
  std::vector<KProfile> kProfiles;              // saved flow-dynamics profiles (extrusion_cali_get reply)
  uint32_t kProfilesVersion = 0;
  std::string nozzleDiameter, nozzleType;
  std::vector<FirmwareModule> firmware;
  uint32_t reports = 0;

  // Merge one MQTT report. Fields missing from a partial report keep their
  // previous value. Returns false if the JSON could not be parsed.
  bool applyReport(const char* json, size_t len);

  JobState job() const;
  bool isPrinting() const { return job() == JobState::Running || job() == JobState::Paused || job() == JobState::Prepare; }
  bool hasError() const {
    return printError != 0 || !hms.empty() ||
           (klipper.isKlipper && (klipper.klippyState == "shutdown" || klipper.klippyState == "error" ||
                                  klipper.guardState == "alert"));
  }
  const char* firmwareVersion(const char* module) const;
};

// Report fan values are 0..15; panels show percent.
int fanLevelToPct(int level15);

// Human text for stg_cur (community-documented ids); nullptr if unknown/none.
const char* stageText(int stage);

// Stages where the printer is paused waiting for the user.
bool stageNeedsUser(int stage);
// The printer is busy with a non-print task (calibration, homing, heating, filament change).
bool stageIsBusy(int stage);
