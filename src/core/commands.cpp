#include "commands.h"
#include "ams_mapping.h"

#include <ArduinoJson.h>
#include <cmath>
#include <cstdio>

namespace {
std::string dump(const JsonDocument& doc) {
  std::string out;
  serializeJson(doc, out);
  return out;
}
int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
}  // namespace

std::string Commands::printCmd(const char* command, const char* param) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = command;
  if (param) p["param"] = param;
  return dump(doc);
}

std::string Commands::pushAll() {
  JsonDocument doc;
  doc["pushing"]["sequence_id"] = std::to_string(++seq_);
  doc["pushing"]["command"] = "pushall";
  return dump(doc);
}

std::string Commands::getVersion() {
  JsonDocument doc;
  doc["info"]["sequence_id"] = std::to_string(++seq_);
  doc["info"]["command"] = "get_version";
  return dump(doc);
}

std::string Commands::pause() { return printCmd("pause"); }
std::string Commands::resume() { return printCmd("resume"); }
std::string Commands::stop() { return printCmd("stop"); }

std::string Commands::speed(int level) {
  std::string p = std::to_string(clampi(level, 1, 4));
  return printCmd("print_speed", p.c_str());
}

std::string Commands::gcode(const std::string& line) {
  std::string l = line;
  if (l.empty() || l.back() != '\n') l += '\n';
  return printCmd("gcode_line", l.c_str());
}

std::string Commands::fan(Fan f, int percent) {
  int pwm = (clampi(percent, 0, 100) * 255 + 50) / 100;
  return gcode("M106 P" + std::to_string((int)f) + " S" + std::to_string(pwm));
}

std::string Commands::nozzleTemp(int c) { return gcode("M104 S" + std::to_string(clampi(c, 0, 350))); }
std::string Commands::bedTemp(int c) { return gcode("M140 S" + std::to_string(clampi(c, 0, 120))); }

std::string Commands::light(bool on, const char* node) {
  JsonDocument doc;
  JsonObject s = doc["system"].to<JsonObject>();
  s["sequence_id"] = std::to_string(++seq_);
  s["command"] = "ledctrl";
  s["led_node"] = node;
  s["led_mode"] = on ? "on" : "off";
  s["led_on_time"] = 500;
  s["led_off_time"] = 500;
  s["loop_times"] = 0;
  s["interval_time"] = 0;
  return dump(doc);
}

std::string Commands::skipObjects(const std::vector<int>& ids) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "skip_objects";
  JsonArray arr = p["obj_list"].to<JsonArray>();
  for (int id : ids) arr.add(id);
  return dump(doc);
}

std::string Commands::startFile(const std::string& path, int plate, bool useAms) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  std::string clean = path;
  while (!clean.empty() && clean[0] == '/') clean.erase(0, 1);
  std::string name = clean.substr(clean.find_last_of('/') == std::string::npos ? 0 : clean.find_last_of('/') + 1);
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "project_file";
  p["param"] = "Metadata/plate_" + std::to_string(plate) + ".gcode";
  p["url"] = "ftp://" + clean;
  p["subtask_name"] = name;
  p["project_id"] = "0";
  p["profile_id"] = "0";
  p["task_id"] = "0";
  p["subtask_id"] = "0";
  p["md5"] = "";
  p["timelapse"] = false;
  p["bed_type"] = "auto";
  p["bed_levelling"] = true;
  p["flow_cali"] = false;
  p["vibration_cali"] = false;
  p["layer_inspect"] = false;
  p["use_ams"] = useAms;
  p["ams_mapping"].to<JsonArray>();
  return dump(doc);
}

std::string Commands::chamberTemp(int c) { return gcode("M141 S" + std::to_string(clampi(c, 0, 65))); }

namespace {
std::string fmtMm(float v) {
  char b[24];
  snprintf(b, sizeof b, "%.2f", v);
  std::string s = b;
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}
}  // namespace

std::string Commands::move(char axis, float mm, int feed) {
  if (axis != 'X' && axis != 'Y' && axis != 'Z') axis = 'Z';
  if (mm > 100) mm = 100;
  if (mm < -100) mm = -100;
  return gcode("M211 S\nM211 X1 Y1 Z1\nM1002 push_ref_mode\nG91\nG1 " + std::string(1, axis) + fmtMm(mm) +
               " F" + std::to_string(clampi(feed, 60, 12000)) + "\nM1002 pop_ref_mode\nM211 R");
}

std::string Commands::home(const char* axes) {
  std::string a = axes ? axes : "";
  return gcode(a.empty() ? "G28" : "G28 " + std::string(a.find('X') != std::string::npos ? "X " : "") +
                                       (a.find('Y') != std::string::npos ? "Y " : "") +
                                       (a.find('Z') != std::string::npos ? "Z" : ""));
}

std::string Commands::extrude(float mm, int feed) {
  if (mm > 50) mm = 50;
  if (mm < -50) mm = -50;
  // Same template Bambu Studio uses for its extruder buttons.
  return gcode("M211 S\nM211 X1 Y1 Z1\nM1002 push_ref_mode\nG91\nG1 E" + fmtMm(mm) + " F" +
               std::to_string(clampi(feed, 60, 600)) + "\nM1002 pop_ref_mode\nM211 R");
}

std::string Commands::motorsOff() { return gcode("M18"); }

std::string Commands::amsChange(int target, int nozzleC) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "ams_change_filament";
  p["target"] = target;
  p["curr_temp"] = clampi(nozzleC, 190, 300);
  p["tar_temp"] = clampi(nozzleC, 190, 300);
  return dump(doc);
}

std::string Commands::amsLoad(int amsId, int tray, int nozzleC) {
  return amsChange(clampi(amsId, 0, 3) * 4 + clampi(tray, 0, 3), nozzleC);
}

std::string Commands::amsUnload(int nozzleC) { return amsChange(255, nozzleC); }

std::string Commands::amsLoadTarget(int target, int nozzleC) {
  if (target < 0 || (target > 15 && target < 128 && target != 254) || target > 254) target = 0;
  return amsChange(target, nozzleC);
}

std::string Commands::calibration(bool lidar, bool vibration, bool bedLeveling, bool motorNoise) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "calibration";
  p["option"] = (lidar ? 1 : 0) | (vibration ? 2 : 0) | (bedLeveling ? 4 : 0) | (motorNoise ? 8 : 0);
  return dump(doc);
}

std::string Commands::startFileEx(const std::string& path, int plate, bool useAms, bool bedLeveling, bool flowCali,
                                  bool timelapse, bool vibrationCali) {
  JsonDocument doc;
  deserializeJson(doc, startFile(path, plate, useAms));
  JsonObject p = doc["print"];
  p["bed_levelling"] = bedLeveling;
  p["flow_cali"] = flowCali;
  p["timelapse"] = timelapse;
  p["vibration_cali"] = vibrationCali;
  return dump(doc);
}

std::string Commands::startFileMapped(const std::string& path, int plate, bool useAms, bool bedLeveling,
                                      bool flowCali, bool timelapse, bool vibrationCali, const WireMapping& m) {
  JsonDocument doc;
  deserializeJson(doc, startFileEx(path, plate, useAms, bedLeveling, flowCali, timelapse, vibrationCali));
  JsonObject p = doc["print"];
  if (useAms) {
    JsonArray a = p["ams_mapping"].to<JsonArray>();
    for (int v : m.legacy) a.add(v);
    JsonArray a2 = p["ams_mapping2"].to<JsonArray>();
    for (const SlotRef& r : m.v2) {
      JsonObject o = a2.add<JsonObject>();
      o["ams_id"] = r.ams;
      o["slot_id"] = r.slot;
    }
  }
  return dump(doc);
}

std::string Commands::cleanPrintError(long printError) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "clean_print_error";
  p["subtask_id"] = "";
  p["print_error"] = printError;
  return dump(doc);
}

std::string Commands::amsFilamentSetting(int amsId, int slot, const std::string& infoIdx, const std::string& type,
                                         const std::string& colorRGB, int minC, int maxC) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "ams_filament_setting";
  bool ext = amsId >= 254;
  p["ams_id"] = ext ? 255 : amsId;
  p["slot_id"] = ext ? 0 : slot;
  p["tray_id"] = ext ? 254 : (amsId >= 128 ? amsId : amsId * 4 + slot);
  p["tray_id_name"] = "";
  p["tray_info_idx"] = infoIdx;
  std::string c = colorRGB;
  if (!c.empty() && c[0] == '#') c.erase(0, 1);
  if (c.size() == 6) c += "FF";
  p["tray_color"] = c;
  p["nozzle_temp_min"] = clampi(minC, 150, 350);
  p["nozzle_temp_max"] = clampi(maxC, 150, 350);
  p["tray_type"] = type;
  return dump(doc);
}

std::string Commands::amsDrying(int amsId, bool on, int tempC, int hours, const std::string& filament, bool rotateTray) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "ams_filament_drying";
  p["ams_id"] = amsId;
  p["mode"] = on ? 1 : 0;
  p["temp"] = on ? clampi(tempC, 45, 85) : 0;      // reported: below 45 does nothing
  p["cooling_temp"] = on ? 45 : 40;
  p["duration"] = on ? clampi(hours, 1, 24) : 0;
  p["humidity"] = 0;
  p["rotate_tray"] = on && rotateTray;
  if (on && !filament.empty()) p["filament"] = filament;
  return dump(doc);
}

std::string Commands::extrusionCaliGet(const std::string& nozzle) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "extrusion_cali_get";
  p["filament_id"] = "";
  p["nozzle_diameter"] = nozzle.empty() ? "0.4" : nozzle;
  return dump(doc);
}

std::string Commands::extrusionCaliSel(int amsId, int slot, int trayIdx, int caliIdx) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "extrusion_cali_sel";
  bool ext = amsId >= 254;
  p["ams_id"] = ext ? 255 : amsId;
  p["tray_id"] = ext ? 254 : trayIdx;
  p["slot_id"] = ext ? 0 : slot;
  p["cali_idx"] = caliIdx < -1 ? -1 : caliIdx;
  return dump(doc);
}

std::string Commands::extrusionCaliSet(int trayIdx, float k, float n) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "extrusion_cali_set";
  p["tray_id"] = trayIdx;
  p["slot_id"] = trayIdx == 254 ? 0 : trayIdx % 4;
  if (k < 0) k = 0;
  if (k > 1) k = 1;
  p["k_value"] = roundf(k * 1000) / 1000;
  p["n_coef"] = n;
  return dump(doc);
}

std::string Commands::amsReadRfid(int amsId, int slot) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "ams_get_rfid";
  p["ams_id"] = amsId;
  p["slot_id"] = slot;
  return dump(doc);
}

std::string Commands::homeHeated(int heatC, int restoreC) {
  if (heatC <= 0) return home();
  std::string g = "M109 S" + std::to_string(clampi(heatC, 100, 200)) + "\nG28\nM104 S" + std::to_string(clampi(restoreC, 0, 350));
  return gcode(g);
}

std::string Commands::printOption(const char* key, bool on) {
  JsonDocument doc;
  JsonObject p = doc["print"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "print_option";
  p[key] = on;
  return dump(doc);
}

std::string Commands::xcamControl(const char* module, bool on, bool haltPrint, const char* sensitivity) {
  JsonDocument doc;
  JsonObject p = doc["xcam"].to<JsonObject>();
  p["sequence_id"] = std::to_string(++seq_);
  p["command"] = "xcam_control_set";
  p["module_name"] = module;
  p["control"] = on;
  p["enable"] = on;
  p["print_halt"] = haltPrint;
  if (sensitivity && *sensitivity) p["halt_print_sensitivity"] = sensitivity;
  return dump(doc);
}
