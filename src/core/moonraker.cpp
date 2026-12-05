#include "moonraker.h"

#include <ArduinoJson.h>

#include "file_service.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
bool startsWith(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
bool has(const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); }

std::string jsonStr(const JsonDocument& d) {
  std::string out;
  serializeJson(d, out);
  return out;
}

int pct(float v) { return (int)lroundf(std::clamp(v, 0.f, 1.f) * 100); }

// Klipper / Jinja values come back as JSON; strings in macros are plain strings.
std::string str(JsonVariantConst v) { return v.is<const char*>() ? std::string(v.as<const char*>()) : std::string(); }
}  // namespace

std::string urlEncode(const std::string& v) {
  static const char* hex = "0123456789ABCDEF";
  std::string o;
  for (unsigned char c : v) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') o += (char)c;
    else {
      o += '%';
      o += hex[c >> 4];
      o += hex[c & 15];
    }
  }
  return o;
}

std::string moonrakerListPath() { return "/printer/objects/list"; }

std::string moonrakerBoardsPath(const KlipperInfo& k) {
  std::string p = "/printer/objects/query?mcu";
  for (const std::string& o : k.objects)
    if (startsWith(o, "mcu ")) p += "&" + urlEncode(o);
  return p;
}

std::string moonrakerQueryPath(const KlipperInfo& k) {
  std::vector<std::string> q = {"webhooks", "print_stats", "virtual_sdcard", "display_status", "heater_bed",
                                "toolhead", "gcode_move", "fan", "idle_timeout", "exclude_object"};
  if (has(k.objects, "bed_mesh")) q.push_back("bed_mesh");
  for (const std::string& o : k.objects) {
    bool want = startsWith(o, "extruder") || startsWith(o, "temperature_sensor") || startsWith(o, "fan_generic") ||
                startsWith(o, "heater_generic") || startsWith(o, "controller_fan") || startsWith(o, "heater_fan") ||
                o == k.lightObject || o == "mmu" || o == "mmu_machine" || o == "toolchanger" || startsWith(o, "tool ") ||
                startsWith(o, "AFC_stepper ") || startsWith(o, "AFC_lane ") || startsWith(o, "smuff") || startsWith(o, "bmcu") || o == "firmware_retraction" || o == "AFC" || o == "save_variables" || o == "configfile" ||
                startsWith(o, "gcode_macro _FUSED_GUARD") || startsWith(o, "gcode_macro _FUSED_HEALTH") ||
                startsWith(o, "gcode_macro _FUSED_MAINT") || startsWith(o, "gcode_macro _FUSED_DRY") ||
                startsWith(o, "gcode_macro _FUSED_TOOLS") || startsWith(o, "gcode_macro _FUSED_PLR") ||
                startsWith(o, "gcode_macro _FUSED_LINK") || startsWith(o, "gcode_macro _FUSED_LED");
    if (o == "configfile") want = k.kinematics.empty();   // big object: only until kinematics is known
    if (want && !has(q, o)) q.push_back(o);
  }
  if (k.kinematics.empty() && !has(q, "configfile")) q.push_back("configfile");
  std::string p = "/printer/objects/query?";
  for (size_t i = 0; i < q.size(); i++) {
    if (i) p += "&";
    p += urlEncode(q[i]);
    if (q[i] == "configfile") p += "=settings";
  }
  return p;
}

bool moonrakerApplyList(const char* json, size_t len, PrinterState& s) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonArrayConst a = d["result"]["objects"];
  if (a.isNull()) return false;
  KlipperInfo& k = s.klipper;
  k.isKlipper = true;
  k.objects.clear();
  k.macros.clear();
  k.kinematics.clear();   // read the config once more (macros / mesh may have changed after a restart)
  k.fans.clear();
  k.lightObject.clear();
  k.fused = false;
  k.dryer = false;
  k.mmu.clear();
  k.mmuUnits.clear();
  k.mmuModel.clear();
  for (JsonVariantConst v : a) {
    std::string o = str(v);
    k.objects.push_back(o);
    if (startsWith(o, "gcode_macro ")) {
      std::string m = o.substr(12);
      if (startsWith(m, "_FUSED")) k.fused = true;
      if (!m.empty() && m[0] != '_') k.macros.push_back(m);
    }
    if (startsWith(o, "fan_generic ") || startsWith(o, "controller_fan ") || startsWith(o, "heater_fan "))
      k.fans.push_back(o);
    if (o == "heater_generic dryer") k.dryer = true;
    if (o == "mmu") k.mmu = "happy_hare";
    if (o == "AFC") k.mmu = "afc";
    if (o == "toolchanger" && k.mmu.empty()) k.mmu = "toolchanger";
    if (startsWith(o, "smuff") && k.mmu.empty()) k.mmu = "smuff";
    if (startsWith(o, "bmcu") && k.mmu.empty()) k.mmu = "bmcu";
    // unit models from AFC object names: AFC_BoxTurtle Turtle_1, AFC_NightOwl, AFC_HTLF, AFC_QuattroBox, AFC_vivid ...
    if (startsWith(o, "AFC_") && o.find(' ') != std::string::npos && !startsWith(o, "AFC_stepper") && !startsWith(o, "AFC_lane") &&
        !startsWith(o, "AFC_hub") && !startsWith(o, "AFC_extruder") && !startsWith(o, "AFC_buffer") && !startsWith(o, "AFC_led") &&
        !startsWith(o, "AFC_prep") && !startsWith(o, "AFC_screen") && !startsWith(o, "AFC_FPS") && !startsWith(o, "AFC_spool")) {
      KlipperInfo::MmuUnit u;
      u.model = o.substr(4, o.find(' ') - 4);
      u.name = o.substr(o.find(' ') + 1);
      if (u.model == "BoxTurtle") u.model = "BoxTurtle";
      else if (u.model == "vivid" || u.model == "ViViD" || u.model == "VVD") u.model = "BTT ViViD";
      else if (u.model == "HTLF") u.model = "Happy Turtle Lettuce Feeder";
      k.mmuUnits.push_back(u);
    }
    // light: prefer a case / chamber light, else any led
    bool lightLike = (startsWith(o, "led ") || startsWith(o, "neopixel ") || startsWith(o, "output_pin ")) &&
                     (o.find("light") != std::string::npos || o.find("case") != std::string::npos ||
                      o.find("chamber") != std::string::npos);
    if (lightLike && k.lightObject.empty()) k.lightObject = o;
  }
  std::sort(k.macros.begin(), k.macros.end());
  if (k.mmu.empty())   // macro-driven units: 3DChameleon, Co Print KCM, Panda feeder, plain T0..Tn
    for (const std::string& m : k.macros) {
      std::string u = m;
      for (char& c : u) c = toupper((unsigned char)c);
      if (u.find("CHAMELEON") != std::string::npos) { k.mmu = "chameleon"; k.mmuModel = "3DChameleon"; }
      else if (u.find("KCM") != std::string::npos) { k.mmu = "generic"; k.mmuModel = "Co Print KCM"; }
      else if (u.find("PANDA") != std::string::npos && u.find("FEED") != std::string::npos) { k.mmu = "generic"; k.mmuModel = "BIQU Panda feeder"; }
    }
  if (k.mmu == "smuff") k.mmuModel = "SMuFF";
  if (k.mmu == "bmcu") k.mmuModel = "BMCU";
  if (k.mmu == "toolchanger") k.mmuModel = "Toolchanger";
  if (k.mmu == "afc" && !k.mmuUnits.empty()) {
    k.mmuModel = k.mmuUnits[0].model;
    for (auto& u : k.mmuUnits) if (u.model != k.mmuModel) { k.mmuModel = "AFC (mixed units)"; break; }
  }
  k.version++;
  return true;
}

bool moonrakerApplyInfo(const char* json, size_t len, PrinterState& s) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonObjectConst r = d["result"];
  if (r.isNull()) return false;
  KlipperInfo& k = s.klipper;
  k.isKlipper = true;
  k.klippyState = str(r["state"]);
  k.klippyMessage = str(r["state_message"]);
  k.hostname = str(r["hostname"]);
  k.softwareVersion = str(r["software_version"]);
  return true;
}

bool moonrakerApplyWebcams(const char* json, size_t len, PrinterState& s, const std::string& host) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonArrayConst a = d["result"]["webcams"];
  if (a.isNull()) return false;
  for (JsonObjectConst w : a) {
    if (w["enabled"].is<bool>() && !w["enabled"].as<bool>()) continue;
    auto abs = [&](std::string u) {
      if (u.empty()) return u;
      if (startsWith(u, "http://") || startsWith(u, "https://")) return u;
      return "http://" + host + (u[0] == '/' ? "" : "/") + u;
    };
    s.klipper.webcamStream = abs(str(w["stream_url"]));
    s.klipper.webcamSnapshot = abs(str(w["snapshot_url"]));
    return true;
  }
  return true;
}

bool moonrakerApplyPlr(const char* json, size_t len, PrinterState& s) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonObjectConst v = d["result"]["status"]["save_variables"]["variables"];
  if (v.isNull()) return false;
  KlipperInfo& k = s.klipper;
  k.plrAvailable = v["plr_active"].is<bool>() ? v["plr_active"].as<bool>() : (v["plr_active"] | 0) != 0;
  k.plrLayer = v["plr_layer"] | -1;
  k.plrZ = v["plr_z"] | NAN;
  k.plrFile = str(v["plr_file"]);
  return true;
}


// ---- multi-material: Happy Hare (ERCF, TradRack, 3MS, Pico MMU, EMU, Angry Beaver, Night Owl ...),
//      AFC (BoxTurtle, NightOwl, HTLF, QuattroBox, ViViD ...), klipper-toolchanger (StealthChanger,
//      TapChanger, MadMax), and simple fallbacks. Lanes are normalised into KlipperInfo::mmuLanes.
static std::string hexColor(JsonVariantConst v) {
  std::string c = str(v);
  if (!c.empty() && c[0] == '#') c.erase(0, 1);
  if (c.size() >= 6) c = c.substr(0, 6);
  for (char& ch : c) ch = toupper((unsigned char)ch);
  return c.size() == 6 ? c : "";
}
static void mmuApply(JsonObjectConst st, KlipperInfo& k) {
  bool changed = false;
  if (JsonObjectConst mm = st["mmu_machine"]) {   // Happy Hare: what hardware
    std::string vendor = str(mm["mmu_vendor"]), ver = str(mm["mmu_version"]);
    if (!vendor.empty()) {
      std::string v = vendor;
      if (v == "ERCF") v = "ERCF" + std::string(ver.empty() ? "" : " v" + ver.substr(0, 1));
      else if (v == "Tradrack") v = "TradRack";
      else if (v == "PicoMMU") v = "Pico MMU";
      else if (v == "AngryBeaver") v = "Angry Beaver";
      else if (v == "NightOwl") v = "NightOwl";
      else if (v == "BoxTurtle") v = "BoxTurtle";
      else if (v == "3MS") v = "3MS";
      else if (v == "EMU") v = "EMU";
      else if (v == "MMX") v = "MMX";
      if (k.mmuModel != v) { k.mmuModel = v; changed = true; }
    }
  }
  if (JsonObjectConst m = st["mmu"]) {   // Happy Hare: gates
    JsonArrayConst gs = m["gate_status"], gc = m["gate_color"], gm = m["gate_material"], ttg = m["ttg_map"];
    size_t n = gs.size();
    if (k.mmuModel.empty()) k.mmuModel = "Happy Hare MMU";
    if (k.mmuLanes.size() != n) { k.mmuLanes.assign(n, {}); changed = true; }
    int gate = m["gate"] | -1;
    for (size_t i = 0; i < n; i++) {
      auto& l = k.mmuLanes[i];
      l.name = "Gate " + std::to_string(i);
      l.unit = "MMU";
      l.status = gs[i] | -1;
      l.color = hexColor(gc[i]);
      l.material = str(gm[i]);
      l.active = (int)i == gate;
      l.tool = -1;
      for (size_t t = 0; t < ttg.size(); t++) if ((int)(ttg[t] | -1) == (int)i) { l.tool = (int)t; break; }
    }
    k.mmuCurrent = gate >= 0 && gate < (int)n ? gate : -1;
    k.mmuAction = str(m["action"]);
    k.mmuFilament = str(m["filament"]);
    changed = true;
  }
  if (JsonObjectConst a = st["AFC"]) {   // AFC: lanes come as separate objects
    std::string cur = str(a["current_load"]);
    if (cur.empty()) cur = str(a["current_lane"]);
    std::vector<KlipperInfo::MmuLane> lanes;
    for (JsonPairConst kv : st) {
      std::string key = kv.key().c_str();
      if (!startsWith(key, "AFC_stepper ") && !startsWith(key, "AFC_lane ")) continue;
      JsonObjectConst o = kv.value();
      KlipperInfo::MmuLane l;
      l.name = key.substr(key.find(' ') + 1);
      l.unit = str(o["unit"]);
      l.material = str(o["material"]);
      l.color = hexColor(o["color"]);
      bool load = o["load"] | false, prep = o["prep"] | false;
      l.status = load ? 2 : prep ? 1 : 0;
      l.weight = o["weight"] | -1.f;
      std::string map = str(o["map"]);
      if (map.size() > 1 && (map[0] == 'T' || map[0] == 't')) l.tool = atoi(map.c_str() + 1);
      l.active = l.name == cur || (o["tool_loaded"] | false);
      lanes.push_back(l);
    }
    if (!lanes.empty()) {
      auto unitIdx = [&](const std::string& u) {   // units in the order Klipper lists them
        for (size_t i = 0; i < k.mmuUnits.size(); i++) if (k.mmuUnits[i].name == u) return (int)i;
        return 999;
      };
      std::stable_sort(lanes.begin(), lanes.end(), [&](const KlipperInfo::MmuLane& x, const KlipperInfo::MmuLane& y) {
        int a = unitIdx(x.unit), b = unitIdx(y.unit);
        if (a != b) return a < b;
        return x.name.size() != y.name.size() ? x.name.size() < y.name.size() : x.name < y.name;
      });
      k.mmuLanes = lanes;
      k.mmuCurrent = -1;
      for (size_t i = 0; i < lanes.size(); i++) if (lanes[i].active) k.mmuCurrent = (int)i;
      for (auto& u : k.mmuUnits) { u.lanes = 0; for (auto& l : lanes) if (l.unit == u.name) u.lanes++; }
      changed = true;
    }
    k.mmuFilament = cur;
    k.mmuAction = str(a["current_state"]);
  }
  if (JsonObjectConst tc = st["toolchanger"]) {   // klipper-toolchanger: each tool is a lane
    JsonArrayConst names = tc["tool_names"], nums = tc["tool_numbers"];
    int curT = tc["tool_number"] | -1;
    std::vector<KlipperInfo::MmuLane> lanes;
    for (size_t i = 0; i < names.size(); i++) {
      KlipperInfo::MmuLane l;
      l.name = str(names[i]);
      l.unit = "Toolchanger";
      l.tool = nums.size() > i ? (nums[i] | (int)i) : (int)i;
      l.active = l.tool == curT;
      l.status = 2;
      lanes.push_back(l);
    }
    // filament colour per tool from Fused OS spools, when present
    for (auto& l : lanes)
      if (l.tool >= 0 && l.tool < (int)k.tools.size()) {
        std::string c = k.tools[l.tool].color;
        if (!c.empty() && c[0] == '#') c.erase(0, 1);
        l.color = c.size() >= 6 ? c.substr(0, 6) : "";
        l.material = k.tools[l.tool].type;
      }
    if (!lanes.empty()) {
      k.mmuLanes = lanes;
      k.mmuCurrent = -1;
      for (size_t i = 0; i < lanes.size(); i++) if (lanes[i].active) k.mmuCurrent = (int)i;
      changed = true;
    }
    k.mmuAction = str(tc["status"]);
  }
  if (changed) k.mmuVersion++;
}

bool moonrakerApplyQuery(const char* json, size_t len, PrinterState& s) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonObjectConst st = d["result"]["status"];
  if (st.isNull()) return false;
  KlipperInfo& k = s.klipper;
  k.isKlipper = true;
  s.reports++;

  if (JsonObjectConst w = st["webhooks"]) {
    k.klippyState = str(w["state"]);
    k.klippyMessage = str(w["state_message"]);
  }
  // job
  if (JsonObjectConst p = st["print_stats"]) {
    std::string ps = str(p["state"]);
    s.gcodeState = ps == "printing" ? "RUNNING" : ps == "paused" ? "PAUSE" : ps == "complete" ? "FINISH"
                 : ps == "error" ? "FAILED" : ps == "cancelled" ? "FAILED" : "IDLE";
    s.file = str(p["filename"]);
    s.gcodeFile = s.file;
    JsonObjectConst info = p["info"];
    if (!info.isNull()) {
      s.layer = info["current_layer"].isNull() ? -1 : info["current_layer"].as<int>();
      s.totalLayers = info["total_layer"].isNull() ? -1 : info["total_layer"].as<int>();
    }
    float printDur = p["print_duration"] | 0.f;
    float prog = -1;
    if (JsonObjectConst ds = st["display_status"]) {
      prog = ds["progress"] | -1.f;
      k.lastMessage = str(ds["message"]);
    }
    if (prog < 0) prog = st["virtual_sdcard"]["progress"] | 0.f;
    bool active = s.gcodeState == "RUNNING" || s.gcodeState == "PAUSE";
    s.progress = active || s.gcodeState == "FINISH" ? pct(s.gcodeState == "FINISH" ? 1.f : prog) : -1;
    // remaining: from elapsed print time and progress (same estimate Mainsail uses for "file")
    // The elapsed/progress rate is the average speed so far; re-scale it by the current speed factor so the
    // estimate follows speed changes immediately (50% speed doubles the time left, 200% halves it).
    if (!active || printDur < k.lastPrintDur) { k.speedWeighted = 0; k.lastPrintDur = 0; }
    if (active) {
      float dt = printDur - k.lastPrintDur;
      if (dt > 0 && dt < 120) k.speedWeighted += dt * k.speedFactor;
      k.lastPrintDur = printDur;
    }
    float avgSpeed = printDur > 1 ? k.speedWeighted / printDur : 1.f;
    if (avgSpeed < 0.1f) avgSpeed = 1.f;
    float curSpeed = k.speedFactor < 0.1f ? 1.f : k.speedFactor;
    s.remainingMin = active && prog > 0.01f ? (int)lroundf(printDur / prog * (1 - prog) * avgSpeed / curSpeed / 60) : -1;
    s.stage = active ? 0 : -1;
  }
  // temperatures + tools
  for (JsonPairConst kv : st) {
    std::string name = kv.key().c_str();
    if (!startsWith(name, "extruder")) continue;
    if (name.size() > 8 && !isdigit((unsigned char)name[8])) continue;   // extruder_stepper ...
    int idx = name == "extruder" ? 0 : atoi(name.c_str() + 8);
    if (idx < 0 || idx > 15) continue;
    if ((int)k.tools.size() <= idx) k.tools.resize(idx + 1);
    KlipperTool& t = k.tools[idx];
    t.name = idx ? "T" + std::to_string(idx) : "T0";
    if (!kv.value()["temperature"].isNull()) t.temp = kv.value()["temperature"].as<float>();
    if (!kv.value()["target"].isNull()) t.target = kv.value()["target"].as<float>();
  }
  if (JsonObjectConst th = st["toolhead"]) {
    std::string ext = str(th["extruder"]);
    if (!ext.empty()) k.activeTool = ext == "extruder" ? 0 : atoi(ext.c_str() + 8);
    std::string homed = str(th["homed_axes"]);
    if (!th["homed_axes"].isNull())
      s.homeFlag = (homed.find('x') != std::string::npos ? 1 : 0) | (homed.find('y') != std::string::npos ? 2 : 0) |
                   (homed.find('z') != std::string::npos ? 4 : 0);
  }
  if (k.activeTool >= 0 && k.activeTool < (int)k.tools.size()) {
    s.nozzle = k.tools[k.activeTool].temp;
    s.nozzleTarget = k.tools[k.activeTool].target;
  }
  if (JsonObjectConst b = st["heater_bed"]) {
    if (!b["temperature"].isNull()) s.bed = b["temperature"];
    if (!b["target"].isNull()) s.bedTarget = b["target"];
  }
  for (JsonPairConst kv : st) {   // chamber: temperature_sensor / heater_generic named *chamber*
    std::string n = kv.key().c_str();
    if ((startsWith(n, "temperature_sensor") || startsWith(n, "heater_generic")) && n.find("chamber") != std::string::npos &&
        !kv.value()["temperature"].isNull())
      s.chamber = kv.value()["temperature"];
    if (n == "heater_generic dryer" && !kv.value()["temperature"].isNull()) k.dryer = true;
  }
  if (JsonObjectConst f = st["fan"])
    if (!f["speed"].isNull()) s.fanPartPct = pct(f["speed"]);
  for (JsonPairConst kv : st) {   // aux / chamber fans by name
    std::string n = kv.key().c_str();
    if (!startsWith(n, "fan_generic ")) continue;
    float sp = kv.value()["speed"] | 0.f;
    if (n.find("aux") != std::string::npos) s.fanAuxPct = pct(sp);
    if (n.find("chamber") != std::string::npos || n.find("exhaust") != std::string::npos) s.fanChamberPct = pct(sp);
  }
  if (JsonObjectConst gm = st["gcode_move"]) {
    if (!gm["speed_factor"].isNull()) {
      float f = gm["speed_factor"];
      k.speedFactor = f;
      s.speedLevel = f < 0.75f ? 1 : f < 1.1f ? 2 : f < 1.4f ? 3 : 4;
    }
    if (!gm["extrude_factor"].isNull()) k.flowFactor = gm["extrude_factor"];
    JsonArrayConst ho = gm["homing_origin"];
    if (ho.size() >= 3) k.zOffset = ho[2];
  }
  if (JsonObjectConst th = st["toolhead"]) {
    JsonArrayConst p = th["position"];
    for (size_t i = 0; i < 4 && i < p.size(); i++) k.pos[i] = p[i];
  }
  if (JsonObjectConst bm = st["bed_mesh"]) {
    k.meshProfile = str(bm["profile_name"]);
    JsonArrayConst pm = bm["probed_matrix"];
    k.mesh.clear();
    for (JsonArrayConst row : pm) {
      std::vector<float> r;
      for (float v : row) r.push_back(v);
      if (!r.empty()) k.mesh.push_back(r);
    }
    JsonArrayConst mn = bm["mesh_min"], mx = bm["mesh_max"];
    if (mn.size() == 2 && mx.size() == 2) {
      k.meshMin[0] = mn[0]; k.meshMin[1] = mn[1]; k.meshMax[0] = mx[0]; k.meshMax[1] = mx[1];
    }
  }
  if (!k.lightObject.empty())
    if (JsonObjectConst l = st[k.lightObject]) {
      JsonArrayConst cd = l["color_data"];
      float v = l["value"] | -1.f;
      if (!cd.isNull() && cd.size()) {
        float sum = 0;
        for (float c : cd[0].as<JsonArrayConst>()) sum += c;
        s.chamberLight = sum > 0.01f ? 1 : 0;
      } else if (v >= 0) {
        s.chamberLight = v > 0.01f ? 1 : 0;
      }
    }
  if (JsonObjectConst ex = st["exclude_object"]) {
    k.excludeObjects.clear();
    for (JsonObjectConst o : ex["objects"].as<JsonArrayConst>()) k.excludeObjects.push_back(str(o["name"]));
    k.excluded.clear();
    for (JsonVariantConst o : ex["excluded_objects"].as<JsonArrayConst>()) k.excluded.push_back(str(o));
    k.currentObject = str(ex["current_object"]);
  }
  if (JsonObjectConst cf = st["configfile"]) {
    JsonObjectConst se = cf["settings"];
    std::string kin = str(se["printer"]["kinematics"]);
    if (!kin.empty()) k.kinematics = kin;
    // macro parameters: params.TEMP|default(220) / params['TEMP'] / params.get("TEMP", 220)
    k.macroParams.clear();
    for (JsonPairConst kv : se) {
      std::string key = kv.key().c_str();
      if (!startsWith(key, "gcode_macro ")) continue;
      std::string name = key.substr(12), g = str(kv.value()["gcode"]);
      if (name.empty() || name[0] == '_') continue;
      std::vector<KlipperInfo::MacroParam> ps;
      auto addP = [&](const std::string& n, const std::string& d) {
        if (n.empty()) return;
        for (auto& x : ps)
          if (KlipperInfo::eqNoCase(x.name, n)) { if (x.def.empty()) x.def = d; return; }
        ps.push_back({n, d});
      };
      for (size_t i = 0; (i = g.find("params", i)) != std::string::npos; i += 6) {
        size_t j = i + 6;
        std::string n, d;
        if (j < g.size() && g[j] == '.') {
          j++;
          if (g.compare(j, 4, "get(") == 0) {   // params.get('X', 1)
            j += 4;
            while (j < g.size() && (g[j] == '\'' || g[j] == '"' || g[j] == ' ')) j++;
            while (j < g.size() && (isalnum((unsigned char)g[j]) || g[j] == '_')) n += g[j++];
            while (j < g.size() && (g[j] == '\'' || g[j] == '"' || g[j] == ' ')) j++;
            if (j < g.size() && g[j] == ',') {
              j++;
              while (j < g.size() && g[j] != ')') d += g[j++];
            }
          } else {
            while (j < g.size() && (isalnum((unsigned char)g[j]) || g[j] == '_')) n += g[j++];
          }
        } else if (j < g.size() && g[j] == '[') {
          j++;
          while (j < g.size() && (g[j] == '\'' || g[j] == '"')) j++;
          while (j < g.size() && (isalnum((unsigned char)g[j]) || g[j] == '_')) n += g[j++];
          while (j < g.size() && g[j] != ']') j++;
          j++;
        } else {
          continue;
        }
        // |default(220) or |default("PLA")|...
        size_t q = j;
        while (q < g.size() && g[q] == ' ') q++;
        bool hasDef = false;
        if (q < g.size() && g[q] == '|') {
          size_t r = q + 1;
          while (r < g.size() && g[r] == ' ') r++;
          if (g.compare(r, 8, "default(") == 0) { q = r + 8; hasDef = true; }
        }
        if (d.empty() && hasDef) {
          int depth = 0;
          while (q < g.size() && (g[q] != ')' || depth)) {
            if (g[q] == '(') depth++;
            if (g[q] == ')') depth--;
            d += g[q++];
          }
        }
        // trim quotes / spaces
        while (!d.empty() && (d.front() == ' ' || d.front() == '\'' || d.front() == '"')) d.erase(0, 1);
        while (!d.empty() && (d.back() == ' ' || d.back() == '\'' || d.back() == '"')) d.pop_back();
        for (auto& c : n) c = toupper((unsigned char)c);
        if (n == "GET" || n == "ITEMS" || n == "KEYS") continue;   // params.items() etc.
        addP(n, d);
      }
      if (ps.size() > 12) ps.resize(12);
      k.macroParams.push_back({name, ps});
    }
    if (JsonObjectConst bm = se["bed_mesh"]) {
      JsonVariantConst pc = bm["probe_count"];
      int x = 3, y = 3;
      if (pc.is<JsonArrayConst>()) { x = pc[0] | 3; y = pc[1] | x; }
      else if (!pc.isNull()) x = y = pc | 3;
      k.meshPoints = x * y;
    }
  }
  if (JsonObjectConst it = st["idle_timeout"]) k.idleState = str(it["state"]);
  mmuApply(st, k);
  if (JsonObjectConst fr = st["firmware_retraction"]) {
    k.fwRetraction = true;
    k.retractLen = fr["retract_length"] | 0.f;
    k.retractSpeed = fr["retract_speed"] | 0.f;
    k.unretractExtra = fr["unretract_extra_length"] | 0.f;
    k.unretractSpeed = fr["unretract_speed"] | 0.f;
  }
  // Fused OS
  if (JsonObjectConst g = st["gcode_macro _FUSED_GUARD"]) {
    k.fused = true;
    k.guardEnabled = g["enabled"] | true;
    k.guardThreshold = g["threshold"] | 0.6f;
    k.guardState = str(g["state"]);
    k.guardScore = g["score"] | 0.f;
    k.guardAlert = str(g["last_alert"]);
    k.guardChecks.clear();
    for (JsonPairConst c : g["checks_cfg"].as<JsonObjectConst>()) {
      FusedCheck fc;
      fc.name = c.key().c_str();
      fc.on = c.value()["on"] | false;
      fc.action = str(c.value()["action"]);
      JsonVariantConst live = g["checks"][c.key().c_str()];
      if (live.is<const char*>()) fc.state = live.as<const char*>();
      else if (!live["state"].isNull()) fc.state = str(live["state"]);
      k.guardChecks.push_back(fc);
    }
  }
  if (JsonObjectConst h = st["gcode_macro _FUSED_HEALTH"]) {
    k.healthScore = h["score"] | -1;
    k.healthAlerts.clear();
    for (JsonVariantConst a : h["alerts"].as<JsonArrayConst>()) {
      if (a.is<const char*>()) k.healthAlerts.push_back(a.as<const char*>());
      else if (!a["msg"].isNull()) k.healthAlerts.push_back(str(a["msg"]));
      else if (!a["text"].isNull()) k.healthAlerts.push_back(str(a["text"]));
    }
  }
  if (JsonObjectConst m = st["gcode_macro _FUSED_MAINT"]) {
    k.maintTasks.clear();
    for (JsonArrayConst r : m["tasks"].as<JsonArrayConst>()) {   // [id, name, fraction, label]
      KlipperInfo::MaintTask t;
      t.id = str(r[0]);
      t.name = str(r[1]);
      t.pct = r[2] | 0.f;
      t.label = str(r[3]);
      k.maintTasks.push_back(t);
    }
    k.maintDue.clear();
    for (JsonVariantConst a : m["due"].as<JsonArrayConst>()) {
      if (a.is<const char*>()) k.maintDue.push_back(a.as<const char*>());
      else if (!a["name"].isNull()) k.maintDue.push_back(str(a["name"]));
    }
  }
  if (JsonObjectConst ln = st["gcode_macro _FUSED_LINK"]) {
    k.linkState = str(ln["state"]);
    k.linkDevices = ln["devices"].as<JsonArrayConst>().size();
    JsonObjectConst pr = ln["pair"];
    k.linkPairTxt = pr.isNull() ? "" : str(pr["txt"]);
    k.linkPairExpires = pr.isNull() ? 0 : (long)(pr["expires"] | 0.0);
    if (k.linkPairTxt.empty()) k.pairUrl.clear();
  }
  if (JsonObjectConst ld = st["gcode_macro _FUSED_LED"]) {
    k.ledBrightness = ld["brightness"] | -1.f;
  }
  if (JsonObjectConst dr = st["gcode_macro _FUSED_DRY"]) {
    k.dryTemp = dr["temp"] | 0;
    k.dryLeftMin = dr["left"] | 0;
  }
  if (JsonObjectConst tl = st["gcode_macro _FUSED_TOOLS"]) {
    for (JsonPairConst sp : tl["spools"].as<JsonObjectConst>()) {
      int i = atoi(sp.key().c_str());
      if (i < 0 || i > 15) continue;
      if ((int)k.tools.size() <= i) k.tools.resize(i + 1);
      k.tools[i].type = str(sp.value()["type"]);
      k.tools[i].color = str(sp.value()["color"]);
    }
  }
  if (JsonObjectConst sv = st["save_variables"]) {
    JsonObjectConst v = sv["variables"];
    if (!v.isNull()) {
      k.plrAvailable = v["plr_active"].is<bool>() ? v["plr_active"].as<bool>() : (v["plr_active"] | 0) != 0;
      k.plrLayer = v["plr_layer"] | -1;
      k.plrZ = v["plr_z"] | NAN;
      k.plrFile = str(v["plr_file"]);
    }
  }
  return true;
}

MrRequest moonrakerGcode(const std::string& script) {
  MrRequest r;
  r.ok = true;
  r.path = "/printer/gcode/script";
  JsonDocument d;
  d["script"] = script;
  r.body = jsonStr(d);
  return r;
}

namespace {
MrRequest no(const char* why) {
  MrRequest r;
  r.ok = false;
  r.why = why;
  return r;
}
MrRequest post(const std::string& path) {
  MrRequest r;
  r.ok = true;
  r.path = path;
  return r;
}

// Bambu-style G-code lines -> Klipper (fans by index, chamber heater, Bambu-only codes).
std::string translateGcode(const std::string& in, const KlipperInfo& k, bool& anyLeft) {
  std::string out;
  size_t pos = 0;
  anyLeft = false;
  while (pos <= in.size()) {
    size_t nl = in.find('\n', pos);
    std::string line = in.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = nl == std::string::npos ? in.size() + 1 : nl + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty()) continue;
    std::string up = line;
    for (char& c : up) c = (char)toupper((unsigned char)c);
    // M106 P1 S255 (Bambu: P1 part, P2 aux, P3 chamber) -> M106 S / SET_FAN_SPEED
    if (startsWith(up, "M106") || startsWith(up, "M107")) {
      int p = 1, sv = startsWith(up, "M107") ? 0 : 255;
      size_t pp = up.find(" P"), sp = up.find(" S");
      if (pp != std::string::npos) p = atoi(up.c_str() + pp + 2);
      if (sp != std::string::npos) sv = atoi(up.c_str() + sp + 2);
      if (p <= 1) {
        out += "M106 S" + std::to_string(sv) + "\n";
      } else {
        const char* want = p == 2 ? "aux" : "chamber";
        std::string fan;
        for (const std::string& f : k.fans)
          if (startsWith(f, "fan_generic ") && (f.find(want) != std::string::npos ||
                                                (p == 3 && f.find("exhaust") != std::string::npos)))
            fan = f.substr(12);
        if (fan.empty()) continue;   // printer has no such fan
        char b[96];
        snprintf(b, sizeof b, "SET_FAN_SPEED FAN=%s SPEED=%.2f\n", fan.c_str(), sv / 255.0);
        out += b;
      }
      anyLeft = true;
      continue;
    }
    if (startsWith(up, "M141")) {   // chamber heater
      size_t sp = up.find(" S");
      int t = sp == std::string::npos ? 0 : atoi(up.c_str() + sp + 2);
      bool hasHeater = has(k.objects, "heater_generic chamber");
      if (!hasHeater) continue;
      out += "SET_HEATER_TEMPERATURE HEATER=chamber TARGET=" + std::to_string(t) + "\n";
      anyLeft = true;
      continue;
    }
    if (startsWith(up, "M960") || startsWith(up, "M1002") || startsWith(up, "M970") || startsWith(up, "M975")) continue;   // Bambu-only
    out += line + "\n";
    anyLeft = true;
  }
  if (!out.empty() && out.back() == '\n') out.pop_back();
  return out;
}
}  // namespace

MrRequest moonrakerTranslate(const std::string& json, const PrinterState& s) {
  const KlipperInfo& k = s.klipper;
  JsonDocument d;
  if (deserializeJson(d, json)) return no("Bad command");
  if (JsonObjectConst sys = d["system"]) {
    std::string c = str(sys["command"]);
    if (c == "ledctrl") {
      bool on = str(sys["led_mode"]) != "off";
      if (k.fused) return moonrakerGcode(on ? "FUSED_LIGHTS_ON" : "FUSED_LIGHTS_OFF");
      if (k.lightObject.empty()) return no("No light configured in Klipper");
      std::string n = k.lightObject.substr(k.lightObject.find(' ') + 1);
      if (startsWith(k.lightObject, "output_pin ")) return moonrakerGcode("SET_PIN PIN=" + n + " VALUE=" + (on ? "1" : "0"));
      return moonrakerGcode("SET_LED LED=" + n + (on ? " WHITE=1" : " WHITE=0") + " RED=" + (on ? "1" : "0") +
                            " GREEN=" + (on ? "1" : "0") + " BLUE=" + (on ? "1" : "0"));
    }
    if (c == "get_access_code") return no("Not on Klipper");
    return no("Not available on Klipper");
  }
  if (!d["pushing"].isNull() || !d["info"].isNull()) {
    MrRequest r;
    r.ok = true;
    r.refreshOnly = true;
    return r;
  }
  JsonObjectConst p = d["print"];
  if (p.isNull()) return no("Not available on Klipper");
  std::string c = str(p["command"]);
  if (c == "pushall") {
    MrRequest r;
    r.ok = true;
    r.refreshOnly = true;
    return r;
  }
  if (c == "pause") return post("/printer/print/pause");
  if (c == "resume") return post("/printer/print/resume");
  if (c == "stop") return post("/printer/print/cancel");
  if (c == "gcode_line") {
    bool any = false;
    std::string g = translateGcode(str(p["param"]), k, any);
    if (!any) return no("This printer has no matching part (fan / heater)");
    return moonrakerGcode(g);
  }
  if (c == "print_speed") {
    int lvl = atoi(str(p["param"]).c_str());
    static const int pctBy[] = {50, 100, 124, 166};
    return moonrakerGcode("M220 S" + std::to_string(pctBy[std::clamp(lvl, 1, 4) - 1]));
  }
  if (c == "project_file") {
    std::string url = str(p["url"]);
    std::string f = startsWith(url, "ftp://") ? url.substr(6) : url;
    while (!f.empty() && f[0] == '/') f.erase(0, 1);
    if (startsWith(f, "gcodes/")) f = f.substr(7);
    MrRequest r = post("/printer/print/start?filename=" + urlEncode(f));
    return r;
  }
  if (c == "skip_objects") {
    // the screens pass indexes into exclude_object.objects
    std::string g;
    for (JsonVariantConst v : p["obj_list"].as<JsonArrayConst>()) {
      int i = v.as<int>();
      if (i >= 0 && i < (int)k.excludeObjects.size()) g += (g.empty() ? "" : "\n") + std::string("EXCLUDE_OBJECT NAME=") + k.excludeObjects[i];
    }
    if (g.empty()) return no("Nothing to exclude");
    return moonrakerGcode(g);
  }
  if (c == "calibration") {
    int opt = p["option"] | 0;
    if (k.fused) {
      std::string g;
      if (opt & 4) g += "FUSED_MESH\n";
      if (opt & 2) g += "FUSED_RESONANCE_TEST\n";
      if (opt & 8) g += "FUSED_MOTOR_NOISE\n";
      if (!g.empty()) g.pop_back();
      if (g.empty()) g = "FUSED_SETUP";
      return moonrakerGcode(g);
    }
    std::string g = "G28";
    if (opt & 4) g += "\nBED_MESH_CALIBRATE";
    if (opt & 2) g += "\nSHAPER_CALIBRATE";
    return moonrakerGcode(g);
  }
  if (c == "clean_print_error") {
    if (k.klippyState == "shutdown" || k.klippyState == "error") return post("/printer/firmware_restart");
    if (k.fused && k.guardState == "alert") return moonrakerGcode("FUSED_GUARD_DISMISS");
    MrRequest r;
    r.ok = true;
    r.refreshOnly = true;
    return r;
  }
  if (startsWith(c, "ams_") || startsWith(c, "extrusion_cali") || c == "xcam_control_set" || c == "print_option")
    return no("This is a Bambu feature (AMS / AI options) - use the Klipper / Fused OS tools");
  return no("Not available on Klipper");
}

std::string moonrakerRel(const std::string& panelPath) {
  std::string r = panelPath;
  while (!r.empty() && r[0] == '/') r.erase(0, 1);
  if (startsWith(r, "gcodes/")) r = r.substr(7);
  return r;
}

std::string moonrakerDirPath(const std::string& dir) {
  std::string d = moonrakerRel(dir);
  while (!d.empty() && d.back() == '/') d.pop_back();
  return "/server/files/directory?path=" + urlEncode("gcodes" + (d.empty() ? "" : "/" + d)) + "&extended=true";
}

bool moonrakerParseDir(const char* json, size_t len, const std::string& dir, FileListing& out) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonObjectConst r = d["result"];
  if (r.isNull()) {
    out.ok = false;
    out.error = str(d["error"]["message"]);
    return false;
  }
  out.ok = true;
  out.dir = dir.empty() ? "/" : dir;
  out.files.clear();
  for (JsonObjectConst x : r["dirs"].as<JsonArrayConst>()) {
    RemoteFile f;
    f.name = str(x["dirname"]);
    if (f.name.empty() || f.name[0] == '.') continue;
    f.isDir = true;
    out.files.push_back(f);
  }
  std::vector<RemoteFile> files;
  for (JsonObjectConst x : r["files"].as<JsonArrayConst>()) {
    RemoteFile f;
    f.name = str(x["filename"]);
    std::string low = f.name;
    for (char& c : low) c = (char)tolower((unsigned char)c);
    auto ends = [&](const char* e) { size_t n = strlen(e); return low.size() > n && low.compare(low.size() - n, n, e) == 0; };
    if (!(ends(".gcode") || ends(".gco") || ends(".g") || ends(".bgcode"))) continue;
    f.size = x["size"] | 0ull;
    double mod = x["modified"] | 0.0;
    f.date = std::to_string((long long)mod);   // epoch seconds; newest first below
    files.push_back(f);
  }
  std::sort(files.begin(), files.end(), [](const RemoteFile& a, const RemoteFile& b) { return atoll(a.date.c_str()) > atoll(b.date.c_str()); });
  std::sort(out.files.begin(), out.files.end(), [](const RemoteFile& a, const RemoteFile& b) { return a.name < b.name; });
  out.files.insert(out.files.end(), files.begin(), files.end());
  return true;
}

std::string moonrakerMetaPath(const std::string& rel) { return "/server/files/metadata?filename=" + urlEncode(rel); }

bool moonrakerParseMeta(const char* json, size_t len, int minW, std::string& thumbUrlPath, int& predictionSec,
                        float& weightG, int& layers, std::string& slicer) {
  JsonDocument d;
  if (deserializeJson(d, json, len)) return false;
  JsonObjectConst r = d["result"];
  if (r.isNull()) return false;
  predictionSec = (int)(r["estimated_time"] | 0.0);
  weightG = r["filament_weight_total"] | 0.f;
  float lh = r["layer_height"] | 0.f, h = r["object_height"] | 0.f, fl = r["first_layer_height"] | lh;
  layers = lh > 0 && h > 0 ? (int)lroundf((h - fl) / lh) + 1 : 0;
  slicer = str(r["slicer"]);
  std::string file = str(r["filename"]);
  std::string folder = file.find('/') == std::string::npos ? "" : file.substr(0, file.find_last_of('/') + 1);
  int best = -1, bestW = 0;
  JsonArrayConst th = r["thumbnails"];
  for (size_t i = 0; i < th.size(); i++) {
    int w = th[i]["width"] | 0;
    bool fits = w >= minW;
    bool better = best < 0 || (fits && (bestW < minW || w < bestW)) || (!fits && bestW < minW && w > bestW);
    if (better) {
      best = (int)i;
      bestW = w;
    }
  }
  thumbUrlPath.clear();
  if (best >= 0) {
    std::string rel = str(th[best]["relative_path"]);
    if (!rel.empty()) thumbUrlPath = "/server/files/gcodes/" + urlEncode(folder + rel);
  }
  return true;
}

std::string moonrakerConsolePath() { return "/server/gcode_store?count=40"; }

bool moonrakerApplyFetch(const std::string& path, const char* body, size_t len, PrinterState& s) {
  KlipperInfo& k = s.klipper;
  if (startsWith(path, "/server/files/config/")) {   // plain text file (Fused pairing link)
    k.pairUrl.assign(body, len);
    while (!k.pairUrl.empty() && (k.pairUrl.back() == '\n' || k.pairUrl.back() == '\r')) k.pairUrl.pop_back();
    return true;
  }
  JsonDocument d;
  if (deserializeJson(d, body, len)) return false;
  JsonVariantConst r = d["result"];
  if (r.isNull()) return false;
  if (startsWith(path, "/server/gcode_store")) {
    bool added = false;
    for (JsonObjectConst g : r["gcode_store"].as<JsonArrayConst>()) {
      double t = g["time"] | 0.0;
      if (t <= k.consoleLast) continue;
      k.consoleLast = t;
      k.console.push_back({t, str(g["type"]) == "command", str(g["message"])});
      added = true;
    }
    if (k.console.size() > 80) k.console.erase(k.console.begin(), k.console.begin() + (k.console.size() - 80));
    if (added) k.consoleVersion++;
    return true;
  }
  if (startsWith(path, "/machine/device_power/devices")) {
    k.power.clear();
    for (JsonObjectConst dv : r["devices"].as<JsonArrayConst>()) k.power.push_back({str(dv["device"]), str(dv["status"]) == "on"});
    k.powerVersion++;
    return true;
  }
  if (startsWith(path, "/printer/objects/query?mcu")) {   // mainboard + toolhead boards
    k.mcus.clear();
    for (JsonPairConst kv : r["status"].as<JsonObjectConst>()) {
      std::string n = kv.key().c_str();
      if (n != "mcu" && !startsWith(n, "mcu ")) continue;
      JsonObjectConst m = kv.value();
      KlipperInfo::McuInfo mi;
      mi.name = n == "mcu" ? "Mainboard" : n.substr(4);
      mi.chip = str(m["mcu_constants"]["MCU"]);
      mi.version = str(m["mcu_version"]);
      JsonObjectConst ls = m["last_stats"];
      mi.freqMhz = (ls["freq"] | 0.f) / 1e6f;
      float avg = ls["mcu_task_avg"] | -1.f, sd = ls["mcu_task_stddev"] | 0.f;
      if (avg >= 0) mi.loadPct = (int)lroundf((avg + 3 * sd) / 0.0025f * 100);   // same load formula Mainsail uses
      if (mi.loadPct > 100) mi.loadPct = 100;
      if (n == "mcu") k.mcus.insert(k.mcus.begin(), mi);
      else k.mcus.push_back(mi);
    }
    k.boardsVersion++;
    return true;
  }
  if (startsWith(path, "/machine/system_info")) {   // the Raspberry Pi / host computer
    JsonObjectConst si = r["system_info"];
    JsonObjectConst cpu = si["cpu_info"];
    k.hostCpu = str(cpu["model"]);
    if (k.hostCpu.empty()) k.hostCpu = str(cpu["cpu_desc"]);
    std::string proc = str(cpu["processor"]);
    if (!proc.empty() && k.hostCpu.find(proc) == std::string::npos) k.hostCpu += (k.hostCpu.empty() ? "" : ", ") + proc;
    k.hostMemMb = (int)((cpu["total_memory"] | 0.0) / 1024);
    k.hostOs = str(si["distribution"]["name"]);
    k.boardsVersion++;
    return true;
  }
  if (startsWith(path, "/server/history/list")) {
    k.history.clear();
    for (JsonObjectConst j : r["jobs"].as<JsonArrayConst>()) {
      KlipperInfo::HistJob h;
      h.file = str(j["filename"]);
      h.status = str(j["status"]);
      h.start = (long)(j["start_time"] | 0.0);
      h.durSec = (int)(j["print_duration"] | 0.0);
      h.filMm = j["filament_used"] | 0.f;
      k.history.push_back(h);
    }
    k.historyVersion++;
    return true;
  }
  if (startsWith(path, "/printer/gcode/help")) {
    k.help.clear();
    for (JsonPairConst kv : r.as<JsonObjectConst>()) k.help.push_back({kv.key().c_str(), str(kv.value())});
    return true;
  }
  if (startsWith(path, "/machine/update/status")) {
    k.updates.clear();
    for (JsonPairConst kv : r["version_info"].as<JsonObjectConst>()) {
      if (!strcmp(kv.key().c_str(), "system")) {
        int n = kv.value()["package_count"] | 0;
        KlipperInfo::Update u;
        u.name = "system";
        u.version = std::to_string(n) + " packages";
        u.available = n > 0;
        k.updates.push_back(u);
        continue;
      }
      KlipperInfo::Update u;
      u.name = kv.key().c_str();
      u.version = str(kv.value()["version"]);
      u.remote = str(kv.value()["remote_version"]);
      u.available = !u.remote.empty() && u.remote != "?" && u.remote != u.version;
      k.updates.push_back(u);
    }
    k.updatesVersion++;
    return true;
  }
  return false;
}

std::string fusedChecksLiteral(const std::vector<FusedCheck>& checks) {
  std::string o = "{";
  for (size_t i = 0; i < checks.size(); i++) {
    o += (i ? ", " : "") + std::string("\"") + checks[i].name + "\": {\"on\": " + (checks[i].on ? "True" : "False") +
         ", \"action\": \"" + (checks[i].action.empty() ? "pause" : checks[i].action) + "\"}";
  }
  return o + "}";
}
