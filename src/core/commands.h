// Builders for request-topic JSON. Same payloads as the Phase 1 bench tool.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct WireMapping;

enum class Fan : uint8_t { Part = 1, Aux = 2, Chamber = 3 };

class Commands {
 public:
  std::string pushAll();
  std::string getVersion();
  std::string pause();
  std::string resume();
  std::string stop();
  std::string speed(int level);              // 1..4, clamped
  std::string gcode(const std::string& line);
  std::string fan(Fan fan, int percent);     // 0..100
  std::string nozzleTemp(int celsius);
  std::string bedTemp(int celsius);
  std::string chamberTemp(int celsius);      // heated-chamber models only
  std::string light(bool on, const char* node = "chamber_light");
  std::string skipObjects(const std::vector<int>& ids);
  std::string startFile(const std::string& path, int plate, bool useAms);

  // Motion (relative move, then back to absolute). axis: 'X','Y','Z'
  std::string move(char axis, float mm, int feedMmPerMin);
  std::string home(const char* axes = "");   // "" = all, "XY", "Z"
  std::string extrude(float mm, int feedMmPerMin = 300);  // negative = retract
  std::string motorsOff();

  // AMS: load slot (amsId*4 + tray) at temperature; unload current filament.
  std::string amsLoad(int amsId, int tray, int nozzleC);
  std::string amsUnload(int nozzleC);
  // Set what a slot holds (AMS unit + slot, or ams 255 / tray 254 for the external spool).
  // colorRGB "RRGGBB" (alpha FF is added). Community-documented "ams_filament_setting".
  std::string amsFilamentSetting(int amsId, int slot, const std::string& infoIdx, const std::string& type,
                                 const std::string& colorRGB, int minC, int maxC);
  // AMS 2 Pro / AMS HT dryer (community-found "ams_filament_drying"; mode 1 dry, 0 stop; hours).
  // Reported as ignored by P1-series firmware.
  std::string amsDrying(int amsId, bool on, int tempC, int hours, const std::string& filament, bool rotateTray);
  // Flow dynamics (pressure advance): list saved profiles, select one for a slot (cali_idx -1 = default),
  // or set K directly (legacy, deprecated on recent firmware).
  std::string extrusionCaliGet(const std::string& nozzleDiameter);
  std::string extrusionCaliSel(int amsId, int slot, int trayIdx, int caliIdx);
  std::string extrusionCaliSet(int trayIdx, float k, float n = 1.4f);
  // Home all axes; on nozzle-probing printers heat the nozzle first (M109 waits), then put the
  // nozzle target back to what it was (0 = off).
  std::string homeHeated(int heatC, int restoreC);
  // Print options (community-documented "print_option"): auto_recovery, sound_enable,
  // filament_tangle_detect, nozzle_blob_detect, air_print_detect ...
  std::string printOption(const char* key, bool on);
  // AI camera detections ("xcam_control_set"): spaghetti_detector, first_layer_inspector,
  // buildplate_marker_detector, printing_monitor. sensitivity: "low" | "medium" | "high".
  std::string xcamControl(const char* module, bool on, bool haltPrint, const char* sensitivity);
  // Re-read a slot's RFID tag ("sync" with the spool). Community-documented "ams_get_rfid".
  std::string amsReadRfid(int amsId, int slot);
  // Load by tray index: ams*4+slot, AMS HT unit id (128+), 254 external.
  std::string amsLoadTarget(int target, int nozzleC);

  // Built-in calibrations (community-documented bitmask, verify with the bench tool):
  // lidar = micro lidar (X1), vibration = resonance compensation, bed = bed leveling, motor = motor noise
  std::string calibration(bool lidar, bool vibration, bool bedLeveling, bool motorNoise);
  // Start a stored file with all options.
  std::string startFileEx(const std::string& path, int plate, bool useAms, bool bedLeveling, bool flowCali,
                          bool timelapse, bool vibrationCali);
  // Same, with the filament -> AMS slot mapping (see ams_mapping.h).
  std::string startFileMapped(const std::string& path, int plate, bool useAms, bool bedLeveling, bool flowCali,
                              bool timelapse, bool vibrationCali, const WireMapping& mapping);

  // Acknowledge the current print error so the printer can resume (community-documented).
  std::string cleanPrintError(long printError);

  uint32_t lastSeq() const { return seq_; }

 private:
  uint32_t seq_ = 0;
  std::string printCmd(const char* command, const char* param = nullptr);
  std::string amsChange(int target, int nozzleC);
};

// Safety limits used by the UI and the builders.
constexpr int kMinExtrudeTempC = 170;
