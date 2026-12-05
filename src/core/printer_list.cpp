#include "printer_list.h"

#include <ArduinoJson.h>

#include <cctype>
#include <cstdio>

std::string printersToJson(const std::vector<PrinterEntry>& v, int active) {
  JsonDocument doc;
  doc["active"] = active;
  JsonArray a = doc["printers"].to<JsonArray>();
  for (const PrinterEntry& p : v) {
    JsonObject o = a.add<JsonObject>();
    o["name"] = p.name;
    o["host"] = p.host;
    o["serial"] = p.serial;
    o["code"] = p.code;
    o["model"] = p.model;
    if (!p.camUrl.empty()) o["cam"] = p.camUrl;
    if (!p.kind.empty()) o["kind"] = p.kind;
    if (p.port) o["port"] = p.port;
  }
  std::string s;
  serializeJson(doc, s);
  return s;
}

bool printersFromJson(const std::string& json, std::vector<PrinterEntry>& v, int& active) {
  JsonDocument doc;
  if (json.empty() || deserializeJson(doc, json)) return false;
  v.clear();
  for (JsonObjectConst o : doc["printers"].as<JsonArrayConst>()) {
    if (v.size() >= kMaxPrinters) break;
    v.push_back({o["name"] | "", o["host"] | "", o["serial"] | "", o["code"] | "", o["model"] | "", o["cam"] | "",
                 o["kind"] | "", o["port"] | 0});
  }
  active = doc["active"] | 0;
  if (active < 0 || active >= (int)v.size()) active = 0;
  return true;
}

std::string validatePrinter(const PrinterEntry& p) {
  int a, b, c, d;
  char extra;
  if (sscanf(p.host.c_str(), "%d.%d.%d.%d%c", &a, &b, &c, &d, &extra) != 4 || a < 0 || a > 255 || b < 0 ||
      b > 255 || c < 0 || c > 255 || d < 0 || d > 255)
    return "IP address looks wrong (example 192.168.1.50)";
  if (p.isKlipper()) {   // Moonraker: no serial; the API key (optional) goes in code
    if (p.name.empty()) return "Give the printer a name";
    if (p.port < 0 || p.port > 65535) return "Port looks wrong (Moonraker uses 7125)";
    return "";
  }
  if (p.serial.size() < 8) return "Serial number is too short";
  if (p.code.size() != 8) return "Access code must be 8 characters";
  for (char ch : p.code)
    if (!isalnum((unsigned char)ch)) return "Access code: letters and digits only";
  if (p.name.empty()) return "Give the printer a name";
  return "";
}
