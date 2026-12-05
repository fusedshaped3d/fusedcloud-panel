// Signed Moonraker access for printers paired by access code (Fused OS displays).
#pragma once
#include <cstdint>
#include <string>

struct FusedAuth {
  bool on = false;
  std::string display, printerId;
  uint8_t token[32] = {0};
  long clockOffset = 0;      // server time - our time, learnt from the printer
  bool removed = false;      // printer answered "not_paired": it was removed there
};

// base: "http://host:7131/mr". Returns HTTP status (<= 0 network error), body in out.
int fusedHttp(FusedAuth& a, const std::string& base, const char* method, const std::string& path, const std::string& body,
              std::string& out, int timeoutMs = 4000);
// Find a printer by its permanent ID on the LAN (mDNS _fused._tcp). host/port out.
// Look up "<hostname>.local" (plain Klipper printers whose IP changed). Empty / not found -> false.
bool mdnsResolve(const std::string& hostname, std::string& ip, uint32_t timeoutMs = 2000);
bool fusedFind(const std::string& printerId, std::string& host, int& dport, uint32_t timeoutMs = 2500);
bool fusedAuthFrom(FusedAuth& a, const std::string& printerId, const std::string& tokenB64);
