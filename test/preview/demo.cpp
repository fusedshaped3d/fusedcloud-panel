// Scripted demo: real panel UI + virtual finger + simulated printers -> video frames.
#include <lvgl.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "file_service.h"
#include "platform.h"
#include "printers.h"
#include "settings.h"
#include "terminal.h"
#include "thumbnail.h"
#include "ui.h"
#include "ui_internal.h"
extern uint32_t gUp;
extern std::vector<std::string> sent;
void hostFilesPort(uint16_t p);

static uint16_t fb[800 * 480];
static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  int w = lv_area_get_width(a);
  for (int y = a->y1; y <= a->y2; y++) memcpy(&fb[y * 800 + a->x1], px + (y - a->y1) * w * 2, w * 2);
  lv_display_flush_ready(d);
}
static uint32_t t = 0;
static uint32_t tick() { return t; }

// ---- virtual finger
static int fx = 400, fy = 240;
static bool fdown = false;
static uint32_t releasedAt = 0;
static void readTouch(lv_indev_t*, lv_indev_data_t* d) {
  d->point.x = fx;
  d->point.y = fy;
  d->state = fdown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ---- video out
static FILE* video = nullptr;
static int frames = 0;
static std::vector<std::pair<double, std::string>> captions;  // start time, text
static uint8_t rgb[800 * 480 * 3];
static void writeFrame() {
  for (int i = 0; i < 800 * 480; i++) {
    uint16_t c = fb[i];
    rgb[i * 3] = ((c >> 11) & 31) * 255 / 31;
    rgb[i * 3 + 1] = ((c >> 5) & 63) * 255 / 63;
    rgb[i * 3 + 2] = (c & 31) * 255 / 31;
  }
  // finger: filled dot while pressed, expanding ring after release
  int since = (int)(t - releasedAt);
  if (fdown || since < 350) {
    float r = fdown ? 20 : 20 + since / 12.0f;
    float alpha = fdown ? 0.55f : 0.55f * (1 - since / 350.0f);
    for (int y = fy - 40; y <= fy + 40; y++)
      for (int x = fx - 40; x <= fx + 40; x++) {
        if (x < 0 || y < 0 || x >= 800 || y >= 480) continue;
        float d = std::sqrt((float)((x - fx) * (x - fx) + (y - fy) * (y - fy)));
        bool in = fdown ? d <= r : (d <= r && d >= r - 5);
        if (!in) continue;
        uint8_t* p = &rgb[(y * 800 + x) * 3];
        for (int k = 0; k < 3; k++) p[k] = (uint8_t)(p[k] * (1 - alpha) + 255 * alpha);
      }
  }
  fwrite(rgb, 1, sizeof rgb, video);
  frames++;
}

// ---- simulated printers
struct Sim {
  bool printing = false, preparing = false;
  float nozzle = 27, bed = 26, chamber = 27;
  float progress = 0;
  uint32_t phaseMs = 0;
} sim;
static size_t sentSeen = 0;
static void rep(int slot, const std::string& j) {
  printers().slot(slot).link.state().applyReport(j.c_str(), j.size());
  if (slot == printers().activeIndex()) terminal().onMessage(j.c_str(), j.size(), gUp);
}
static void handleSent() {
  for (; sentSeen < sent.size(); sentSeen++) {
    const std::string& s = sent[sentSeen];
    size_t a = s.find("\"sequence_id\":\"");
    std::string seq = a == std::string::npos ? "0" : s.substr(a + 15, s.find('"', a + 15) - a - 15);
    std::string sec = s.substr(2, s.find('"', 2) - 2);
    if (s.find("project_file") != std::string::npos && printers().activeIndex() == 0) {
      sim.preparing = true;
      sim.phaseMs = 0;
    }
    if (s.find("pushall") != std::string::npos || s.find("get_version") != std::string::npos) continue;
    rep(printers().activeIndex(), "{\"" + sec + "\":{\"command\":\"x\",\"sequence_id\":\"" + seq + "\",\"result\":\"success\"}}");
  }
}
static void simStep(uint32_t ms) {
  handleSent();
  // printer 0 (P1S) job
  if (sim.preparing) {
    sim.phaseMs += ms;
    sim.nozzle = std::min(220.0f, sim.nozzle + ms * 0.045f);
    sim.bed = std::min(60.0f, sim.bed + ms * 0.012f);
    int stage = sim.bed < 59 ? 2 : (sim.nozzle < 219 ? 7 : 1);
    char b[400];
    snprintf(b, sizeof b, R"({"print":{"command":"push_status","gcode_state":"PREPARE","stg_cur":%d,"subtask_name":"Bracket set v2","gcode_file":"Metadata/plate_2.gcode","mc_percent":0,"mc_remaining_time":32,"layer_num":0,"total_layer_num":160,"nozzle_temper":%.1f,"nozzle_target_temper":220,"bed_temper":%.1f,"bed_target_temper":60,"cooling_fan_speed":"0"}})",
             stage, sim.nozzle, sim.bed);
    rep(0, b);
    if (sim.phaseMs > 6500) { sim.preparing = false; sim.printing = true; sim.progress = 0; }
  } else if (sim.printing) {
    sim.progress += ms * 0.0030f;   // ~33 s for the demo print
    gUp += ms * 60 / 1000;          // time-lapse: 1 s of demo = 1 min of printing
    sim.chamber = std::min(38.0f, sim.chamber + ms * 0.0006f);
    int p = (int)sim.progress;
    if (p >= 100) {
      sim.printing = false;
      rep(0, R"({"print":{"command":"push_status","gcode_state":"FINISH","mc_percent":100,"mc_remaining_time":0,"layer_num":160}})");
    } else {
      char b[300];
      snprintf(b, sizeof b, R"({"print":{"command":"push_status","gcode_state":"RUNNING","stg_cur":0,"mc_percent":%d,"mc_remaining_time":%d,"layer_num":%d,"nozzle_temper":%.1f,"bed_temper":60,"chamber_temper":%.1f,"cooling_fan_speed":"%d"}})",
               p, (100 - p) * 32 / 100, p * 160 / 100, 219.5f + (p % 3) * 0.3f, sim.chamber, p < 3 ? 0 : 12);
      rep(0, b);
    }
  }
  // printer 2 (A1) keeps printing in the background
  static float a1 = 38;
  a1 += ms * 0.0003f;
  char b[200];
  snprintf(b, sizeof b, R"({"print":{"gcode_state":"RUNNING","mc_percent":%d,"mc_remaining_time":%d,"layer_num":%d}})", (int)a1, (int)(27 - (a1 - 38) * 0.4f), (int)(a1 * 1.1f));
  printers().slot(2).link.state().applyReport(b, strlen(b));
}

// ---- timeline helpers
static void wait(int ms) {
  for (int el = 0; el < ms; el += 50) {
    for (int k = 0; k < 5; k++) { t += 10; printers().loop(); lv_timer_handler(); }
    simStep(50);
    if (!sim.printing) gUp += 0;  // real time otherwise
    static int sub = 0;
    if (++sub % 20 == 0) gUp += 1;
    writeFrame();
  }
}
static void caption(const std::string& s) { captions.push_back({frames / 20.0, s}); }
static void moveFinger(int x, int y, int ms = 350) {
  int sx = fx, sy = fy;
  for (int el = 0; el <= ms; el += 50) {
    float k = ms ? (float)el / ms : 1;
    k = k * k * (3 - 2 * k);
    fx = (int)(sx + (x - sx) * k);
    fy = (int)(sy + (y - sy) * k);
    wait(50);
  }
}
static void tapAt(int x, int y, int after = 700) {
  moveFinger(x, y);
  fdown = true;
  wait(150);
  fdown = false;
  releasedAt = t;
  wait(after);
}
static void tap(lv_obj_t* o, int after = 700) {
  lv_area_t a;
  lv_obj_update_layout(o);
  lv_obj_get_coords(o, &a);
  tapAt((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, after);
}
static lv_obj_t* kid(lv_obj_t* o, int i) { return lv_obj_get_child(o, i); }
static lv_obj_t* page(int i) { return kid(lv_screen_active(), 2 + i); }
static lv_obj_t* nav(int i) { return kid(kid(lv_screen_active(), 1), i); }
static lv_obj_t* topLast() { return kid(lv_layer_top(), (int)lv_obj_get_child_count(lv_layer_top()) - 1); }
static void tapSeg(int pageIdx, int n, int i) {  // segmented control button i of n
  int x0 = 116, w = 672;
  tapAt(x0 + w * (2 * i + 1) / (2 * n), 84);
}

int main(int argc, char** argv) {
  hostFilesPort((uint16_t)atoi(argv[1]));
  settings().printerName = "Workshop P1S"; settings().model = "P1S";
  settings().host = "127.0.0.1"; settings().serial = "01P00A123456789"; settings().accessCode = "12345678";
  lv_init(); lv_tick_set_cb(tick);
  lv_display_t* d = lv_display_create(800, 480);
  static uint8_t buf[800 * 480 * 2];
  lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  lv_indev_t* in = lv_indev_create();
  lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(in, readTouch);

  printers().begin();
  printers().add({"Farm H2D", "192.168.1.61", "0948AD000000001", "abcd1234", "H2D"});
  printers().add({"Desk A1", "192.168.1.62", "03919A000000002", "a1a1a1a1", "A1"});
  printers().setActive(0);
  rep(0, R"({"print":{"command":"push_status","gcode_state":"IDLE","stg_cur":255,"nozzle_temper":27,"nozzle_target_temper":0,"bed_temper":26,"bed_target_temper":0,"chamber_temper":27,"spd_lvl":2,"cooling_fan_speed":"0","big_fan1_speed":"0","big_fan2_speed":"0","nozzle_diameter":"0.4","nozzle_type":"hardened_steel","wifi_signal":"-48dBm","hms":[],"lights_report":[{"node":"chamber_light","mode":"on"}],"ams":{"tray_now":"1","ams":[{"id":"0","humidity":"4","tray":[{"id":"0","tray_type":"PETG","tray_color":"F97316FF","remain":62},{"id":"1","tray_type":"PLA","tray_color":"FFFFFFFF","remain":90},{"id":"2","tray_type":"PLA","tray_color":"111111FF","remain":15},{"id":"3","tray_type":"PLA","tray_color":"3B82F6FF","remain":48}]}]}}})");
  rep(0, R"({"info":{"command":"get_version","module":[{"name":"ota","sw_ver":"01.08.02.00"}]}})");
  rep(1, R"({"print":{"gcode_state":"PAUSE","stg_cur":6,"subtask_name":"Enclosure panel ASA","mc_percent":71,"mc_remaining_time":95,"layer_num":402,"total_layer_num":560,"nozzle_temper":260,"nozzle_target_temper":260,"bed_temper":100,"bed_target_temper":100,"chamber_temper":52}})");
  rep(2, R"({"print":{"gcode_state":"RUNNING","stg_cur":0,"subtask_name":"Cable clips x20","mc_percent":38,"mc_remaining_time":27,"layer_num":40,"total_layer_num":110,"nozzle_temper":220,"nozzle_target_temper":220,"bed_temper":60,"bed_target_temper":60,"cooling_fan_speed":"10"}})");
  for (int k = 0; k < 3; k++) printers().slot(k).activity.update(printers().slot(k).link.state(), gUp, 0, printers().slot(k).link.cmd());

  video = popen("ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s 800x480 -r 20 -i - -c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p raw_demo.mp4", "w");
  uiBegin();
  wait(300);

  caption("Home - ready to print");
  wait(2500);
  caption("Tap the printer name to switch printers");
  tap(kid(kid(lv_screen_active(), 0), 0), 1500);
  caption("Desk A1 is printing in the background");
  tap(kid(kid(kid(topLast(), 0), 2), 2), 2500);
  caption("Farm H2D paused - filament ran out");
  tap(kid(kid(lv_screen_active(), 0), 0), 1000);
  tap(kid(kid(kid(topLast(), 0), 2), 1), 3000);
  caption("Back to the P1S");
  tap(kid(kid(lv_screen_active(), 0), 0), 900);
  tap(kid(kid(kid(topLast(), 0), 2), 0), 1500);

  caption("Print a file - browse the printer SD card");
  tap(kid(kid(kid(page(0), 1), 1), 0), 1500);
  lv_obj_t* list = kid(kid(kid(page(1), 3), 0), 4);
  tap(kid(list, 0), 1500);                         // cache folder
  list = kid(kid(kid(page(1), 3), 0), 4);
  caption("Open a 3MF - plates, time, filament, options");
  tap(kid(list, 0), 2500);
  lv_obj_t* det = kid(kid(page(1), 3), 1);
  caption("Pick plate 2");
  tap(kid(kid(det, 1), 1), 2000);
  caption("Start the print");
  tap(kid(det, 9), 1200);
  tap(kid(lv_msgbox_get_footer(kid(topLast(), 0)), 1), 800);
  { FileDetails jp; files().requestJobPreview("Bracket set v2", "Metadata/plate_2.gcode"); jp = files().jobPreview();
    if (jp.ok && jp.thumbs.size() > 1) thumbnailSetPng(jp.thumbs[1].data(), jp.thumbs[1].size()); }
  caption("Preparing - heating with live gauges");
  wait(6000);
  caption("Printing - progress, time left, fan spinning");
  wait(5000);
  caption("Machine - animated fans");
  tap(nav(3), 2500);
  caption("Live temperature graph");
  tapSeg(3, 7, 2);
  wait(2000);
  caption("Tools - Panda-style grid");
  tap(nav(2), 1800);
  caption("Terminal - G-code and printer replies");
  tap(kid(kid(page(2), (int)lv_obj_get_child_count(page(2)) - 1), 10), 900);
  lv_obj_t* term = kid(page(2), 4);
  tap(kid(kid(term, 4), 0), 1100);                         // G28 chip
  caption("Safety - asks before G-code during a print");
  wait(800);
  tap(kid(lv_msgbox_get_footer(kid(topLast(), 0)), 1), 1800);   // Send anyway
  tap(kid(kid(page(2), 0), 0), 900);
  caption("Filament dryer on the heated bed");
  tap(kid(kid(page(2), (int)lv_obj_get_child_count(page(2)) - 1), 3), 1200);
  lv_obj_t* left = kid(kid(kid(page(2), 8), 0), 0);
  tap(kid(kid(left, 1), 1), 900);                 // PETG
  caption("Back home while the print finishes");
  tap(nav(0), 1000);
  while (sim.printing) wait(500);
  caption("Print finished - pop-up and stats");
  wait(2500);
  tap(kid(kid(kid(kid(topLast(), 0), 2), 0), 0), 1200);  // OK on the pop-up
  lv_obj_t* right = kid(kid(page(0), 2), 1);
  tap(kid(right, 8), 1800);                                // Done
  caption("Ready for the next job");
  wait(2500);
  pclose(video);

  FILE* f = fopen("captions.txt", "w");
  for (size_t i = 0; i < captions.size(); i++) {
    double a = captions[i].first, b = i + 1 < captions.size() ? captions[i + 1].first : frames / 20.0;
    fprintf(f, "%.2f %.2f %s\n", a, b, captions[i].second.c_str());
  }
  fclose(f);
  printf("frames %d (%.1f s), captions %zu, sent %zu\n", frames, frames / 20.0, captions.size(), sent.size());
  return 0;
}
