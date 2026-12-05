// Renders every panel screen with simulated printers + the fake FTPS storage.
#include <lvgl.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include "file_service.h"
#include "platform.h"
#include "printers.h"
#include "settings.h"
#include "terminal.h"
#include "thumbnail.h"
#include "ui.h"
#include "ui_internal.h"
extern uint32_t gUp;
extern LinkStatus gStatus;
void hostFilesPort(uint16_t p);
static uint16_t fb[800*480];
static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  int w = lv_area_get_width(a);
  for (int y = a->y1; y <= a->y2; y++) memcpy(&fb[y*800 + a->x1], px + (y - a->y1) * w * 2, w * 2);
  lv_display_flush_ready(d);
}
static uint32_t t = 0; static uint32_t tick() { return t; }
static void pump(int n = 40) { for (int i = 0; i < n; i++) { t += 25; printers().loop(); lv_timer_handler(); } }
static std::string outDir = "out_shots";
static void save(const std::string& path) {
  FILE* f = fopen(path.c_str(), "wb"); fprintf(f, "P6\n800 480\n255\n");
  for (int i = 0; i < 800*480; i++) { uint16_t c = fb[i];
    unsigned char rgb[3] = {(unsigned char)(((c>>11)&31)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31)};
    fwrite(rgb, 1, 3, f); }
  fclose(f);
}
static void dump(const std::string& name) { lv_obj_invalidate(lv_screen_active()); lv_obj_invalidate(lv_layer_top()); pump(6); save(outDir + "/" + name + ".ppm"); printf("  %s\n", name.c_str()); fflush(stdout); }
static void rep(int slot, const std::string& j) { printers().slot(slot).link.state().applyReport(j.c_str(), j.size()); }
static lv_obj_t* page(int i) { return lv_obj_get_child(lv_screen_active(), 2 + i); }
static void click(lv_obj_t* o) { lv_obj_send_event(o, LV_EVENT_CLICKED, nullptr); pump(); }
static void segTo(int pg, int idx) {
  lv_obj_t* seg = lv_obj_get_child(page(pg), 0);
  lv_buttonmatrix_set_selected_button(seg, idx);
  lv_buttonmatrix_set_button_ctrl(seg, idx, LV_BUTTONMATRIX_CTRL_CHECKED);
  lv_obj_send_event(seg, LV_EVENT_VALUE_CHANGED, nullptr);
  pump();
}
static lv_obj_t* toolTile(int i) { lv_obj_t* tp = page(2); return lv_obj_get_child(lv_obj_get_child(tp, lv_obj_get_child_count(tp) - 1), i); }
static void openTool(int i) { ui::goTo(ui::Page::Tools); pump(); ui::toolsShowLauncher(); pump(); click(toolTile(i)); }
static void sim(int seconds, int step = 5) {
  for (int i = 0; i < seconds; i += step) { gUp += step; for (int k = 0; k < printers().count(); k++) printers().slot(k).activity.update(printers().slot(k).link.state(), gUp, epochNow(), printers().slot(k).link.cmd()); }
}

const char* P1S_IDLE = R"({"print":{"command":"push_status","gcode_state":"IDLE","stg_cur":255,"nozzle_temper":27,"nozzle_target_temper":0,"bed_temper":26,"bed_target_temper":0,"chamber_temper":26,"spd_lvl":2,"cooling_fan_speed":"0","big_fan1_speed":"0","big_fan2_speed":"0","nozzle_diameter":"0.4","nozzle_type":"hardened_steel","wifi_signal":"-48dBm","hms":[],"lights_report":[{"node":"chamber_light","mode":"on"}],"ams":{"tray_now":"0","ams":[{"id":"0","humidity":"4","tray":[{"id":"0","tray_type":"PETG","tray_color":"F97316FF","remain":62},{"id":"1","tray_type":"PLA","tray_color":"FFFFFFFF","remain":90},{"id":"2","tray_type":"PLA","tray_color":"111111FF","remain":15},{"id":"3","tray_type":"PLA","tray_color":"3B82F6FF","remain":48}]}]}}})";

int main(int argc, char** argv) {
  hostFilesPort((uint16_t)atoi(argv[1]));
  mkdir(outDir.c_str(), 0755);
  // first printer comes from the setup portal (legacy settings) -> migrated into the list
  settings().printerName = "Workshop P1S"; settings().model = "P1S";
  settings().host = "127.0.0.1"; settings().serial = "01P00A123456789"; settings().accessCode = "12345678";
  lv_init(); lv_tick_set_cb(tick);
  lv_display_t* d = lv_display_create(800, 480);
  static uint8_t buf[800*480*2]; lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  printers().begin();
  printers().add({"Farm H2D", "192.168.1.61", "0948AD000000001", "abcd1234", "H2D"});
  printers().add({"Desk A1", "192.168.1.62", "03919A000000002", "a1a1a1a1", "A1"});
  printers().setActive(0);
  rep(0, P1S_IDLE);
  rep(0, R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.08.02.00"}]}})");
  rep(1, R"({"print":{"gcode_state":"PAUSE","stg_cur":6,"subtask_name":"Enclosure panel ASA","mc_percent":71,"mc_remaining_time":95,"layer_num":402,"total_layer_num":560,"nozzle_temper":260,"nozzle_target_temper":260,"bed_temper":100,"bed_target_temper":100,"chamber_temper":52}})");
  rep(2, R"({"print":{"gcode_state":"RUNNING","stg_cur":0,"subtask_name":"Cable clips x20","mc_percent":38,"mc_remaining_time":27,"layer_num":40,"total_layer_num":110,"nozzle_temper":220,"nozzle_target_temper":220,"bed_temper":60,"bed_target_temper":60}})");
  // some history for the stats line
  for (int k = 0; k < 3; k++) printers().slot(k).activity.update(printers().slot(k).link.state(), gUp, 0, printers().slot(k).link.cmd());
  rep(0, R"({"print":{"gcode_state":"RUNNING","subtask_name":"Phone stand"}})"); sim(125 * 60, 10);
  rep(0, R"({"print":{"gcode_state":"FINISH"}})"); sim(10);
  rep(0, R"({"print":{"gcode_state":"RUNNING","subtask_name":"Gear housing v3"}})"); sim(40 * 60, 10);
  rep(0, R"({"print":{"gcode_state":"FINISH"}})"); sim(10);
  rep(0, R"({"print":{"gcode_state":"IDLE"}})"); sim(30);
  for (int k = 0; k < 3; k++) printers().slot(k).activity.markAllRead(), printers().slot(k).activity.clearEvents();

  uiBegin(); pump();
  printf("screens:\n");
  dump("01-home-idle");
  ui::showPrinterSwitcher(); pump(); dump("02-printer-switcher");
  lv_obj_clean(lv_layer_top()); pump();

  // ---- add printer with discovery
  printers().onDiscoveryPacket("NOTIFY * HTTP/1.1\r\nLocation: 192.168.1.70\r\nNT: urn:bambulab-com:device:3dprinter:1\r\nUSN: 01S00C000000777\r\nDevModel.bambu.com: C11\r\nDevName.bambu.com: Garage P1P\r\nDevSignal.bambu.com: -61\r\n", gUp);
  printers().onDiscoveryPacket("NOTIFY * HTTP/1.1\r\nLocation: 192.168.1.71\r\nNT: urn:bambulab-com:device:3dprinter:1\r\nUSN: 00M09A350000123\r\nDevModel.bambu.com: BL-P001\r\nDevName.bambu.com: Office X1C\r\n", gUp);
  printers().onDiscoveryPacket("NOTIFY * HTTP/1.1\r\nLocation: 192.168.1.61\r\nNT: urn:bambulab-com:device:3dprinter:1\r\nUSN: 0948AD000000001\r\nDevModel.bambu.com: O1D\r\nDevName.bambu.com: Farm H2D\r\n", gUp);
  ui::printerEditor(-1); pump(30); dump("03-add-printer-found");
  lv_obj_t* ed = nullptr;
  for (uint32_t k = 0; k < lv_obj_get_child_count(lv_layer_top()); k++) {
    lv_obj_t* o = lv_obj_get_child(lv_layer_top(), k);
    if (lv_obj_get_child_count(o) >= 4) ed = o; else if (lv_obj_get_child_count(o) == 1 && lv_obj_get_child_count(lv_obj_get_child(o, 0)) > 0) printf("other overlay: %s\n", lv_label_get_text(lv_obj_get_child(lv_obj_get_child(o, 0), 1)));
  }
  printf("layer_top kids %d, editor kids %d\n", (int)lv_obj_get_child_count(lv_layer_top()), ed ? (int)lv_obj_get_child_count(ed) : -1); fflush(stdout);
  lv_obj_t* found = lv_obj_get_child(lv_obj_get_child(ed, 1), 1);
  printf("found kids %d\n", found ? (int)lv_obj_get_child_count(found) : -1); fflush(stdout);
  click(lv_obj_get_child(found, 0)); pump(10);
  dump("04-add-printer-filled");
  lv_obj_clean(lv_layer_top()); pump();

  // ---- files (real FTPS against the fake printer storage)
  ui::openFiles(); pump(20); dump("10-files-root");
  lv_obj_t* flist = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(page(1), 3), 0), 4);
  click(lv_obj_get_child(flist, 0)); pump(20);  // "cache"
  dump("11-files-cache");
  flist = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(page(1), 3), 0), 4);
  click(lv_obj_get_child(flist, 0)); pump(30);  // the 3MF
  dump("12-file-detail-plate1");
  lv_obj_t* detail = lv_obj_get_child(lv_obj_get_child(page(1), 3), 1);
  lv_obj_t* plates = lv_obj_get_child(detail, 1);
  click(lv_obj_get_child(plates, 1)); pump(10);
  dump("13-file-detail-plate2");

  // ---- tools
  ui::goTo(ui::Page::Tools); pump(); ui::toolsShowLauncher(); pump(); dump("20-tools-grid");
  openTool(2); dump("21-tool-calibration");
  openTool(3); dump("22-tool-dryer-setup");
  printers().active().dryer.start(65, 6 * 60, gUp - 95 * 60, true);
  rep(0, R"({"print":{"bed_temper":63.5,"bed_target_temper":65}})");
  pump(30); dump("23-tool-dryer-running");
  ToolTick tt = printers().active().dryer.stop(activePrinter().cmd(), ""); (void)tt;
  rep(0, R"({"print":{"bed_temper":98,"bed_target_temper":100,"chamber_temper":38}})");
  printers().active().soak.start(45, 100, gUp - 9 * 60);
  openTool(4); pump(10); dump("24-tool-heat-soak");
  printers().active().soak.stop(activePrinter().cmd(), false);
  rep(0, R"({"print":{"bed_temper":26,"bed_target_temper":0,"chamber_temper":30,"nozzle_temper":238,"nozzle_target_temper":250}})");
  openTool(6); pump(10); dump("25-tool-cold-pull");
  ui::toolsWizardCancel(); ui::toolsShowLauncher(); pump();

  // ---- switch to the printing A1 and the paused H2D
  printers().setActive(2); pump(30); ui::goTo(ui::Page::Home); pump(10);
  dump("30-a1-printing");
  printers().setActive(1); pump(30); ui::goTo(ui::Page::Home); pump(10);
  dump("31-h2d-paused-runout");
  openTool(0); dump("32-h2d-move-locked");
  printers().setActive(0); pump(30);
  ui::goTo(ui::Page::Machine); pump(); segTo(3, 0); dump("40-machine-fans");
  ui::goTo(ui::Page::Settings); pump(); segTo(4, 1); dump("41-settings-connection");
  ui::goTo(ui::Page::Machine); pump();
  segTo(3, 1); dump("42-machine-speed");
  segTo(3, 3); dump("43-machine-history");
  segTo(3, 4); dump("44-machine-care");
  segTo(3, 5); dump("45-machine-info");
  ui::goTo(ui::Page::Prepare); pump(); segTo(1, 1); dump("46-prepare-temperature");
  segTo(1, 2); dump("47-prepare-filament");
  rep(0, R"({"print":{"nozzle_temper":221,"nozzle_target_temper":220}})");
  openTool(1); dump("48-tool-extruder");
  openTool(9); dump("49-tool-macros");
  Commands& c = activePrinter().cmd();
  std::string r = c.gcode("G28"); terminal().sent(r, gUp += 3);
  std::string ok = std::string(R"({"print":{"command":"gcode_line","sequence_id":")") + std::to_string(c.lastSeq()) + R"(","result":"success"}})";
  terminal().onMessage(ok.c_str(), ok.size(), gUp);
  r = c.gcode("M106 P1 S128"); terminal().sent(r, gUp += 5);
  ok = std::string(R"({"print":{"command":"gcode_line","sequence_id":")") + std::to_string(c.lastSeq()) + R"(","result":"success"}})";
  terminal().onMessage(ok.c_str(), ok.size(), gUp);
  openTool(10); dump("50-tool-terminal");
  openTool(8); dump("51-tool-automations");
  ui::toolsShowLauncher(); pump();
  // ---- P1S job states with the model preview read from the printer storage
  files().requestJobPreview("Bracket set v2", "Metadata/plate_1.gcode");
  FileDetails jp = files().jobPreview();
  if (jp.ok && !jp.thumbs.empty()) thumbnailSetPng(jp.thumbs[0].data(), jp.thumbs[0].size());
  rep(0, R"({"print":{"gcode_state":"PREPARE","stg_cur":2,"subtask_name":"Bracket set v2","gcode_file":"Metadata/plate_1.gcode","mc_percent":0,"mc_remaining_time":84,"layer_num":0,"total_layer_num":212,"nozzle_temper":160,"nozzle_target_temper":220,"bed_temper":48,"bed_target_temper":60,"cooling_fan_speed":"0"}})");
  ui::goTo(ui::Page::Home); pump(30); dump("60-home-preparing");
  rep(0, R"({"print":{"gcode_state":"RUNNING","stg_cur":0,"mc_percent":46,"mc_remaining_time":44,"layer_num":98,"nozzle_temper":220,"bed_temper":60,"cooling_fan_speed":"12"}})");
  pump(40); dump("61-home-printing");
  rep(0, R"({"print":{"gcode_state":"FINISH","mc_percent":100}})"); pump(30); dump("62-home-finished");
  rep(0, R"({"print":{"gcode_state":"FAILED","print_error":50348044,"hms":[{"attr":50331904,"code":131073}]}})"); pump(30); dump("63-home-failed");
  ui::showNotifications(); pump(); dump("64-notifications");
  lv_obj_clean(lv_layer_top()); pump();
  gStatus = LinkStatus::AuthFailed; pump(); dump("65-home-offline"); gStatus = LinkStatus::Online; pump();
  settings().lockPin = "1234"; ui::lockNow(); pump(); dump("66-lock-screen");
  printf("done\n");
  return 0;
}
