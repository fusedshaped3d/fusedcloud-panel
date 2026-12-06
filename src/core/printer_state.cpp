#include "printer_state.h"

#include <ArduinoJson.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

int fanLevelToPct(int level15) {
  if (level15 < 0) return -1;
  if (level15 > 15) level15 = 15;
  int pct = (level15 * 100 + 7) / 15;
  return ((pct + 5) / 10) * 10;
}

const char* stageText(int s) {
  switch (s) {
    case 1: return "Auto bed leveling";
    case 2: return "Heating bed";
    case 3: return "Vibration compensation";
    case 4: return "Changing filament";
    case 5: return "Paused (M400)";
    case 6: return "Paused: filament ran out";
    case 7: return "Heating nozzle";
    case 8: return "Calibrating extrusion";
    case 9: return "Scanning bed surface";
    case 10: return "Inspecting first layer";
    case 11: return "Identifying build plate";
    case 12: return "Calibrating micro lidar";
    case 13: return "Homing toolhead";
    case 14: return "Cleaning nozzle tip";
    case 15: return "Checking extruder temperature";
    case 16: return "Paused by user";
    case 17: return "Paused: front cover fell";
    case 18: return "Calibrating micro lidar";
    case 19: return "Calibrating extrusion flow";
    case 20: return "Paused: nozzle temperature fault";
    case 21: return "Paused: bed temperature fault";
    case 22: return "Unloading filament";
    case 23: return "Paused: skipped step";
    case 24: return "Loading filament";
    case 25: return "Calibrating motor noise";
    case 26: return "Paused: AMS lost";
    case 27: return "Paused: heatbreak fan slow";
    case 28: return "Paused: chamber temperature fault";
    case 29: return "Cooling chamber";
    case 30: return "Paused by G-code";
    case 31: return "Motor noise showoff";
    case 32: return "Paused: nozzle covered with filament";
    case 33: return "Paused: cutter error";
    case 34: return "Paused: first layer error";
    case 35: return "Paused: nozzle clog";
    default: return nullptr;  // 0 / 255 / -1: printing normally or idle
  }
}

bool stageIsBusy(int s) {
  switch (s) {
    case 1: case 2: case 3: case 4: case 7: case 8: case 9: case 12: case 13: case 14: case 15: case 18: case 19:
    case 22: case 24: case 25: case 29: case 31: return true;
    default: return false;
  }
}

bool stageNeedsUser(int s) {
  switch (s) {
    case 6: case 17: case 20: case 21: case 23: case 26: case 27:
    case 28: case 32: case 33: case 34: case 35: return true;
    default: return false;
  }
}

namespace {

bool readInt(JsonVariantConst v, int& out) {
  if (v.isNull()) return false;
  if (v.is<int>()) { out = v.as<int>(); return true; }
  if (v.is<float>()) { out = (int)v.as<float>(); return true; }
  if (v.is<const char*>()) {
    const char* s = v.as<const char*>();
    char* end = nullptr;
    long n = strtol(s, &end, 10);
    if (end == s) return false;
    out = (int)n;
    return true;
  }
  return false;
}

bool readFloat(JsonVariantConst v, float& out) {
  if (v.isNull()) return false;
  if (v.is<float>() || v.is<int>()) { out = v.as<float>(); return true; }
  if (v.is<const char*>()) { out = strtof(v.as<const char*>(), nullptr); return true; }
  return false;
}

void readStr(JsonVariantConst v, std::string& out) {
  if (v.is<const char*>()) out = v.as<const char*>();
  else if (v.is<float>()) {
    char b[16];
    snprintf(b, sizeof b, "%.1f", v.as<float>());
    out = b;
  }
}

}  // namespace

bool PrinterState::applyReport(const char* json, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return false;
  reports++;

  JsonArrayConst modules = doc["info"]["module"];
  if (!modules.isNull()) {
    firmware.clear();
    for (JsonObjectConst m : modules) {
      FirmwareModule fm;
      readStr(m["name"], fm.name);
      readStr(m["sw_ver"], fm.version);
      readStr(m["product_name"], fm.product);
      if (!fm.name.empty()) firmware.push_back(fm);
    }
  }

  JsonObjectConst p = doc["print"];
  if (p.isNull()) return true;
  // saved flow-dynamics profiles (reply to extrusion_cali_get)
  if (p["command"].is<const char*>() && strcmp(p["command"].as<const char*>(), "extrusion_cali_get") == 0) {
    kProfiles.clear();
    for (JsonObjectConst f : p["filaments"].as<JsonArrayConst>()) {
      KProfile kp;
      readInt(f["cali_idx"], kp.caliIdx);
      readStr(f["filament_id"], kp.filamentId);
      readStr(f["name"], kp.name);
      if (!f["k_value"].isNull()) kp.k = f["k_value"].is<const char*>() ? (float)atof(f["k_value"].as<const char*>()) : f["k_value"].as<float>();
      kProfiles.push_back(kp);
    }
    kProfilesVersion++;
  }

  readStr(p["gcode_state"], gcodeState);
  if (!p["home_flag"].isNull()) {
    homeFlag = p["home_flag"].as<long>();
    // bits as decoded by community tools (pybambu HomeFlag)
    optAutoRecovery = (homeFlag >> 4) & 1;
    optSound = (homeFlag >> 17) & 1;
    if ((homeFlag >> 18) & 1) optTangle = (homeFlag >> 19) & 1;
    optDoorOpen = (homeFlag >> 23) & 1;
  }
  JsonObjectConst xc = p["xcam"];
  if (!xc.isNull()) {
    if (!xc["spaghetti_detector"].isNull()) optSpaghetti = xc["spaghetti_detector"].as<bool>();
    else if (!xc["print_halt"].isNull()) optSpaghetti = xc["print_halt"].as<bool>();
    if (!xc["first_layer_inspector"].isNull()) optFirstLayer = xc["first_layer_inspector"].as<bool>();
    if (!xc["buildplate_marker_detector"].isNull()) optPlateMarker = xc["buildplate_marker_detector"].as<bool>();
    readStr(xc["halt_print_sensitivity"], haltSensitivity);
  }
  if (p["s_obj"].is<JsonArrayConst>()) {
    skippedObjects.clear();
    for (JsonVariantConst v : p["s_obj"].as<JsonArrayConst>()) skippedObjects.push_back(v.as<int>());
  }
  readStr(p["gcode_file"], gcodeFile);
  if (p["subtask_name"].is<const char*>() && strlen(p["subtask_name"].as<const char*>()))
    readStr(p["subtask_name"], file);
  else if (p["gcode_file"].is<const char*>() && strlen(p["gcode_file"].as<const char*>()))
    readStr(p["gcode_file"], file);

  readInt(p["mc_percent"], progress);
  readInt(p["mc_remaining_time"], remainingMin);
  readInt(p["layer_num"], layer);
  readInt(p["total_layer_num"], totalLayers);
  readInt(p["stg_cur"], stage);
  readFloat(p["nozzle_temper"], nozzle);
  readFloat(p["nozzle_target_temper"], nozzleTarget);
  readFloat(p["bed_temper"], bed);
  readFloat(p["bed_target_temper"], bedTarget);
  readFloat(p["chamber_temper"], chamber);
  readInt(p["spd_lvl"], speedLevel);
  readStr(p["nozzle_diameter"], nozzleDiameter);
  readStr(p["nozzle_type"], nozzleType);

  int lvl;
  if (readInt(p["cooling_fan_speed"], lvl)) fanPartPct = fanLevelToPct(lvl);
  if (readInt(p["big_fan1_speed"], lvl)) fanAuxPct = fanLevelToPct(lvl);
  if (readInt(p["big_fan2_speed"], lvl)) fanChamberPct = fanLevelToPct(lvl);

  for (JsonObjectConst l : p["lights_report"].as<JsonArrayConst>()) {
    const char* node = l["node"] | "";
    const char* mode = l["mode"] | "";
    int on = strcmp(mode, "off") == 0 ? 0 : 1;
    if (!strcmp(node, "chamber_light")) chamberLight = on;
    else if (!strcmp(node, "work_light")) workLight = on;
  }

  readStr(p["wifi_signal"], wifi);
  if (!p["print_error"].isNull()) printError = p["print_error"].as<long>();

  if (p["hms"].is<JsonArrayConst>()) {
    hms.clear();
    for (JsonObjectConst h : p["hms"].as<JsonArrayConst>()) {
      uint32_t attr = h["attr"] | 0u, code = h["code"] | 0u;
      char b[24];
      snprintf(b, sizeof b, "%04X_%04X_%04X_%04X", (unsigned)(attr >> 16), (unsigned)(attr & 0xFFFF),
               (unsigned)(code >> 16), (unsigned)(code & 0xFFFF));
      hms.push_back(b);
    }
  }

  JsonObjectConst amsRoot = p["ams"];
  if (!amsRoot.isNull()) {
    readInt(amsRoot["tray_now"], amsTrayNow);
    readInt(amsRoot["tray_tar"], amsTrayTarget);
    readInt(amsRoot["tray_pre"], amsTrayPrev);
    if (amsRoot["ams_exist_bits"].is<const char*>())
      amsExistBits = strtol(amsRoot["ams_exist_bits"].as<const char*>(), nullptr, 16);
  }
  { int v = -1; if (readInt(p["ams_status"], v)) amsStatus = v; }
  JsonArrayConst units = amsRoot["ams"];
  if (!units.isNull()) {
    std::vector<AmsUnit> next;
    for (JsonObjectConst u : units) {
      AmsUnit unit;
      readInt(u["id"], unit.id);
      // keep previous tray data for this unit when the update is partial
      for (const AmsUnit& old : ams)
        if (old.id == unit.id) unit = old;
      readInt(u["humidity"], unit.humidity);
      readInt(u["humidity_raw"], unit.humidityPct);
      readInt(u["dry_time"], unit.dryRemainMin);
      if (unit.dryRemainMin > 60 * 24 * 7) unit.dryRemainMin = 0;   // firmware reports a huge value after a stop
      readInt(u["dry_temp"], unit.dryTargetC);
      if (!u["temp"].isNull()) unit.temp = u["temp"].is<const char*>() ? (float)atof(u["temp"].as<const char*>()) : u["temp"].as<float>();
      if (u["info"].is<const char*>()) unit.info = strtol(u["info"].as<const char*>(), nullptr, 16);
      else if (u["info"].is<long>()) unit.info = u["info"].as<long>();
      for (JsonObjectConst t : u["tray"].as<JsonArrayConst>()) {
        int slot = -1;
        if (!readInt(t["id"], slot) || slot < 0 || slot > 3) continue;
        AmsTray& tray = unit.trays[slot];
        if (!t["tray_type"].isNull()) {
          tray.present = t["tray_type"].is<const char*>() && strlen(t["tray_type"].as<const char*>()) > 0;
          readStr(t["tray_type"], tray.type);
        }
        readStr(t["tray_color"], tray.color);
        readInt(t["remain"], tray.remainPct);
        readStr(t["tray_info_idx"], tray.infoIdx);
        readStr(t["tray_sub_brands"], tray.subBrands);
        if (!t["k"].isNull()) tray.k = t["k"].is<const char*>() ? (float)atof(t["k"].as<const char*>()) : t["k"].as<float>();
        readInt(t["cali_idx"], tray.caliIdx);
      }
      next.push_back(unit);
    }
    ams = next;
  }
  JsonObjectConst vt = p["vt_tray"];
  if (!vt.isNull()) {
    if (!vt["tray_type"].isNull()) {
      external.present = vt["tray_type"].is<const char*>() && strlen(vt["tray_type"].as<const char*>()) > 0;
      readStr(vt["tray_type"], external.type);
    }
    readStr(vt["tray_color"], external.color);
    readInt(vt["remain"], external.remainPct);
    readStr(vt["tray_info_idx"], external.infoIdx);
    readStr(vt["tray_sub_brands"], external.subBrands);
    if (!vt["k"].isNull()) external.k = vt["k"].is<const char*>() ? (float)atof(vt["k"].as<const char*>()) : vt["k"].as<float>();
    readInt(vt["cali_idx"], external.caliIdx);
  }
  return true;
}

JobState PrinterState::job() const {
  const std::string& s = gcodeState;
  if (s == "IDLE") return JobState::Idle;
  if (s == "PREPARE" || s == "SLICING") return JobState::Prepare;
  if (s == "RUNNING") return JobState::Running;
  if (s == "PAUSE") return JobState::Paused;
  if (s == "FINISH") return JobState::Finished;
  if (s == "FAILED") return JobState::Failed;
  return JobState::Unknown;
}

const char* PrinterState::firmwareVersion(const char* module) const {
  for (const FirmwareModule& m : firmware)
    if (m.name == module) return m.version.c_str();
  return nullptr;
}
