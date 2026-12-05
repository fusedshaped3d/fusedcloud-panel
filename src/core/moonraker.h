// Klipper printers through Moonraker's HTTP API (the API Mainsail / Fluidd use),
// including Fused OS. Platform independent: the ESP32 / web code does the HTTP,
// this file builds the requests and turns the answers into PrinterState.
//
// The panel's screens send Bambu-style command JSON (Commands); for a Klipper
// printer that JSON is translated here into Moonraker calls, so every common
// action (pause, resume, cancel, temperatures, fans, light, speed, homing,
// G-code, exclude object, start file) works without touching the screens.
#pragma once
#include <string>
#include <vector>

#include "printer_state.h"

struct MrRequest {
  bool ok = false;           // false: not available on Klipper (see why)
  bool post = true;
  std::string path;          // e.g. /printer/print/pause
  std::string body;          // JSON body for POST (empty = none)
  std::string why;           // reason when !ok, for a toast
  bool refreshOnly = false;  // e.g. pushall: just poll again
};

// --- polling
std::string moonrakerListPath();
std::string moonrakerBoardsPath(const KlipperInfo& k);   // "mcu" + "mcu <name>" objects: board chip, firmware, load                              // /printer/objects/list
std::string moonrakerQueryPath(const KlipperInfo& k);         // /printer/objects/query?...
// Apply answers. Return false if the JSON is not a valid Moonraker answer.
bool moonrakerApplyList(const char* json, size_t len, PrinterState& s);
bool moonrakerApplyQuery(const char* json, size_t len, PrinterState& s);
bool moonrakerApplyInfo(const char* json, size_t len, PrinterState& s);       // /printer/info
bool moonrakerApplyWebcams(const char* json, size_t len, PrinterState& s, const std::string& host);  // /server/webcams/list
bool moonrakerApplyPlr(const char* json, size_t len, PrinterState& s);        // save_variables (Fused PLR)

// --- files (gcodes root)
struct FileListing;
struct FileThumb;
struct FileDetails;
// /server/files/directory?path=gcodes/<dir>&extended=true -> folders + printable files, folders first
std::string moonrakerDirPath(const std::string& dir);
bool moonrakerParseDir(const char* json, size_t len, const std::string& dir, FileListing& out);
// /server/files/metadata?filename=<rel> ; picks the smallest thumbnail at least minW wide (largest if none)
std::string moonrakerMetaPath(const std::string& relPath);
bool moonrakerParseMeta(const char* json, size_t len, int minW, std::string& thumbUrlPath, int& predictionSec,
                        float& weightG, int& layers, std::string& slicer);
std::string moonrakerRel(const std::string& panelPath);   // "/sub/a.gcode" -> "sub/a.gcode"

// --- extra answers (fetched on demand / every second for the console)
std::string moonrakerConsolePath();                            // /server/gcode_store?count=40
// Routes an answer by the path it came from (console, help, updates, pairing link text).
bool moonrakerApplyFetch(const std::string& path, const char* body, size_t len, PrinterState& s);
// Python-literal dict for SET_GCODE_VARIABLE of Fused Guard's checks_cfg
std::string fusedChecksLiteral(const std::vector<FusedCheck>& checks);

// --- commands
MrRequest moonrakerTranslate(const std::string& commandJson, const PrinterState& s);
MrRequest moonrakerGcode(const std::string& script);         // POST /printer/gcode/script
std::string urlEncode(const std::string& v);
