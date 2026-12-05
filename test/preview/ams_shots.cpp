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
  outDir = "out_ams"; mkdir(outDir.c_str(), 0755);
  // two AMS units + an external spool on the P1S
  rep(0, R"({"print":{"ams":{"tray_now":"1","ams":[{"id":"0","humidity":"4","tray":[{"id":"0","tray_type":"PETG","tray_color":"F97316FF","remain":62},{"id":"1","tray_type":"PLA","tray_color":"FFFFFFFF","remain":90},{"id":"2","tray_type":"PLA","tray_color":"111111FF","remain":15},{"id":"3","tray_type":"PLA","tray_color":"3B82F6FF","remain":48}]},{"id":"1","humidity":"2","tray":[{"id":"0","tray_type":"PETG","tray_color":"22C55EFF","remain":80},{"id":"1","tray_type":"ABS","tray_color":"EF4444FF","remain":55},{"id":"2","tray_type":""},{"id":"3","tray_type":"TPU","tray_color":"FDE047FF"}]}]},"vt_tray":{"id":"254","tray_type":"PLA","tray_color":"A855F7FF"}}})");
  ui::openFiles(); pump(20);
  lv_obj_t* flist = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(page(1), 3), 0), 4);
  click(lv_obj_get_child(flist, 0)); pump(20);
  flist = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(page(1), 3), 0), 4);
  click(lv_obj_get_child(flist, 0)); pump(30);
  dump("01-detail-auto-mapped");
  lv_obj_t* detail = lv_obj_get_child(lv_obj_get_child(page(1), 3), 1);
  lv_obj_t* fils = nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(detail); i++) {
    lv_obj_t* o = lv_obj_get_child(detail, i);
    if (lv_obj_get_child_count(o) > 0 && lv_obj_check_type(lv_obj_get_child(o, 0), &lv_button_class) && lv_obj_get_y(o) > 40 && lv_obj_get_y(o) < 70) fils = o;
  }
  printf("fils %p kids %d\n", (void*)fils, fils ? (int)lv_obj_get_child_count(fils) : -1);
  click(lv_obj_get_child(fils, 1)); pump(10);   // PETG filament -> picker
  dump("02-picker-petg");
  // pick B2 (ABS) -> material mismatch
  lv_obj_t* scr = lv_obj_get_child(lv_layer_top(), lv_obj_get_child_count(lv_layer_top()) - 1);
  lv_obj_t* grid = lv_obj_get_child(lv_obj_get_child(scr, 0), 2);
  lv_obj_t* rowB = lv_obj_get_child(grid, 1);
  click(lv_obj_get_child(rowB, 2)); pump(10);
  dump("03-detail-mismatch");
  fils = nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(detail); i++) {
    lv_obj_t* o = lv_obj_get_child(detail, i);
    if (lv_obj_get_child_count(o) > 0 && lv_obj_check_type(lv_obj_get_child(o, 0), &lv_button_class) && lv_obj_get_y(o) > 40 && lv_obj_get_y(o) < 70) fils = o;
  }
  click(lv_obj_get_child(fils, 1)); pump(10);
  dump("04-picker-mismatch-selected");
  scr = lv_obj_get_child(lv_layer_top(), lv_obj_get_child_count(lv_layer_top()) - 1);
  click(lv_obj_get_child(lv_obj_get_child(scr, 0), 4)); pump(10); // close
  pump(80);
  // print -> confirm with mapping summary + warning
  lv_obj_t* printBtn = lv_obj_get_child(detail, lv_obj_get_child_count(detail) - 1);
  click(printBtn); pump(10);
  dump("05-confirm-print");
  lv_obj_clean(lv_layer_top()); pump(80);
  // plate 2 (single black PLA) re-maps automatically
  lv_obj_t* plates = lv_obj_get_child(detail, 1);
  click(lv_obj_get_child(plates, 1)); pump(10);
  dump("06-plate2-mapped");
  click(lv_obj_get_child(plates, 0)); pump(10);
  // Use AMS off -> everything from the external spool
  lv_obj_t* opts = nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(detail); i++) { lv_obj_t* o = lv_obj_get_child(detail, i); if (lv_obj_get_child_count(o) == 4 && lv_obj_get_y(o) > 110 && lv_obj_get_y(o) < 140) opts = o; }
  lv_obj_t* sw = lv_obj_get_child(lv_obj_get_child(opts, 0), 1);
  lv_obj_remove_state(sw, LV_STATE_CHECKED); lv_obj_send_event(sw, LV_EVENT_VALUE_CHANGED, nullptr); pump(10);
  dump("07-ams-off-external");
  return 0;
}
