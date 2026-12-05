// Bambu printers announce themselves on the LAN with SSDP-style NOTIFY
// packets (UDP port 2021). This parses one packet. Portable, unit-tested.
#pragma once
#include <string>

struct DiscoveredPrinter {
  std::string ip, serial, modelCode, model, name, connect;  // connect: "lan" / "cloud"
  int signal = 0;                                           // dBm, 0 if unknown
};

bool parseBambuNotify(const std::string& packet, DiscoveredPrinter& out);
// DevModel code -> panel model name ("" if not known yet; the user picks).
const char* modelFromCode(const std::string& code);
