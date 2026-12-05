// Host-side tests for the portable core. Build & run:
//   g++ -std=c++17 -I<ArduinoJson dir> -I../../src/core test_core.cpp ../../src/core/*.cpp -o t && ./t
#include <cstdio>
#include <cstring>
#include <string>

#include "activity.h"
#include "ams_mapping.h"
#include "ams_info.h"
#include "hms.h"
#include "filament_presets.h"
#include "skip_pick.h"
#include "commands.h"
#include "discovery.h"
#include "ftp_proto.h"
#include "printer_list.h"
#include "terminal.h"
#include "tool_sessions.h"
#include "zip3mf.h"
#include <fstream>
#include <iterator>
#include <zlib.h>
#include "printer_state.h"
#include "profiles.h"

static int fails = 0, checks = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    checks++;                                                          \
    if (!(cond)) { fails++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
  } while (0)

static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

void test_full_then_partial_report() {
  PrinterState st;
  const char* full = R"({"print":{"command":"push_status","gcode_state":"RUNNING",
    "subtask_name":"benchy.3mf","mc_percent":42,"mc_remaining_time":37,"layer_num":120,
    "total_layer_num":300,"nozzle_temper":219.8,"nozzle_target_temper":220,"bed_temper":59.9,
    "bed_target_temper":60,"chamber_temper":31,"spd_lvl":2,"cooling_fan_speed":"15",
    "big_fan1_speed":"0","big_fan2_speed":"8","wifi_signal":"-48dBm","print_error":0,"hms":[],
    "lights_report":[{"node":"chamber_light","mode":"on"}],
    "ams":{"ams":[{"id":"0","humidity":"4","tray":[{"id":"0","tray_type":"PLA","tray_color":"FF6A13FF","remain":80},
      {"id":"2","tray_type":"","tray_color":"","remain":-1}]}]}}})";
  CHECK(st.applyReport(full, strlen(full)));
  CHECK(st.job() == JobState::Running);
  CHECK(st.file == "benchy.3mf");
  CHECK(st.progress == 42 && st.layer == 120 && st.totalLayers == 300);
  CHECK(st.nozzle > 219.7f && st.nozzle < 219.9f);
  CHECK(st.fanPartPct == 100 && st.fanAuxPct == 0 && st.fanChamberPct == 50);
  CHECK(st.chamberLight == 1);
  CHECK(st.ams.size() == 1 && st.ams[0].humidity == 4);
  CHECK(st.ams[0].trays[0].present && st.ams[0].trays[0].type == "PLA" && st.ams[0].trays[0].remainPct == 80);
  CHECK(!st.ams[0].trays[2].present);

  const char* partial = R"({"print":{"command":"push_status","gcode_state":"PAUSE","mc_percent":43,
    "lights_report":[{"node":"chamber_light","mode":"off"}]}})";
  CHECK(st.applyReport(partial, strlen(partial)));
  CHECK(st.job() == JobState::Paused && st.isPrinting());
  CHECK(st.progress == 43);
  CHECK(st.layer == 120 && st.file == "benchy.3mf");  // kept from full report
  CHECK(st.ams.size() == 1);                           // AMS not wiped by partial
  CHECK(st.chamberLight == 0);
  CHECK(st.reports == 2);
}

void test_bad_json() {
  PrinterState st;
  CHECK(!st.applyReport("{not json", 9));
  const char* sys = R"({"system":{"command":"ledctrl","result":"success"}})";
  CHECK(st.applyReport(sys, strlen(sys)));
  CHECK(st.job() == JobState::Unknown);
}

void test_commands() {
  Commands c;
  std::string s = c.pushAll();
  CHECK(has(s, "\"command\":\"pushall\"") && has(s, "\"sequence_id\":\"1\""));
  CHECK(has(c.pause(), "\"command\":\"pause\""));
  CHECK(has(c.speed(9), "\"param\":\"4\""));
  CHECK(has(c.fan(Fan::Chamber, 100), "M106 P3 S255\\n"));
  CHECK(has(c.fan(Fan::Part, 50), "M106 P1 S128\\n"));
  CHECK(has(c.light(false), "\"led_mode\":\"off\""));
  CHECK(has(c.skipObjects({3, 7}), "\"obj_list\":[3,7]"));
  std::string start = c.startFile("/cache/part.3mf", 2, true);
  CHECK(has(start, "\"url\":\"ftp://cache/part.3mf\"") && has(start, "plate_2.gcode") && has(start, "\"use_ams\":true"));
  CHECK(c.lastSeq() == 8);
}

void test_new_fields() {
  PrinterState st;
  const char* r = R"({"print":{"gcode_state":"PAUSE","stg_cur":6,"nozzle_diameter":"0.4","nozzle_type":"hardened_steel",
    "print_error":50348044,"hms":[{"attr":50331904,"code":131073}],
    "ams":{"tray_now":"1","ams":[{"id":"0","humidity":"3","tray":[{"id":"1","tray_type":"PLA","tray_color":"00FF00FF","remain":50}]}]}}})";
  CHECK(st.applyReport(r, strlen(r)));
  CHECK(st.stage == 6 && stageNeedsUser(st.stage));
  CHECK(std::strcmp(stageText(6), "Paused: filament ran out") == 0);
  CHECK(stageText(0) == nullptr && stageText(255) == nullptr);
  CHECK(st.nozzleDiameter == "0.4" && st.nozzleType == "hardened_steel");
  CHECK(st.hasError() && st.hms.size() == 1 && st.hms[0] == "0300_0100_0002_0001");
  CHECK(st.amsTrayNow == 1);
  // partial AMS update for one tray keeps the other trays
  const char* r2 = R"({"print":{"ams":{"ams":[{"id":"0","tray":[{"id":"1","remain":45}]}]}}})";
  CHECK(st.applyReport(r2, strlen(r2)));
  CHECK(st.ams[0].trays[1].present && st.ams[0].trays[1].type == "PLA" && st.ams[0].trays[1].remainPct == 45);
  CHECK(st.ams[0].humidity == 3);
  const char* v = R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.08.02.00"},{"name":"ams/0","sw_ver":"00.00.06.40"}]}})";
  CHECK(st.applyReport(v, strlen(v)));
  CHECK(std::strcmp(st.firmwareVersion("ota"), "01.08.02.00") == 0 && st.firmwareVersion("xx") == nullptr);
  CHECK(st.job() == JobState::Paused);  // info reply must not touch print state
}

void test_motion_commands() {
  Commands c;
  std::string m = c.move('X', 10, 3000);
  CHECK(has(m, "G91\\nG1 X10 F3000") && has(m, "M211 R"));
  CHECK(has(c.move('Z', -0.5f, 600), "G1 Z-0.5 F600"));
  CHECK(has(c.move('Q', 500, 1), "G1 Z100 F60"));  // bad axis -> Z, clamped
  CHECK(has(c.extrude(-10), "G1 E-10 F300"));
  CHECK(has(c.extrude(999), "G1 E50"));
  CHECK(has(c.home(), "\"param\":\"G28\\n\""));
  CHECK(has(c.home("Z"), "G28 Z"));
  std::string load = c.amsLoad(1, 2, 220);
  CHECK(has(load, "\"command\":\"ams_change_filament\"") && has(load, "\"target\":6") && has(load, "\"tar_temp\":220"));
  CHECK(has(c.amsUnload(250), "\"target\":255"));
  CHECK(has(c.chamberTemp(99), "M141 S65"));
}

static void feed(PrinterState& st, const char* j) { st.applyReport(j, strlen(j)); }
static bool hasKind(const Activity& a, EventKind k) {
  for (const Event& e : a.fresh()) if (e.kind == k) return true;
  return false;
}

void test_activity() {
  Activity a; Commands c; PrinterState st;
  uint32_t t = 1000;
  feed(st, R"({"print":{"gcode_state":"IDLE","bed_temper":25,"nozzle_temper":25,"hms":[]}})");
  a.update(st, t, 0, c);                       // primes, no events
  CHECK(a.events().empty());
  feed(st, R"({"print":{"gcode_state":"RUNNING","subtask_name":"bracket","layer_num":1,"total_layer_num":50,"bed_temper":60}})");
  a.update(st, ++t, 1700000000, c);
  CHECK(hasKind(a, EventKind::JobStarted) && a.unread() == 1);
  // pause-at-layer automation
  a.automation().pauseAtLayer = 10;
  for (int i = 0; i < 3600; i++) a.update(st, ++t, 0, c);   // one hour of printing
  CHECK(a.printHours() > 0.99f && a.printHours() < 1.01f);
  feed(st, R"({"print":{"layer_num":10}})");
  auto cmds = a.update(st, ++t, 0, c);
  CHECK(cmds.size() == 1 && has(cmds[0], "\"pause\"") && hasKind(a, EventKind::LayerPause));
  CHECK(a.automation().pauseAtLayer == -1);
  cmds = a.update(st, ++t, 0, c);
  CHECK(cmds.empty());                         // one-shot
  // runout pause
  feed(st, R"({"print":{"gcode_state":"PAUSE","stg_cur":6}})");
  a.update(st, ++t, 0, c);
  CHECK(hasKind(a, EventKind::NeedsUser));
  feed(st, R"({"print":{"gcode_state":"RUNNING","stg_cur":0}})");
  a.update(st, ++t, 0, c);
  CHECK(hasKind(a, EventKind::JobResumed));
  // new HMS alert announced once
  feed(st, R"({"print":{"hms":[{"attr":1,"code":2}]}})");
  a.update(st, ++t, 0, c);
  CHECK(hasKind(a, EventKind::HmsAlert));
  a.update(st, ++t, 0, c);
  CHECK(!hasKind(a, EventKind::HmsAlert));
  // finish with automations
  a.automation().fansOffAfterPrint = true;
  a.automation().lightOffAfterPrint = true;
  a.automation().lightOffDelayMin = 1;
  feed(st, R"({"print":{"gcode_state":"FINISH","hms":[],"bed_temper":58}})");
  cmds = a.update(st, ++t, 1700003700, c);
  CHECK(hasKind(a, EventKind::JobFinished) && cmds.size() == 3);
  CHECK(a.history().size() == 1 && a.history()[0].success && a.history()[0].file == "bracket");
  CHECK(a.history()[0].durationMin >= 60 && a.totalJobs() == 1 && a.okJobs() == 1);
  cmds = a.update(st, t + 61, 0, c);
  t += 61;
  CHECK(cmds.size() == 1 && has(cmds[0], "\"led_mode\":\"off\""));
  feed(st, R"({"print":{"bed_temper":34}})");
  a.update(st, ++t, 0, c);
  CHECK(hasKind(a, EventKind::BedCool));
  a.update(st, ++t, 0, c);
  CHECK(!hasKind(a, EventKind::BedCool));
  CHECK(a.temps().size() > 10);
  // maintenance
  a.maintenance()[0].intervalH = 0.5f;
  a.update(st, ++t, 0, c);
  CHECK(hasKind(a, EventKind::MaintenanceDue) && a.dueCount() >= 1);
  a.markDone(0);
  CHECK(!a.isDue(a.maintenance()[0]));
  // save / load roundtrip
  std::string saved = a.save();
  Activity b;
  CHECK(b.load(saved));
  CHECK(b.totalJobs() == 1 && b.history().size() == 1 && b.history()[0].file == "bracket");
  CHECK(b.printHours() > 0.99f && b.automation().fansOffAfterPrint && b.maintenance()[0].intervalH == 0.5f);
  CHECK(!b.load("garbage"));
  // failed job counts but not ok
  Activity f; PrinterState s2;
  feed(s2, R"({"print":{"gcode_state":"RUNNING","subtask_name":"x"}})");
  f.update(s2, 1, 0, c);
  feed(s2, R"({"print":{"gcode_state":"FAILED"}})");
  f.update(s2, 2, 0, c);
  CHECK(f.totalJobs() == 1 && f.okJobs() == 0);  // a job already running at boot is still recorded
}

void test_terminal() {
  TerminalLog t; Commands c;
  t.sent(c.pushAll(), 1);
  CHECK(t.lines().empty());                       // polling is hidden
  std::string g = c.gcode("G28\nM400");
  t.sent(g, 2);
  CHECK(t.lines().size() == 1 && t.lines()[0].kind == TermKind::Sent && t.lines()[0].text == "G28 | M400");
  std::string seq = std::to_string(c.lastSeq());
  std::string ok = R"({"print":{"command":"gcode_line","sequence_id":")" + seq + R"(","result":"success","param":"G28\nM400\n"}})";
  t.onMessage(ok.c_str(), ok.size(), 3);
  CHECK(t.lines().back().kind == TermKind::Ok && t.lines().back().text == "ok  G28 | M400");
  t.sent(c.light(false), 4);
  std::string bad = R"({"system":{"command":"ledctrl","sequence_id":")" + std::to_string(c.lastSeq()) + R"(","result":"FAILED","reason":"busy"}})";
  t.onMessage(bad.c_str(), bad.size(), 5);
  CHECK(t.lines().back().kind == TermKind::Fail && has(t.lines().back().text, "light chamber_light off") && has(t.lines().back().text, "busy"));
  const char* s1 = R"({"print":{"command":"push_status","gcode_state":"IDLE","stg_cur":255}})";
  const char* s2 = R"({"print":{"command":"push_status","gcode_state":"PREPARE","stg_cur":7}})";
  t.onMessage(s1, strlen(s1), 6);
  size_t n = t.lines().size();
  t.onMessage(s2, strlen(s2), 7);
  CHECK(t.lines().size() == n + 2 && t.lines().back().text == "stage: Heating nozzle");
  CHECK(t.lines()[n].text == "state IDLE -> PREPARE");
  uint32_t v = t.version();
  t.onMessage(s2, strlen(s2), 8);
  CHECK(t.version() == v);                         // no duplicates
  for (int i = 0; i < 200; i++) t.info("x", 9);
  CHECK(t.lines().size() == TerminalLog::kMaxLines);
}

static bool zinflate(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen) {
  z_stream z{};
  if (inflateInit2(&z, -15) != Z_OK) return false;
  z.next_in = (Bytef*)in; z.avail_in = (uInt)inLen; z.next_out = out; z.avail_out = (uInt)outLen;
  int r = inflate(&z, Z_FINISH);
  inflateEnd(&z);
  return r == Z_STREAM_END && z.total_out == outLen;
}

void test_ftp_proto() {
  CHECK(ftpReplyCode("226 Transfer complete") == 226 && ftpIsFinalLine("226 Transfer complete"));
  CHECK(!ftpIsFinalLine("211-Features:") && ftpReplyCode("hello") == 0);
  std::string ip; uint16_t port = 0;
  CHECK(ftpParsePasv("227 Entering Passive Mode (192,168,1,50,195,80).", ip, port) && ip == "192.168.1.50" && port == 50000);
  CHECK(!ftpParsePasv("227 nope", ip, port));
  auto list = ftpParseListing("drwxr-xr-x 1 root root 4096 Nov 23 18:10 cache\r\n"
                              "-rw-r--r-- 1 root root 1048576 Nov 23 18:10 my part v2.3mf\r\n"
                              "-rw-r--r-- 1 root root 20 Nov 20 09:00 notes.txt\r\n"
                              "-rw-r--r-- 1 root root 2048 Jan 02  2025 Benchy.gcode\r\n"
                              "drwxr-xr-x 1 root root 4096 Nov 23 18:10 .hidden\r\n");
  CHECK(list.size() == 5 && list[1].name == "my part v2.3mf" && list[1].size == 1048576 && !list[1].isDir);
  auto pf = ftpPrintableFiles(list);
  CHECK(pf.size() == 3 && pf[0].name == "cache" && pf[1].name == "Benchy.gcode" && pf[2].name == "my part v2.3mf");
  CHECK(ftpJoin("/", "a.3mf") == "/a.3mf" && ftpJoin("/cache", "b.3mf") == "/cache/b.3mf");
  CHECK(fmtSize(1572864) == "1.5 MB" && fmtSize(2048) == "2 KB");
}

void test_zip3mf() {
  std::ifstream f("fixtures/sample.3mf", std::ios::binary);
  std::vector<uint8_t> z((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  CHECK(z.size() > 1000);
  size_t tailLen = z.size() < 4096 ? z.size() : 4096;   // what the panel reads first
  ZipDirInfo info;
  CHECK(zipFindEocd(z.data() + z.size() - tailLen, tailLen, info) && info.count == 8);
  std::vector<ZipEntry> entries;
  CHECK(zipParseCentralDir(z.data() + info.cdOffset, info.cdSize, entries) && entries.size() == 8);
  auto plates = plateNumbers(entries);
  CHECK(plates.size() == 2 && plates[0] == 1 && plates[1] == 2);
  const ZipEntry* t1 = plateThumbnail(entries, 1);
  CHECK(t1 && t1->name == "Metadata/plate_1.png" && t1->method == 8);
  uint32_t off = zipLocalDataOffset(z.data() + t1->localOffset, 64);
  CHECK(off >= 30);
  std::vector<uint8_t> png;
  CHECK(zipDecode(*t1, z.data() + t1->localOffset + off, t1->compSize, png, zinflate));
  CHECK(png.size() == t1->size && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
  const ZipEntry* t2 = plateThumbnail(entries, 2);
  std::vector<uint8_t> png2;
  CHECK(t2 && t2->method == 0 && zipDecode(*t2, z.data() + t2->localOffset + zipLocalDataOffset(z.data() + t2->localOffset, 64), t2->compSize, png2, zinflate));
  const ZipEntry* si = zipFind(entries, "Metadata/slice_info.config");
  std::vector<uint8_t> xml;
  CHECK(si && zipDecode(*si, z.data() + si->localOffset + zipLocalDataOffset(z.data() + si->localOffset, 64), si->compSize, xml, zinflate));
  auto sp = parseSliceInfo(std::string(xml.begin(), xml.end()));
  CHECK(sp.size() == 2 && sp[0].index == 1 && sp[0].predictionSec == 5025 && sp[0].weightG > 38.4f);
  CHECK(sp[0].filaments.size() == 2 && sp[0].filaments[1].type == "PETG" && sp[0].filaments[1].color == "#F97316");
  CHECK(sp[0].objects.size() == 2 && sp[0].objects[1].id == 155 && sp[0].objects[1].name == "Bracket right");
  CHECK(sp[0].printerModelId == "C12" && sp[1].predictionSec == 900);
}

void test_discovery() {
  const char* pkt = "NOTIFY * HTTP/1.1\r\nHOST: 239.255.255.250:1990\r\nServer: UPnP/1.0\r\nLocation: 192.168.1.50\r\n"
                    "NT: urn:bambulab-com:device:3dprinter:1\r\nUSN: 01P00A123456789\r\nCache-Control: max-age=1800\r\n"
                    "DevModel.bambu.com: C12\r\nDevName.bambu.com: Workshop P1S\r\nDevSignal.bambu.com: -45\r\n"
                    "DevConnect.bambu.com: lan\r\nDevBind.bambu.com: free\r\n\r\n";
  DiscoveredPrinter d;
  CHECK(parseBambuNotify(pkt, d));
  CHECK(d.ip == "192.168.1.50" && d.serial == "01P00A123456789" && d.model == "P1S" && d.name == "Workshop P1S");
  CHECK(d.signal == -45 && d.connect == "lan");
  CHECK(!parseBambuNotify("NOTIFY * HTTP/1.1\r\nLocation: 10.0.0.2\r\nNT: upnp:rootdevice\r\n", d));
  CHECK(std::string(modelFromCode("N2S")) == "A1" && std::string(modelFromCode("ZZZ")).empty());
}

void test_printer_list() {
  std::vector<PrinterEntry> v = {{"P1S", "192.168.1.50", "01P00A123456789", "12345678", "P1S"},
                                 {"A1", "192.168.1.51", "03919A00000001", "abcd1234", "A1"}};
  std::string j = printersToJson(v, 1);
  std::vector<PrinterEntry> w; int act = -1;
  CHECK(printersFromJson(j, w, act) && w.size() == 2 && act == 1 && w[1].code == "abcd1234");
  CHECK(validatePrinter(v[0]).empty());
  PrinterEntry bad = v[0]; bad.host = "192.168.1";
  CHECK(!validatePrinter(bad).empty());
  bad = v[0]; bad.code = "123";
  CHECK(validatePrinter(bad) == "Access code must be 8 characters");
  CHECK(!printersFromJson("x", w, act));
}

void test_tool_sessions() {
  Commands c; PrinterState s;
  feed(s, R"({"print":{"gcode_state":"IDLE","bed_temper":25,"bed_target_temper":0,"chamber_temper":24}})");
  DryerSession d;
  d.start(55, 60, 1000, true);
  ToolTick t = d.update(s, 1001, c);
  CHECK(t.cmds.size() == 2 && has(t.cmds[0], "M140 S55") && has(t.cmds[1], "M106 P3 S77"));
  CHECK(d.remainingMin(1000 + 30 * 60) == 30);
  t = d.update(s, 1000 + 301, c);          // bed target lost -> keep-alive
  CHECK(t.cmds.size() == 1 && has(t.cmds[0], "M140 S55"));
  feed(s, R"({"print":{"bed_target_temper":55}})");
  t = d.update(s, 1000 + 700, c);
  CHECK(t.cmds.empty());
  t = d.update(s, 1000 + 3601, c);
  CHECK(t.finished && has(t.cmds[0], "M140 S0") && !d.active() && !t.message.empty());
  d.start(500, 99999, 0, false);
  CHECK(d.targetC() == 100 && d.totalMin() == 720);
  d.update(s, 1, c);
  feed(s, R"({"print":{"gcode_state":"RUNNING"}})");
  t = d.update(s, 2, c);
  CHECK(t.finished && has(t.message, "print started"));
  feed(s, R"({"print":{"gcode_state":"IDLE"}})");

  HeatSoakSession h;
  h.start(45, 100, 0);
  t = h.update(s, 1, c);
  CHECK(t.cmds.size() == 3 && has(t.cmds[0], "M140 S100"));
  t = h.update(s, 60, c);
  CHECK(t.cmds.empty() && h.active());
  feed(s, R"({"print":{"chamber_temper":45.2}})");
  t = h.update(s, 900, c);
  CHECK(t.finished && t.cmds.empty() && has(t.message, "45"));   // bed stays hot
  h.start(60, 100, 0);
  h.update(s, 1, c);
  feed(s, R"({"print":{"chamber_temper":40}})");
  t = h.update(s, 90 * 60 + 1, c);
  CHECK(t.finished && has(t.cmds[0], "M140 S0") && has(t.message, "timed out"));

  std::string cal = c.calibration(false, true, true, false);
  CHECK(has(cal, "\"command\":\"calibration\"") && has(cal, "\"option\":6"));
  std::string st = c.startFileEx("/cache/a.3mf", 2, true, false, true, true, false);
  CHECK(has(st, "plate_2.gcode") && has(st, "\"bed_levelling\":false") && has(st, "\"flow_cali\":true") && has(st, "\"timelapse\":true"));
}

void test_profiles() {
  CHECK(profileFor("p1s").chamberFan);
  CHECK(!profileFor("A1").chamberFan && profileFor("A1").openFrame);
  CHECK(profileFor("H2D").nozzles == 2 && profileFor("H2D").camera == CameraKind::Rtsps);
  CHECK(profileFor("X1 Carbon").camera == CameraKind::Rtsps);
  CHECK(std::strcmp(profileFor("Z9000").model, "Unknown") == 0);
  CHECK(std::strcmp(guessModelFromSerial("01P00A123456789"), "P1S") == 0);
  CHECK(guessModelFromSerial("ZZZ") == nullptr);
  CHECK(fanLevelToPct(15) == 100 && fanLevelToPct(0) == 0 && fanLevelToPct(9) == 60);
}

void test_ams_mapping() {
  PrinterState st;
  const char* r = R"({"print":{"ams":{"tray_now":"255","ams":[
    {"id":"0","humidity":"4","tray":[
      {"id":"0","tray_type":"PLA","tray_color":"FFFFFFFF","remain":80},
      {"id":"1","tray_type":"PLA","tray_color":"000000FF","remain":40},
      {"id":"2","tray_type":"PETG","tray_color":"FF0000FF"},
      {"id":"3","tray_type":""}]},
    {"id":"1","tray":[{"id":"0","tray_type":"TPU","tray_color":"00FF00FF"}]}]},
    "vt_tray":{"id":"254","tray_type":"PLA","tray_color":"F0F0F0FF"}}})";
  CHECK(st.applyReport(r, strlen(r)));
  CHECK(st.external.present && st.external.type == "PLA");
  auto c = amsCandidates(st);
  CHECK(c.size() == 9);  // 2 units x 4 + external
  CHECK(c[0].label == "A1" && c[5].label == "B2" && c.back().label == "Ext");
  CHECK(filamentTypesMatch("PLA Basic", "PLA") && filamentTypesMatch("pla", "PLA"));
  CHECK(!filamentTypesMatch("PETG", "PLA") && filamentTypesMatch("PLA-CF", "PLA"));
  CHECK(colorDistance("#FFFFFF", "FFFFFFFF") == 0 && colorDistance("#000000", "FFFFFF") == 442);
  CHECK(colorDistance("zz", "FFFFFF") == -1);

  std::vector<SliceFilament> f(3);
  f[0].id = 1; f[0].type = "PLA"; f[0].color = "#111111"; f[0].usedG = 5;   // black-ish -> A2
  f[1].id = 3; f[1].type = "PLA"; f[1].color = "#FEFEFE"; f[1].usedG = 30;  // white -> A1 (heaviest first)
  f[2].id = 4; f[2].type = "PETG"; f[2].color = "#FF0000"; f[2].usedG = 2;  // -> A3
  auto m = autoMapAms(f, c);
  CHECK(m[0] == (SlotRef{0, 1}) && m[1] == (SlotRef{0, 0}) && m[2] == (SlotRef{0, 2}));
  CHECK(checkMapping(f[0], m[0], c) == MapIssue::None);
  CHECK(checkMapping(f[0], SlotRef{0, 2}, c) == MapIssue::TypeMismatch);
  CHECK(checkMapping(f[0], SlotRef{0, 3}, c) == MapIssue::EmptySlot);
  CHECK(checkMapping(f[1], SlotRef{0, 1}, c) == MapIssue::ColorDiffers);
  CHECK(checkMapping(f[1], SlotRef{}, c) == MapIssue::Unmapped);

  // ABS has no source -> must be picked by hand
  std::vector<SliceFilament> g(1);
  g[0].id = 1; g[0].type = "ABS"; g[0].color = "#FFFFFF";
  CHECK(autoMapAms(g, c)[0].none());

  // Wire format: index = filament id - 1, unused ids -1 / {255,255}
  WireMapping w = toWireMapping(f, m);
  CHECK(w.legacy.size() == 4);
  CHECK(w.legacy[0] == 1 && w.legacy[1] == -1 && w.legacy[2] == 0 && w.legacy[3] == 2);
  CHECK(w.v2[1] == (SlotRef{255, 255}) && w.v2[3] == (SlotRef{0, 2}));
  std::vector<SlotRef> mx = {SlotRef{255, 0}, SlotRef{1, 0}, SlotRef{}};
  WireMapping w2 = toWireMapping(f, mx);
  CHECK(w2.legacy[0] == 254 && w2.legacy[2] == 4 && w2.legacy[3] == -1);

  Commands cmd;
  std::string j = cmd.startFileMapped("/cache/a.3mf", 2, true, true, false, false, false, w);
  CHECK(has(j, "\"ams_mapping\":[1,-1,0,2]"));
  CHECK(has(j, "\"ams_mapping2\":[{\"ams_id\":0,\"slot_id\":1},{\"ams_id\":255,\"slot_id\":255}"));
  CHECK(has(j, "\"use_ams\":true") && has(j, "plate_2.gcode"));
  std::string j2 = cmd.startFileMapped("/cache/a.3mf", 1, false, true, false, false, false, w);
  CHECK(has(j2, "\"use_ams\":false") && has(j2, "\"ams_mapping\":[]") && !has(j2, "ams_mapping2"));

  // No AMS: single filament goes to the external spool
  PrinterState bare;
  auto c2 = amsCandidates(bare);
  CHECK(c2.size() == 1);
  CHECK(autoMapAms(g, c2)[0].external());
  CHECK(checkMapping(g[0], SlotRef{255, 0}, c2) == MapIssue::None);

  // AMS HT (single slot, id 128)
  PrinterState ht;
  const char* r2 = R"({"print":{"ams":{"ams":[{"id":"128","tray":[{"id":"0","tray_type":"PA-CF","tray_color":"222222FF"}]}]}}})";
  CHECK(ht.applyReport(r2, strlen(r2)));
  auto c3 = amsCandidates(ht);
  CHECK(c3.size() == 2 && c3[0].label == "HT1");
  std::vector<SliceFilament> h(1);
  h[0].id = 1; h[0].type = "PA"; h[0].color = "#222222";
  auto mh = autoMapAms(h, c3);
  CHECK(mh[0] == (SlotRef{128, 0}));
  CHECK(toWireMapping(h, mh).legacy[0] == 128);
}

void test_hms_and_ams_kinds() {
  HmsInfo a = decodeHms("0700_2000_0002_0001");
  CHECK(a.module == 7 && a.severity == 2 && a.title == "AMS A slot 1: filament ran out");
  CHECK((a.actions & ActLoadFilament) && (a.actions & ActResume));
  CHECK(decodeHms("0701_2300_0002_0001").title == "AMS B slot 4: filament ran out");
  CHECK(decodeHms("07FF_2000_0002_0001").title == "External spool ran out of filament");
  CHECK(decodeHms("0300-1200-0002-0001").title == "Toolhead front cover fell off");
  HmsInfo g = decodeHms("0C00_0100_0003_0009");
  CHECK(g.moduleName == "Camera / lidar" && g.severity == 3 && g.actions == 0);
  CHECK(decodeHms("1800_0000_0001_0001").moduleName == "AMS HT");
  CHECK(decodeHms("garbage").title.find("garbage") != std::string::npos);
  CHECK(a.url.find("0700_2000_0002_0001") != std::string::npos);
  CHECK(pauseReason(6, 0).title == "Filament ran out" && (pauseReason(6, 0).actions & ActLoadFilament));
  CHECK(pauseReason(35, 0).actions & ActColdPull);
  CHECK(!pauseReason(99, 0).known);

  CHECK(amsKindFromModule("n3f/1", "") == AmsKind::Ams2Pro);
  CHECK(amsKindFromModule("x/0", "AMS HT") == AmsKind::AmsHt);
  CHECK(amsKindFromModule("ams_f1/0", "") == AmsKind::AmsLite);
  CHECK(amsKindFromModule("ams/0", "") == AmsKind::Ams);
  CHECK(amsKindFromInfo(0x1003) == AmsKind::Ams2Pro && amsKindFromInfo(0x2004) == AmsKind::AmsHt);
  PrinterState s;
  const char* r = R"({"print":{"ams":{"ams":[{"id":"0","tray":[]},{"id":"1","temp":"30","tray":[]},{"id":"128","tray":[]}]}}})";
  CHECK(s.applyReport(r, strlen(r)));
  detectAmsKinds(s, "P1S");
  CHECK(s.ams[0].kind == AmsKind::Ams && s.ams[1].kind == AmsKind::Ams2Pro && s.ams[2].kind == AmsKind::AmsHt);
  CHECK(amsUnitName(s, 1) == "B" && amsUnitName(s, 2) == "HT1");
  PrinterState lite;
  const char* r2 = R"({"print":{"ams":{"ams":[{"id":"0","tray":[]}]}}})";
  lite.applyReport(r2, strlen(r2));
  detectAmsKinds(lite, "A1");
  CHECK(lite.ams[0].kind == AmsKind::AmsLite);
  const char* v = R"({"info":{"command":"get_version","module":[{"name":"n3f/0","product_name":"AMS 2 PRO"}]}})";
  lite.applyReport(v, strlen(v));
  detectAmsKinds(lite, "A1");
  CHECK(lite.ams[0].kind == AmsKind::Ams2Pro);   // module report beats the model guess
  AmsSnapshot before = amsSnapshot(lite), after = amsSnapshot(s);
  auto ch = diffAms(before, after, s);
  CHECK(ch.size() == 2 && ch[0].connected && ch[0].text == "AMS 2 Pro connected as AMS B");
  CHECK(ch[1].text == "AMS HT connected as HT1");
  CHECK(diffAms(after, before, lite).size() == 2 && !diffAms(after, before, lite)[0].connected);

  // filament change tracker: heat -> unload old -> feed -> purge -> done
  FilamentChange fc;
  PrinterState p;
  const char* p0 = R"({"print":{"nozzle_temper":30,"nozzle_target_temper":220,"stg_cur":24,"ams":{"tray_now":"0"}}})";
  p.applyReport(p0, strlen(p0));
  fc.start(2, 220, 0, 100);
  CHECK(fc.update(p, 101) == FilStep::Heating);
  const char* p1 = R"({"print":{"nozzle_temper":219,"ams":{"tray_now":"0"}}})";
  p.applyReport(p1, strlen(p1));
  CHECK(fc.update(p, 110) == FilStep::Retracting);
  const char* p2 = R"({"print":{"ams":{"tray_now":"255"}}})";
  p.applyReport(p2, strlen(p2));
  CHECK(fc.update(p, 120) == FilStep::Feeding);
  const char* p3 = R"({"print":{"ams":{"tray_now":"2"}}})";
  p.applyReport(p3, strlen(p3));
  CHECK(fc.update(p, 130) == FilStep::Purging);
  const char* p4 = R"({"print":{"stg_cur":255}})";
  p.applyReport(p4, strlen(p4));
  CHECK(fc.update(p, 140) == FilStep::Done);
  // nothing loaded: must still heat first, not jump to feeding
  FilamentChange f3;
  PrinterState cold;
  const char* c0 = R"({"print":{"nozzle_temper":50,"stg_cur":24,"ams":{"tray_now":"255"}}})";
  cold.applyReport(c0, strlen(c0));
  f3.start(5, 250, 255, 0);
  CHECK(f3.update(cold, 1) == FilStep::Heating);
  const char* c1 = R"({"print":{"nozzle_temper":246}})";
  cold.applyReport(c1, strlen(c1));
  CHECK(f3.update(cold, 9) == FilStep::Feeding);
  FilamentChange f2;
  f2.start(1, 220, 0, 0);
  f2.update(p, 1);
  const char* p5 = R"({"print":{"hms":[{"attr":117448704,"code":131073}]}})";
  p.applyReport(p5, strlen(p5));
  CHECK(f2.update(p, 2) == FilStep::Failed);   // a new HMS during the change
}

void test_filament_edit_commands() {
  Commands c;
  const FilamentPreset* p = presetFor("PETG");
  CHECK(p && std::string(p->infoIdx) == "GFG99");
  std::string j = c.amsFilamentSetting(1, 2, p->infoIdx, p->type, "#3B82F6", p->minC, p->maxC);
  CHECK(has(j, "\"command\":\"ams_filament_setting\"") && has(j, "\"ams_id\":1") && has(j, "\"slot_id\":2") && has(j, "\"tray_id\":6"));
  CHECK(has(j, "\"tray_color\":\"3B82F6FF\"") && has(j, "\"tray_type\":\"PETG\"") && has(j, "\"nozzle_temp_max\":270"));
  std::string e = c.amsFilamentSetting(255, 254, "GFL99", "PLA", "FFFFFF", 190, 230);
  CHECK(has(e, "\"ams_id\":255") && has(e, "\"tray_id\":254") && has(e, "\"slot_id\":0"));
  std::string d = c.amsDrying(131, true, 55, 8, "PLA", true);
  CHECK(has(d, "\"command\":\"ams_filament_drying\"") && has(d, "\"ams_id\":131") && has(d, "\"mode\":1") &&
        has(d, "\"temp\":55") && has(d, "\"duration\":8") && has(d, "\"rotate_tray\":true"));
  CHECK(has(c.amsDrying(1, true, 30, 50, "", false), "\"temp\":45") && has(c.amsDrying(1, true, 30, 50, "", false), "\"duration\":24"));
  std::string off = c.amsDrying(1, false, 55, 8, "PLA", true);
  CHECK(has(off, "\"mode\":0") && has(off, "\"duration\":0") && has(off, "\"temp\":0"));
  CHECK(has(c.extrusionCaliSel(1, 2, 6, 3), "\"cali_idx\":3") && has(c.extrusionCaliSel(255, 0, 254, -1), "\"tray_id\":254"));
  CHECK(has(c.extrusionCaliGet("0.4"), "\"nozzle_diameter\":\"0.4\""));
  CHECK(has(c.extrusionCaliSet(6, 0.0234f), "\"k_value\":0.023") && has(c.extrusionCaliSet(6, 0.02f), "\"slot_id\":2"));
  CHECK(amsDryingPreset("PLA", 65).tempC == 55 && amsDryingPreset("PA-CF", 65).tempC == 65 && amsDryingPreset("PA-CF", 85).tempC == 80);
  PrinterState ks;
  const char* kr = R"({"print":{"command":"extrusion_cali_get","filaments":[{"cali_idx":2,"filament_id":"GFA00","k_value":"0.020","name":"Bambu PLA"}]}})";
  CHECK(ks.applyReport(kr, strlen(kr)) && ks.kProfiles.size() == 1 && ks.kProfiles[0].caliIdx == 2 && ks.kProfiles[0].k > 0.019f);
  const char* tr = R"({"print":{"ams":{"ams":[{"id":"0","dry_time":"715827","tray":[{"id":"1","tray_type":"PLA","k":0.022,"cali_idx":2,"tray_info_idx":"GFA00"}]}]}}})";
  CHECK(ks.applyReport(tr, strlen(tr)) && ks.ams[0].trays[1].caliIdx == 2 && ks.ams[0].trays[1].k > 0.021f);
  CHECK(ks.ams[0].dryRemainMin == 0 && ks.ams[0].trays[1].infoIdx == "GFA00");
  CHECK(has(c.amsReadRfid(0, 3), "\"command\":\"ams_get_rfid\"") && has(c.amsReadRfid(0, 3), "\"slot_id\":3"));
  CHECK(presetFor("Unobtainium") == nullptr && filamentSwatches().size() >= 16);
  CHECK(has(c.amsLoadTarget(128, 260), "\"target\":128") && has(c.amsLoadTarget(254, 220), "\"target\":254"));
  CHECK(has(c.amsLoadTarget(40, 220), "\"target\":0"));   // invalid -> slot A1, never garbage
}

void test_skip_objects() {
  // synthetic 100x80 pick image: object 101 (left box), 155 (right box), a 3-pixel speck of 999
  const int W = 100, H = 80;
  std::vector<uint8_t> img(W * H * 4, 0);
  auto fill = [&](int id, int x1, int y1, int x2, int y2, bool swap) {
    uint8_t r, g, b;
    pickColorFor(id, r, g, b);
    if (swap) std::swap(r, b);
    for (int y = y1; y <= y2; y++)
      for (int x = x1; x <= x2; x++) {
        uint8_t* q = &img[(y * W + x) * 4];
        q[0] = r; q[1] = g; q[2] = b; q[3] = 255;
      }
  };
  fill(101, 10, 10, 29, 49, false);
  fill(155, 60, 20, 89, 39, false);
  fill(999, 50, 70, 52, 70, false);
  PickMap m;
  CHECK(analysePick(img.data(), W, H, {101, 155}, m));
  CHECK(m.objects.size() == 2 && m.objects[0].id == 101 && m.objects[1].id == 155 && !m.swapped);
  CHECK(m.objects[0].cx == 19 && m.objects[0].cy == 29 && m.objects[0].pixels == 20 * 40);
  CHECK(m.objectAt(15, 15) == 101 && m.objectAt(75, 30) == 155 && m.objectAt(45, 70) == 0);
  CHECK(m.objectAt(31, 30) == 101);   // a tap just outside the edge still hits
  // other byte order is detected from the known ids
  std::fill(img.begin(), img.end(), 0);
  fill(300, 5, 5, 20, 20, true);
  fill(70000, 40, 40, 60, 60, true);
  PickMap m2;
  CHECK(analysePick(img.data(), W, H, {300, 70000}, m2) && m2.swapped && m2.objects.size() == 2);
  CHECK(m2.objectAt(50, 50) == 70000);
  // report + command
  PrinterState s;
  const char* r = R"({"print":{"gcode_state":"RUNNING","s_obj":[155,190]}})";
  CHECK(s.applyReport(r, strlen(r)) && s.skippedObjects.size() == 2 && s.skippedObjects[1] == 190);
  Commands c;
  CHECK(has(c.skipObjects({101, 155}), "\"command\":\"skip_objects\"") && has(c.skipObjects({101, 155}), "\"obj_list\":[101,155]"));
}


#include "camera_proto.h"
static void test_camera() {
  std::vector<uint8_t> login = bambuCameraLogin("12345678");
  CHECK(login.size() == 80);
  CHECK(login[0] == 0x40 && login[5] == 0x30 && login[16] == 'b' && login[19] == 'p' && login[20] == 0);
  CHECK(login[48] == '1' && login[55] == '8' && login[56] == 0);
  // two frames, split across odd chunk sizes, plus a corrupt one
  std::vector<uint8_t> j1 = {0xFF, 0xD8, 1, 2, 3, 0xFF, 0xD9}, j2 = {0xFF, 0xD8, 9, 9, 9, 9, 0xFF, 0xD9};
  auto frame = [](const std::vector<uint8_t>& j) {
    std::vector<uint8_t> f(16, 0);
    f[0] = (uint8_t)j.size();
    f.insert(f.end(), j.begin(), j.end());
    return f;
  };
  std::vector<uint8_t> stream = frame(j1), f2 = frame(j2), bad = frame({1, 2, 3, 4});
  stream.insert(stream.end(), bad.begin(), bad.end());
  stream.insert(stream.end(), f2.begin(), f2.end());
  BambuFrameReader r;
  std::vector<uint8_t> out;
  int got = 0;
  std::vector<uint8_t> last;
  for (size_t i = 0; i < stream.size(); i += 5)
    if (r.feed(stream.data() + i, std::min<size_t>(5, stream.size() - i), out)) { got++; last = out; }
  CHECK(got == 2 && last == j2 && r.badFrames() == 1);
  // MJPEG multipart
  std::string mp = "--frame\r\nContent-Type: image/jpeg\r\n\r\n";
  std::vector<uint8_t> m(mp.begin(), mp.end());
  m.insert(m.end(), j1.begin(), j1.end());
  m.insert(m.end(), mp.begin(), mp.end());
  m.insert(m.end(), j2.begin(), j2.end());
  JpegSplitter sp;
  got = 0;
  for (size_t i = 0; i < m.size(); i += 3)
    if (sp.feed(m.data() + i, std::min<size_t>(3, m.size() - i), out)) { got++; last = out; }
  CHECK(got == 2 && last == j2);
  CamUrl u = parseCamUrl("http://192.168.1.80:81/stream");
  CHECK(u.ok && u.host == "192.168.1.80" && u.port == 81 && u.path == "/stream");
  CHECK(!parseCamUrl("rtsp://x/y").ok && parseCamUrl("cam.local").ok && parseCamUrl("cam.local").path == "/");
  const uint8_t sof[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 4, 0, 0, 0xFF, 0xC0, 0, 11, 8, 0x02, 0xD0, 0x05, 0x00, 3, 0, 0};
  int w = 0, h = 0;
  CHECK(jpegSize(sof, sizeof sof, w, h) && w == 1280 && h == 720);
}

#include "moonraker.h"
#include "file_service.h"
static void test_moonraker() {
  PrinterState s;
  const char* list = R"({"result":{"objects":["webhooks","print_stats","extruder","extruder1","heater_bed","fan","fan_generic aux_fan","fan_generic chamber_fan","neopixel case_light","heater_generic dryer","temperature_sensor chamber","exclude_object","gcode_macro PRINT_START","gcode_macro _FUSED_GUARD","gcode_macro _FUSED_HEALTH","gcode_macro _FUSED_DRY","gcode_macro FUSED_SELFTEST","save_variables","toolhead"]}})";
  CHECK(moonrakerApplyList(list, strlen(list), s));
  CHECK(s.klipper.isKlipper && s.klipper.fused && s.klipper.dryer && s.klipper.lightObject == "neopixel case_light");
  CHECK(s.klipper.macros.size() == 2 && s.klipper.macros[0] == "FUSED_SELFTEST");
  std::string q = moonrakerQueryPath(s.klipper);
  CHECK(q.find("gcode_macro%20_FUSED_GUARD") != std::string::npos && q.find("extruder1") != std::string::npos &&
        q.find("neopixel%20case_light") != std::string::npos && q.find("configfile=settings") != std::string::npos);
  const char* st = R"({"result":{"status":{"webhooks":{"state":"ready","state_message":"Printer is ready"},
    "print_stats":{"state":"printing","filename":"benchy.gcode","print_duration":600,"info":{"current_layer":12,"total_layer":120}},
    "display_status":{"progress":0.25,"message":"Layer 12"},
    "extruder":{"temperature":214.6,"target":215},"extruder1":{"temperature":150,"target":150},
    "heater_bed":{"temperature":60.2,"target":60},"fan":{"speed":0.5},"fan_generic aux_fan":{"speed":1.0},
    "temperature_sensor chamber":{"temperature":38.0},"toolhead":{"homed_axes":"xyz","extruder":"extruder"},
    "gcode_move":{"speed_factor":1.0},"neopixel case_light":{"color_data":[[1,1,1,0]]},
    "exclude_object":{"objects":[{"name":"part_1"},{"name":"part_2"}],"excluded_objects":["part_2"],"current_object":"part_1"},
    "configfile":{"settings":{"printer":{"kinematics":"corexy"}}},
    "gcode_macro _FUSED_GUARD":{"state":"alert","score":0.82,"last_alert":"spaghetti","checks":{"spaghetti":"alert"},
       "checks_cfg":{"spaghetti":{"on":true,"action":"pause"},"door":{"on":false,"action":"notify"}}},
    "gcode_macro _FUSED_HEALTH":{"score":87,"alerts":["Part fan slower than learned"]},
    "gcode_macro _FUSED_DRY":{"temp":55,"left":120},
    "save_variables":{"variables":{"plr_active":true,"plr_layer":40,"plr_z":8.2,"plr_file":"vase.gcode"}}}}})";
  CHECK(moonrakerApplyQuery(st, strlen(st), s));
  CHECK(s.gcodeState == "RUNNING" && s.progress == 25 && s.layer == 12 && s.totalLayers == 120);
  CHECK(s.remainingMin == 30);   // 600 s for 25% -> 1800 s left
  CHECK(std::fabs(s.nozzle - 214.6f) < 0.01f && s.bed > 60 && s.chamber == 38.0f && s.fanPartPct == 50 && s.fanAuxPct == 100);
  CHECK(s.homedX() && s.homedZ() && s.chamberLight == 1 && s.speedLevel == 2 && s.klipper.tools.size() == 2);
  CHECK(s.klipper.excluded.size() == 1 && s.klipper.currentObject == "part_1" && s.klipper.kinematics == "corexy");
  CHECK(s.klipper.guardState == "alert" && s.klipper.guardChecks.size() == 2 && s.klipper.healthScore == 87);
  CHECK(s.klipper.dryTemp == 55 && s.klipper.dryLeftMin == 120 && s.klipper.plrAvailable && s.klipper.plrLayer == 40);
  CHECK(s.hasError());   // guard alert
  CHECK(moonrakerQueryPath(s.klipper).find("configfile") == std::string::npos);   // kinematics known: stop asking
  Commands c;
  MrRequest r = moonrakerTranslate(c.pause(), s);
  CHECK(r.ok && r.path == "/printer/print/pause");
  r = moonrakerTranslate(c.stop(), s);
  CHECK(r.ok && r.path == "/printer/print/cancel");
  r = moonrakerTranslate(c.fan(Fan::Aux, 50), s);
  CHECK(r.ok && r.body.find("SET_FAN_SPEED FAN=aux_fan SPEED=0.5") != std::string::npos);
  r = moonrakerTranslate(c.fan(Fan::Part, 100), s);
  CHECK(r.ok && r.body.find("M106 S255") != std::string::npos);
  r = moonrakerTranslate(c.light(true, "chamber_light"), s);
  CHECK(r.ok && r.body.find("FUSED_LIGHTS_ON") != std::string::npos);
  r = moonrakerTranslate(c.speed(3), s);
  CHECK(r.ok && r.body.find("M220 S124") != std::string::npos);
  r = moonrakerTranslate(c.skipObjects({0}), s);
  CHECK(r.ok && r.body.find("EXCLUDE_OBJECT NAME=part_1") != std::string::npos);
  r = moonrakerTranslate(c.startFile("/gcodes/sub/benchy.gcode", 1, false), s);
  CHECK(r.ok && r.path == "/printer/print/start?filename=sub/benchy.gcode");
  r = moonrakerTranslate(c.amsUnload(220), s);
  CHECK(!r.ok && !r.why.empty());
  r = moonrakerTranslate(c.pushAll(), s);
  CHECK(r.ok && r.refreshOnly);
  r = moonrakerTranslate(c.chamberTemp(45), s);
  CHECK(!r.ok);   // no heater_generic chamber
  r = moonrakerTranslate(c.calibration(false, true, true, false), s);
  CHECK(r.ok && r.body.find("FUSED_MESH") != std::string::npos && r.body.find("FUSED_RESONANCE_TEST") != std::string::npos);
  const char* cams = R"({"result":{"webcams":[{"name":"cam","enabled":true,"stream_url":"/webcam/?action=stream","snapshot_url":"/webcam/?action=snapshot"}]}})";
  CHECK(moonrakerApplyWebcams(cams, strlen(cams), s, "192.168.1.50"));
  CHECK(s.klipper.webcamStream == "http://192.168.1.50/webcam/?action=stream");
  CHECK(urlEncode("gcode_macro _X") == "gcode_macro%20_X");
  // files
  CHECK(moonrakerDirPath("/") == "/server/files/directory?path=gcodes&extended=true");
  CHECK(moonrakerDirPath("/parts/") == "/server/files/directory?path=gcodes/parts&extended=true");
  const char* dir = R"({"result":{"dirs":[{"dirname":"parts"},{"dirname":".thumbs"}],"files":[{"filename":"a.gcode","size":100,"modified":10},{"filename":"b.gcode","size":200,"modified":20},{"filename":"notes.txt","size":5,"modified":30}]}})";
  FileListing fl;
  CHECK(moonrakerParseDir(dir, strlen(dir), "/", fl));
  CHECK(fl.files.size() == 3 && fl.files[0].isDir && fl.files[0].name == "parts" && fl.files[1].name == "b.gcode");
  const char* meta = R"({"result":{"filename":"parts/gear.gcode","estimated_time":3600.5,"filament_weight_total":12.5,"layer_height":0.2,"first_layer_height":0.2,"object_height":10.0,"slicer":"OrcaSlicer",
    "thumbnails":[{"width":32,"height":32,"relative_path":".thumbs/gear-32x32.png"},{"width":300,"height":300,"relative_path":".thumbs/gear-300x300.png"},{"width":160,"height":160,"relative_path":".thumbs/gear-160x160.png"}]}})";
  std::string tp, sl;
  int pred = 0, lay = 0;
  float wg = 0;
  CHECK(moonrakerParseMeta(meta, strlen(meta), 120, tp, pred, wg, lay, sl));
  CHECK(tp == "/server/files/gcodes/parts/.thumbs/gear-160x160.png" && pred == 3600 && wg == 12.5f && lay == 50 && sl == "OrcaSlicer");
  CHECK(moonrakerParseMeta(meta, strlen(meta), 400, tp, pred, wg, lay, sl) && tp.find("300x300") != std::string::npos);
  CHECK(moonrakerRel("/gcodes/parts/a.gcode") == "parts/a.gcode");
}

#include "../../src/core/fused_pair.h"
static std::string hexs(const uint8_t* d, size_t n) { std::string o; char b[3]; for (size_t i = 0; i < n; i++) { snprintf(b, 3, "%02x", d[i]); o += b; } return o; }
#include "../../src/core/sleep_logic.h"
static void test_macro_params() {
  PrinterState s;
  std::string q = R"({"result":{"status":{"configfile":{"settings":{"printer":{"kinematics":"corexy"},
    "bed_mesh":{"probe_count":[5,7]},
    "gcode_macro print_start":{"gcode":"{% set BED = params.BED|default(60)|float %}\n{% set EXTRUDER = params.EXTRUDER|default(220)|int %}\nM190 S{BED}"},
    "gcode_macro load_filament":{"gcode":"{% set t = params['TEMP'] | default(\"230\") %}\n{% set s = params.get('SPEED', 300) %}"},
    "gcode_macro _hidden":{"gcode":"{params.X}"},
    "gcode_macro park":{"gcode":"G1 X0 Y0"},
    "gcode_macro dump":{"gcode":"{% for k in params.items() %}{% endfor %}"}}},
    "idle_timeout":{"state":"Printing"},
    "firmware_retraction":{"retract_length":0.8,"retract_speed":35,"unretract_extra_length":0,"unretract_speed":30}}}})";
  CHECK(moonrakerApplyQuery(q.data(), q.size(), s));
  const KlipperInfo& k = s.klipper;
  auto* ps = k.paramsFor("PRINT_START");
  CHECK(ps && ps->size() == 2 && (*ps)[0].name == "BED" && (*ps)[0].def == "60" && (*ps)[1].name == "EXTRUDER" && (*ps)[1].def == "220");
  auto* lf = k.paramsFor("LOAD_FILAMENT");
  CHECK(lf && lf->size() == 2 && (*lf)[0].name == "TEMP" && (*lf)[0].def == "230" && (*lf)[1].name == "SPEED" && (*lf)[1].def == "300");
  CHECK(k.paramsFor("park") && k.paramsFor("park")->empty() && !k.paramsFor("_hidden"));
  CHECK(k.paramsFor("dump") && k.paramsFor("dump")->empty());
  CHECK(k.meshPoints == 35 && k.idleState == "Printing" && k.fwRetraction && k.retractLen > 0.79f);
  KlipperInfo h;
  h.help = {{"PRINT_START", "Start a print"}};
  CHECK(h.helpFor("print_start") == "Start a print");
  std::string pw = R"({"result":{"devices":[{"device":"printer","status":"on"},{"device":"lights","status":"off"}]}})";
  CHECK(moonrakerApplyFetch("/machine/device_power/devices", pw.data(), pw.size(), s) && s.klipper.power.size() == 2 && s.klipper.power[0].second);
  std::string hi = R"({"result":{"jobs":[{"filename":"a.gcode","status":"completed","start_time":1700000000.5,"print_duration":3600.2,"filament_used":1234.5}]}})";
  CHECK(moonrakerApplyFetch("/server/history/list?limit=20", hi.data(), hi.size(), s) && s.klipper.history.size() == 1 && s.klipper.history[0].durSec == 3600);
}
static void test_mmu() {
  {   // Happy Hare ERCF v2
    PrinterState s;
    std::string l = R"({"result":{"objects":["webhooks","mmu","mmu_machine","extruder"]}})";
    moonrakerApplyList(l.data(), l.size(), s);
    std::string q = R"({"result":{"status":{"mmu_machine":{"mmu_vendor":"ERCF","mmu_version":"2.0"},
      "mmu":{"gate":1,"tool":1,"filament":"Loaded","action":"Idle","gate_status":[1,2,0,-1],
      "gate_color":["FF0000","#00ff00","",""],"gate_material":["PLA","PETG","",""],"ttg_map":[0,1,2,3]}}}})";
    moonrakerApplyQuery(q.data(), q.size(), s);
    const KlipperInfo& k = s.klipper;
    CHECK(k.mmu == "happy_hare" && k.mmuModel == "ERCF v2" && k.mmuLanes.size() == 4);
    CHECK(k.mmuCurrent == 1 && k.mmuLanes[1].active && k.mmuLanes[1].color == "00FF00" && k.mmuLanes[1].material == "PETG" && k.mmuLanes[1].tool == 1);
    CHECK(k.mmuLanes[2].status == 0 && k.mmuLanes[0].status == 1 && k.mmuFilament == "Loaded");
    CHECK(moonrakerQueryPath(k).find("mmu_machine") != std::string::npos);
  }
  {   // AFC: two BoxTurtles + a NightOwl
    PrinterState s;
    std::string l = R"({"result":{"objects":["AFC","AFC_BoxTurtle Turtle_1","AFC_NightOwl Owl_1","AFC_stepper lane1","AFC_stepper lane2","AFC_stepper lane10","AFC_hub Turtle_1","AFC_extruder extruder"]}})";
    moonrakerApplyList(l.data(), l.size(), s);
    CHECK(s.klipper.mmu == "afc" && s.klipper.mmuUnits.size() == 2 && s.klipper.mmuModel == "AFC (mixed units)");
    std::string q = R"({"result":{"status":{"AFC":{"current_load":"lane2","current_state":"Idle"},
      "AFC_stepper lane1":{"unit":"Turtle_1","material":"PLA","color":"#112233","load":false,"prep":true,"map":"T0","weight":800},
      "AFC_stepper lane2":{"unit":"Turtle_1","material":"ABS","color":"#AABBCC","load":true,"prep":true,"map":"T1"},
      "AFC_stepper lane10":{"unit":"Owl_1","material":"","color":"","load":false,"prep":false,"map":"T9"}}}})";
    moonrakerApplyQuery(q.data(), q.size(), s);
    const KlipperInfo& k = s.klipper;
    CHECK(k.mmuLanes.size() == 3 && k.mmuLanes[0].name == "lane1" && k.mmuLanes[1].name == "lane2" && k.mmuLanes[2].unit == "Owl_1");
    CHECK(k.mmuCurrent == 1 && k.mmuLanes[1].status == 2 && k.mmuLanes[0].status == 1 && k.mmuLanes[2].status == 0 && k.mmuLanes[0].tool == 0 && k.mmuLanes[0].weight > 799);
    CHECK(k.mmuUnits[0].lanes == 2 && k.mmuUnits[1].lanes == 1);
  }
  {   // klipper-toolchanger (StealthChanger / TapChanger / MadMax)
    PrinterState s;
    std::string l = R"({"result":{"objects":["toolchanger","tool T0","tool T1","extruder","extruder1"]}})";
    moonrakerApplyList(l.data(), l.size(), s);
    std::string q = R"({"result":{"status":{"toolchanger":{"status":"ready","tool_number":1,"tool_names":["T0","T1"],"tool_numbers":[0,1]}}}})";
    moonrakerApplyQuery(q.data(), q.size(), s);
    CHECK(s.klipper.mmu == "toolchanger" && s.klipper.mmuLanes.size() == 2 && s.klipper.mmuCurrent == 1);
  }
  {   // macro-only units
    PrinterState s;
    std::string l = R"({"result":{"objects":["gcode_macro CHAMELEON_SELECT","extruder"]}})";
    moonrakerApplyList(l.data(), l.size(), s);
    CHECK(s.klipper.mmu == "chameleon" && s.klipper.mmuModel == "3DChameleon");
  }
}
static void test_sleep() {
  SleepInput in;
  in.afterSec = 120; in.style = SleepStyle::ClockThenOff;
  in.idleMs = 60000; CHECK(sleepDecide(in) == SleepState::Awake);
  in.idleMs = 121000; CHECK(sleepDecide(in) == SleepState::Clock);
  in.idleMs = 121000 + kClockThenOffSec * 1000; CHECK(sleepDecide(in) == SleepState::Off);
  in.printing = true; CHECK(sleepDecide(in) == SleepState::Clock);          // stays visible while printing
  in.stayOnPrinting = false; CHECK(sleepDecide(in) == SleepState::Off);
  in.style = SleepStyle::Off; in.printing = false; in.idleMs = 121000; CHECK(sleepDecide(in) == SleepState::Off);
  in.style = SleepStyle::Clock; in.idleMs = 99999999; CHECK(sleepDecide(in) == SleepState::Clock);
  in.attention = true; CHECK(sleepDecide(in) == SleepState::Awake);
  in.attention = false; in.msSinceAttention = 30000; CHECK(sleepDecide(in) == SleepState::Awake);
  in.msSinceAttention = 70000; CHECK(sleepDecide(in) == SleepState::Clock);
  in.afterSec = 0; CHECK(sleepDecide(in) == SleepState::Awake);
  CHECK(sleepBacklight(SleepState::Off, 80) == 0 && sleepBacklight(SleepState::Clock, 80) == 30 && sleepBacklight(SleepState::Awake, 80) == 80);
}
static void test_fused_pair() {
  // RFC 7748 6.1
  std::vector<uint8_t> a, apub;
  auto unhex = [](const char* h) { std::vector<uint8_t> v; for (size_t i = 0; h[i] && h[i + 1]; i += 2) { unsigned x; sscanf(h + i, "%2x", &x); v.push_back(x); } return v; };
  a = unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
  uint8_t out[32];
  fpair::x25519Base(out, a.data());
  CHECK(hexs(out, 32) == "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
  auto b = unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb");
  uint8_t bpub[32], s1[32], s2[32];
  fpair::x25519Base(bpub, b.data());
  fpair::x25519(s1, a.data(), bpub);
  fpair::x25519(s2, b.data(), out);
  CHECK(hexs(s1, 32) == "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742" && hexs(s2, 32) == hexs(s1, 32));
  // RFC 4231 case 2
  fpair::hmacSha256((const uint8_t*)"Jefe", 4, (const uint8_t*)"what do ya want for nothing?", 28, out);
  CHECK(hexs(out, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  fpair::sha256((const uint8_t*)"abc", 3, out);
  CHECK(hexs(out, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  // same answers as Fused OS (guard/fused_display.py)
  uint8_t sk[32], tok[32];
  for (int i = 0; i < 32; i++) { sk[i] = i + 1; tok[i] = 100 + i; }
  fpair::x25519Base(out, sk);
  CHECK(hexs(out, 32) == "07a37cbc142093c8b755dc1b10e86cb426374ad16aa853ed0bdfc0b2b86d1c7c");
  CHECK(fpair::requestSig(tok, "TP-3F9A-12C0", "1764930000", "abcd1234", "POST", "/printer/gcode/script?x=1", "{\"script\":\"G28\"}") ==
        "rbcvm3Ls5AAeiYwdr2_vOGyl5f3npbJAQlAU1ssa--4");
  fpair::PairStart ps = fpair::pairRequest("TP-3F9A-12C0", "Panel", "0.12.0", "Waveshare 7", "k7q2-m9pd", sk);
  CHECK(ps.code == "K7Q2M9PD" && ps.json.find("\"proof\":\"SJjqdIBoov2mlnIsOnuvcp7Pq1zyB36mYRC_3ZBvfFA\"") != std::string::npos);
  std::string resp = R"({"ok": true, "id": "FX-TEST-AAAA-BBBB", "name": "T", "pub": "4Fsa4yICSDgJX_3v2GVGjdt3sUst0nUXXqCrQpT6bXo", "token": "reykCsiRamirHzpQS2IFhAGmN8fTRdm55O0tHVm0pu0", "confirm": "6cXm6bU7Tk8rTDBwtcRvVQ3K5HUtv6Oe66bC0JHivUE", "time": 1})";
  fpair::PairResult r = fpair::pairFinish(ps, "TP-3F9A-12C0", 200, resp);
  CHECK(r.ok && r.printerId == "FX-TEST-AAAA-BBBB" && hexs(r.token, 32) == "c8c9cacbcccdcecfd0d1d2d3d4d5d6d7d8d9dadbdcdddedfe0e1e2e3e4e5e6e7");
  std::string fake = resp;
  fake.replace(fake.find("6cXm"), 4, "7cXm");
  CHECK(!fpair::pairFinish(ps, "TP-3F9A-12C0", 200, fake).ok && fpair::pairFinish(ps, "TP-3F9A-12C0", 200, fake).err == "fake_printer");
  fpair::PairResult w = fpair::pairFinish(ps, "x", 403, R"({"ok":false,"code":"bad_code","msg":"Wrong code.","tries_left":3})");
  CHECK(!w.ok && w.err == "bad_code" && w.triesLeft == 3);
  CHECK(fpair::pairFinish(ps, "x", -1, "").err == "network");
  uint8_t mac[6] = {0x24, 0x6F, 0x3F, 0x9A, 0x12, 0xC0};
  CHECK(fpair::displayIdFromMac(mac) == "TP-3F9A-12C0");
  fpair::SignedHeaders h1 = fpair::sign(tok, "TP-3F9A-12C0", 100, 7, "GET", "/printer/info", ""), h2 = fpair::sign(tok, "TP-3F9A-12C0", 100, 7, "GET", "/printer/info", "");
  CHECK(h1.nonce != h2.nonce && h1.sig != h2.sig && h1.nonce.size() >= 8);
}

int main() {
  test_full_then_partial_report();
  test_bad_json();
  test_commands();
  test_profiles();
  test_new_fields();
  test_motion_commands();
  test_activity();
  test_terminal();
  test_ftp_proto();
  test_zip3mf();
  test_discovery();
  test_printer_list();
  test_tool_sessions();
  test_ams_mapping();
  test_hms_and_ams_kinds();
  test_filament_edit_commands();
  test_skip_objects();
  test_camera();
  test_moonraker();
  test_fused_pair();
  test_sleep();
  test_macro_params();
  test_mmu();
  std::printf("%d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
