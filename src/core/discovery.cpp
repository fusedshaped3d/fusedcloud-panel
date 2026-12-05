#include "discovery.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

namespace {
std::string lower(std::string s) {
  for (char& c : s) c = (char)tolower((unsigned char)c);
  return s;
}
std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  size_t b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
}  // namespace

const char* modelFromCode(const std::string& c) {
  // Community-observed DevModel codes; newer models are added once confirmed.
  if (c == "BL-P001" || c == "3DPrinter-X1-Carbon") return "X1C";
  if (c == "BL-P002" || c == "3DPrinter-X1") return "X1C";
  if (c == "C13") return "X1E";
  if (c == "C11") return "P1P";
  if (c == "C12") return "P1S";
  if (c == "N1") return "A1 mini";
  if (c == "N2S") return "A1";
  if (c == "O1D") return "H2D";
  return "";
}

bool parseBambuNotify(const std::string& packet, DiscoveredPrinter& out) {
  std::istringstream in(packet);
  std::string line;
  bool bambu = false;
  out = DiscoveredPrinter();
  while (std::getline(in, line)) {
    size_t c = line.find(':');
    if (c == std::string::npos) continue;
    std::string k = lower(trim(line.substr(0, c)));
    std::string v = trim(line.substr(c + 1));
    if (k == "location") out.ip = v;
    else if (k == "usn") out.serial = v;
    else if (k == "devmodel.bambu.com") out.modelCode = v, bambu = true;
    else if (k == "devname.bambu.com") out.name = v, bambu = true;
    else if (k == "devconnect.bambu.com") out.connect = v;
    else if (k == "devsignal.bambu.com") out.signal = atoi(v.c_str());
    else if (k == "nt" && v.find("bambulab") != std::string::npos) bambu = true;
  }
  out.model = modelFromCode(out.modelCode);
  return bambu && !out.ip.empty() && !out.serial.empty();
}
