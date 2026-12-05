#include "hms.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
// Codes with exact wording from Bambu's wiki; everything else is described
// from its module + severity and links to the wiki page.
struct Known { const char* code; const char* title; const char* fix; uint8_t actions; };
const Known kKnown[] = {
    {"07FF_2000_0002_0001", "External spool ran out of filament", "Load new filament on the spool holder, then resume.",
     ActLoadFilament | ActResume | ActStop},
    {"07FF_2000_0002_0004", "Pull the filament out of the toolhead",
     "Pull the filament from the spool holder out of the toolhead, then resume.", ActResume | ActStop},
    {"0700_4000_0002_0004", "AMS buffer signal is abnormal", "The buffer spring may be stuck. Check the buffer, then resume.",
     ActResume | ActStop},
    {"0300_1200_0002_0001", "Toolhead front cover fell off", "Put the front cover back on the toolhead, then resume.",
     ActResume | ActStop},
    {"0C00_0300_0002_0004", "First layer inspection not supported",
     "First layer inspection is not supported in the current print mode. The print continues without it.", 0},
    {"0500_0400_0001_0002", "Failed to report print state", "Check the printer's network connection.", ActCheckPrinter},
    {"0500_0400_0001_0003", "Print file cannot be read", "The print file content could not be read. Send the print job again.",
     ActRetry},
    {"0500_0400_0001_0006", "Could not restore the previous print",
     "Power-loss recovery failed. Check the plate, then start the print again.", ActRetry},
    {"0500_0300_0002_000C", "Wireless hardware error", "Turn Wi-Fi off and on, or restart the printer.", ActCheckPrinter},
    {"0500_0300_0001_000A", "System state is abnormal", "Restart the printer.", ActCheckPrinter},
    {"0300_1800_0001_0002", "Extrusion force sensor has low sensitivity",
     "The hotend may not be installed correctly. Re-seat the hotend.", ActCheckPrinter},
    {"0300_1800_0001_0003", "Extrusion force sensor not available",
     "The link between the motion controller and the toolhead may be broken. Check the toolhead cable.", ActCheckPrinter},
};

const char* moduleName(int m) {
  switch (m) {
    case 0x03: return "Motion controller";
    case 0x05: return "Main board";
    case 0x07: return "AMS";
    case 0x08: return "Toolhead";
    case 0x0C: return "Camera / lidar";
    case 0x10: return "Bambu Studio";
    case 0x11: return "Bambu Handy";
    case 0x12: return "AMS lite";
    case 0x18: return "AMS HT";
    default: return "Printer";
  }
}

std::string amsWhere(unsigned attr) {
  unsigned unit = (attr >> 16) & 0xFF, slot = (attr >> 8) & 0x0F;
  if (unit == 0xFF) return "External spool";
  char b[40];
  if (unit >= 0x80) snprintf(b, sizeof b, "AMS HT %u", unit - 0x7F);
  else snprintf(b, sizeof b, "AMS %c slot %u", 'A' + (unit & 3), slot + 1);
  return b;
}
}  // namespace

const char* hmsSeverityName(int s) {
  switch (s) {
    case 1: return "Fatal";
    case 2: return "Serious";
    case 3: return "Warning";
    case 4: return "Info";
    default: return "Notice";
  }
}

HmsInfo decodeHms(const std::string& codeIn) {
  HmsInfo h;
  h.code = codeIn;
  for (char& c : h.code) {
    if (c == '-') c = '_';
    if (c >= 'a' && c <= 'f') c = (char)(c - 'a' + 'A');
  }
  unsigned a = 0, b = 0, c = 0, d = 0;
  if (sscanf(h.code.c_str(), "%4X_%4X_%4X_%4X", &a, &b, &c, &d) != 4) {
    h.title = "Printer alert " + codeIn;
    h.fix = "Check the printer screen or Bambu Handy.";
    return h;
  }
  unsigned attr = (a << 16) | b;
  h.module = (int)(a >> 8);
  h.severity = (int)c;
  h.moduleName = moduleName(h.module);
  h.url = "https://wiki.bambulab.com/en/x1/troubleshooting/hmscode/" + h.code;
  for (const Known& k : kKnown)
    if (h.code == k.code) {
      h.title = k.title;
      h.fix = k.fix;
      h.actions = k.actions;
      return h;
    }
  // AMS / AMS lite slot run-out: 07UU_2Sxx_0002_0001 (same pattern as the external spool code)
  bool amsModule = h.module == 0x07 || h.module == 0x12 || h.module == 0x18;
  if (amsModule && ((b >> 12) & 0xF) == 2 && c == 0x0002 && d == 0x0001) {
    h.title = amsWhere(attr) + ": filament ran out";
    h.fix = "Load new filament into that slot (or let AMS backup switch spools), then resume.";
    h.actions = ActLoadFilament | ActResume | ActStop;
    return h;
  }
  h.title = std::string(h.moduleName) + (h.severity <= 2 ? " error" : " notice");
  if (amsModule && ((attr >> 16) & 0xFF) != 0xFF) h.title += " (" + amsWhere(attr) + ")";
  h.fix = h.severity <= 2 ? "Scan the code for Bambu's fix guide for this exact error, fix it, then resume."
                          : "Scan the code for details. The print can usually continue.";
  h.actions = h.severity <= 2 ? (uint8_t)(ActResume | ActStop) : 0;
  return h;
}

PauseReason pauseReason(int stage, long printError) {
  PauseReason r;
  r.known = true;
  r.actions = ActResume | ActStop;
  switch (stage) {
    case 6:
      r.title = "Filament ran out";
      r.fix = "Load new filament (AMS slot or spool holder). The printer purges, then you can resume.";
      r.actions |= ActLoadFilament;
      break;
    case 16: r.title = "Paused by you"; r.fix = "Resume when ready."; break;
    case 17: r.title = "Front cover fell off"; r.fix = "Put the toolhead front cover back, then resume."; break;
    case 20: r.title = "Nozzle temperature fault"; r.fix = "The nozzle could not hold its temperature. Check the hotend and its cable."; break;
    case 21: r.title = "Bed temperature fault"; r.fix = "The bed could not hold its temperature. Check the bed cable."; break;
    case 23: r.title = "Skipped steps detected"; r.fix = "Check for a collision or something blocking the toolhead, then resume."; break;
    case 26: r.title = "AMS lost"; r.fix = "Check the AMS cable and power, then resume."; break;
    case 27: r.title = "Heatbreak fan too slow"; r.fix = "Clean or replace the hotend fan before resuming, or the nozzle may clog."; break;
    case 28: r.title = "Chamber temperature fault"; r.fix = "Check the chamber heater and door, then resume."; break;
    case 30: r.title = "Paused by the print file"; r.fix = "The G-code asked for a pause (for an insert or a colour swap). Resume when done."; break;
    case 32: r.title = "Nozzle covered with filament"; r.fix = "A blob may have formed on the nozzle. Check and clean it before resuming."; r.actions |= ActColdPull; break;
    case 33: r.title = "Filament cutter error"; r.fix = "Check the cutter lever on the toolhead, then resume."; break;
    case 34: r.title = "First layer problem"; r.fix = "The camera saw a bad first layer. Check the plate and the first layer, then resume or stop."; break;
    case 35: r.title = "Nozzle clog"; r.fix = "Extrusion stopped. Heat the nozzle and do a cold pull, or stop and clear the clog."; r.actions |= ActColdPull; break;
    default:
      r.known = false;
      r.title = printError ? "Print error" : "Printer paused";
      r.fix = "Check the printer, then resume or stop.";
  }
  return r;
}
