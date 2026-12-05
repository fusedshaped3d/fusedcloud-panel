// Saved printers (up to 4), stored as JSON. Portable, unit-tested.
#pragma once
#include <string>
#include <vector>

struct PrinterEntry {
  std::string name, host, serial, code, model;
  std::string camUrl;   // optional external camera (MJPEG over HTTP, or a JPEG snapshot URL)
  std::string kind;     // "" = Bambu Lab (MQTT); "klipper" = Klipper / Fused OS via Moonraker
  int port = 0;         // Moonraker port (0 = 7125)
  bool isKlipper() const { return kind == "klipper"; }
  // Fused OS printer paired by access code: serial = printer ID (FX-...), code = display key,
  // port = Fused display port. Found again by ID when its IP changes.
  bool fusedPaired() const { return isKlipper() && serial.rfind("FX-", 0) == 0 && !code.empty(); }
};

constexpr size_t kMaxPrinters = 6;   // Bambu + Klipper mixed

std::string printersToJson(const std::vector<PrinterEntry>& v, int active);
bool printersFromJson(const std::string& json, std::vector<PrinterEntry>& v, int& active);
// Returns "" when valid, otherwise a short reason for the user.
std::string validatePrinter(const PrinterEntry& p);
