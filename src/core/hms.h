// HMS (Health Management System) codes and pause reasons in plain language,
// with the actions the error screen should offer. Portable, unit-tested.
//
// Code layout "AAAA_BBBB_CCCC_DDDD" (attr = AAAABBBB, code = CCCCDDDD):
//   AA      module: 03 motion controller, 05 main board, 07 AMS, 08 toolhead,
//           0C camera/lidar, 12 AMS lite, 18 AMS HT  (Bambu wiki "intro-hms")
//   AA..BB  for AMS codes: unit (00..03, FF = external spool), part, slot
//   CCCC    severity: 1 fatal, 2 serious, 3 common, 4 info
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum HmsAction : uint8_t {
  ActResume = 1, ActStop = 2, ActLoadFilament = 4, ActColdPull = 8, ActCheckPrinter = 16, ActRetry = 32,
};

struct HmsInfo {
  std::string code;        // "0700_2000_0002_0001"
  int module = 0;
  int severity = 3;        // 1 fatal .. 4 info
  std::string moduleName;  // "AMS", "Toolhead" ...
  std::string title;       // short, plain
  std::string fix;         // what to do
  std::string url;         // Bambu wiki page for this code
  uint8_t actions = 0;
};

HmsInfo decodeHms(const std::string& code);
const char* hmsSeverityName(int severity);

// Why the printer stopped (stg_cur when paused), with guidance.
struct PauseReason {
  bool known = false;
  std::string title, fix;
  uint8_t actions = 0;
};
PauseReason pauseReason(int stage, long printError);
