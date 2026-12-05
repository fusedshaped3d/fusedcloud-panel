// Start-up animation (FusedCloud logo) and screen sleep (clock screen / screen off, touch to wake).
//
// Sleep, every 500 ms from uiRefresh():
//   idle (no touch) longer than "Sleep after"      -> clock screen (dimmed) or screen off, by style
//   "Clock, then off": clock for 10 minutes, then dark
//   while printing (and "Stay on while printing")  -> never dark, the clock shows progress
//   a new alert / pop-up                           -> wake and stay awake for a minute
//   any touch                                      -> wake; that first touch never presses a button
// The sleep layer sits on lv_layer_sys(), above every screen, so it also swallows the waking tap.
#include <ctime>

#include "../core/sleep_logic.h"
#include "../platform.h"
#include "../printers.h"
#include "../settings.h"
#include "../ui.h"
#include "ui_internal.h"

extern "C" const lv_image_dsc_t img_fused_logo;

namespace ui {
namespace {
lv_obj_t *sleepRoot = nullptr, *sClock = nullptr, *sDate = nullptr, *sJobs = nullptr, *sBox = nullptr;
SleepState cur = SleepState::Awake;
uint32_t attnTick = 0, wokeTick = 0;
bool forced = false;
int lastMin = -1;

bool anyPrinting() {
  for (int i = 0; i < printers().count(); i++)
    if (printers().slot(i).link.state().isPrinting()) return true;
  return false;
}

void sleepRefreshClock(bool) {
  if (!sleepRoot || cur != SleepState::Clock) return;
  char hm[8] = "--:--";
  localTimeHM(0, hm, sizeof hm);
  int m = (hm[3] - '0') * 10 + (hm[4] - '0');
  lv_label_set_text(sClock, hm);
  if (m != lastMin) {   // move a little every minute: no burn-in
    lastMin = m;
    int dx = ((m * 37) % 61) - 30, dy = ((m * 53) % 41) - 20;
    lv_obj_align(sBox, LV_ALIGN_CENTER, dx, dy - 10);
  }
  std::string ws = wifiSsid();
  std::string d = ws.empty() ? "No Wi-Fi" : ws;
  time_t t = epochNow();
  if (t > 1600000000) {
    t += settings().tzOffsetMin * 60;
    struct tm tmv;
    gmtime_r(&t, &tmv);
    static const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* mons[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char b[40];
    snprintf(b, sizeof b, "%s %d %s   ", days[tmv.tm_wday], tmv.tm_mday, mons[tmv.tm_mon]);
    d = b + d;
  }
  lv_label_set_text(sDate, d.c_str());
  std::string j;
  int shown = 0;
  for (int i = 0; i < printers().count() && shown < 3; i++) {
    const PrinterState& s = printers().slot(i).link.state();
    if (!s.isPrinting()) continue;
    if (shown++) j += "\n";
    j += printers().slot(i).cfg.name + "   " + std::to_string(std::max(0, s.progress)) + "%";
    if (s.job() == JobState::Paused) j += "  paused";
    else if (s.remainingMin > 0) j += "   " + fmtDuration(s.remainingMin) + " left";
  }
  lv_label_set_text(sJobs, j.empty() ? "Touch to wake" : j.c_str());
}

void build(SleepState s) {
  if (!sleepRoot) {
    sleepRoot = lv_obj_create(lv_layer_sys());
    lv_obj_set_size(sleepRoot, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(sleepRoot, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(sleepRoot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(sleepRoot, 0, 0);
    lv_obj_set_style_radius(sleepRoot, 0, 0);
    lv_obj_remove_flag(sleepRoot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sleepRoot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(sleepRoot, [](lv_event_t*) { uiWake(); }, LV_EVENT_PRESSED, nullptr);
  }
  lv_obj_clean(sleepRoot);
  sClock = sDate = sJobs = sBox = nullptr;
  lastMin = -1;
  if (s != SleepState::Clock) return;   // screen off: just black (backlight off where the board can)
  sBox = lv_obj_create(sleepRoot);
  lv_obj_set_size(sBox, 640, 330);
  lv_obj_set_style_pad_all(sBox, 0, 0);
  lv_obj_set_style_bg_opa(sBox, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(sBox, 0, 0);
  lv_obj_remove_flag(sBox, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_add_flag(sBox, LV_OBJ_FLAG_EVENT_BUBBLE);
  sClock = lv_label_create(sBox);
  lv_obj_set_style_text_font(sClock, &lv_font_montserrat_40, 0);
  lv_obj_set_style_text_color(sClock, lv_color_hex(0xE8ECF4), 0);
  lv_obj_set_style_transform_scale(sClock, 512, 0);   // 2x: big, readable across the room
  lv_obj_update_layout(sClock);
  lv_obj_set_style_transform_pivot_x(sClock, LV_PCT(50), 0);
  lv_obj_set_style_transform_pivot_y(sClock, LV_PCT(50), 0);
  lv_obj_align(sClock, LV_ALIGN_TOP_MID, 0, 74);
  sDate = lv_label_create(sBox);
  lv_obj_set_style_text_font(sDate, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(sDate, lv_color_hex(0x8A93A6), 0);
  lv_obj_align(sDate, LV_ALIGN_TOP_MID, 0, 170);
  sJobs = lv_label_create(sBox);
  lv_obj_set_style_text_font(sJobs, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(sJobs, lv_color_hex(0xF59E0B), 0);
  lv_obj_set_style_text_align(sJobs, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(sJobs, LV_ALIGN_TOP_MID, 0, 214);
  lv_obj_t* logo = lv_image_create(sBox);
  lv_image_set_src(logo, &img_fused_logo);
  lv_image_set_scale(logo, 48);   // ~34 px
  lv_obj_set_size(logo, 40, 40);
  lv_image_set_inner_align(logo, LV_IMAGE_ALIGN_CENTER);
  lv_obj_set_style_opa(logo, LV_OPA_60, 0);
  lv_obj_align(logo, LV_ALIGN_TOP_MID, 0, 0);
  sleepRefreshClock(true);
}

void apply(SleepState s) {
  if (s == cur) return;
  SleepState was = cur;
  cur = s;
  if (s == SleepState::Awake) {
    if (sleepRoot) lv_obj_delete(sleepRoot);
    sleepRoot = nullptr;
    forced = false;
    wokeTick = lv_tick_get();
    setBacklightPct(settings().brightness);
    return;
  }
  build(s);
  if (motionOn() && s == SleepState::Clock) fadeIn(sleepRoot, 400);
  setBacklightPct(sleepBacklight(s, settings().brightness));
  if (was == SleepState::Awake) ::uiScreenIdle();   // locks the screen if a PIN is set
}
}  // namespace

void uiNoteAttention() {
  attnTick = lv_tick_get() | 1;
  if (cur != SleepState::Awake) uiWake();
}

void uiWake() {
  lv_display_trigger_activity(nullptr);
  apply(SleepState::Awake);
}

void uiSleepNow() {
  forced = true;
  SleepStyle st = (SleepStyle)settings().sleepStyle;
  apply(st == SleepStyle::Off && !(anyPrinting() && settings().stayOnPrinting) ? SleepState::Off : SleepState::Clock);
}

bool uiAsleep() { return cur != SleepState::Awake; }

void uiSleepTick() {
  SleepInput in;
  in.idleMs = lv_display_get_inactive_time(nullptr);
  in.afterSec = settings().dimAfterSec;
  in.style = (SleepStyle)settings().sleepStyle;
  in.printing = anyPrinting();
  in.stayOnPrinting = settings().stayOnPrinting;
  in.msSinceAttention = attnTick ? lv_tick_elaps(attnTick) : 0xFFFFFFFF;
  SleepState want = sleepDecide(in);
  if (forced && want == SleepState::Awake) {   // "Sleep now": stays until touched
    want = cur;
    if (cur == SleepState::Clock && in.style != SleepStyle::Clock && !(in.printing && in.stayOnPrinting) &&
        in.idleMs > kClockThenOffSec * 1000u)
      want = SleepState::Off;
  }
  apply(want);
  sleepRefreshClock(false);
}

// ------------------------------------------------------------------ start-up animation
namespace {
lv_obj_t* splash = nullptr;
uint32_t splashStart = 0;
bool splashReady = false;

void animScale(void* o, int32_t v) { lv_image_set_scale((lv_obj_t*)o, v); }
void animOpa(void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, v, 0); }
void animRot(void* o, int32_t v) { lv_arc_set_rotation((lv_obj_t*)o, v); }
void animW(void* o, int32_t v) { lv_obj_set_width((lv_obj_t*)o, v); }

void anim(lv_obj_t* o, lv_anim_exec_xcb_t cb, int32_t a, int32_t b, uint32_t ms, uint32_t delay,
          lv_anim_path_cb_t path = lv_anim_path_ease_out, int repeat = 0) {
  lv_anim_t x;
  lv_anim_init(&x);
  lv_anim_set_var(&x, o);
  lv_anim_set_exec_cb(&x, cb);
  lv_anim_set_values(&x, a, b);
  lv_anim_set_duration(&x, ms);
  lv_anim_set_delay(&x, delay);
  lv_anim_set_path_cb(&x, path);
  if (repeat) lv_anim_set_repeat_count(&x, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&x);
}
}  // namespace

void uiSplashBegin() {
  if (splash) return;
  splashStart = lv_tick_get();
  splash = lv_obj_create(lv_layer_sys());
  lv_obj_set_size(splash, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(splash, lv_color_hex(0x05070D), 0);
  lv_obj_set_style_bg_grad_color(splash, lv_color_hex(0x1A0E05), 0);
  lv_obj_set_style_bg_grad_dir(splash, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_opa(splash, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(splash, 0, 0);
  lv_obj_set_style_radius(splash, 0, 0);
  lv_obj_remove_flag(splash, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(splash, LV_OBJ_FLAG_CLICKABLE);   // nothing behind it reacts while starting

  // spinning orange ring around the logo
  lv_obj_t* ring = lv_arc_create(splash);
  lv_obj_set_size(ring, 236, 236);
  lv_arc_set_bg_angles(ring, 0, 360);
  lv_arc_set_angles(ring, 0, 90);
  lv_obj_remove_style(ring, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(ring, 4, 0);
  lv_obj_set_style_arc_color(ring, lv_color_hex(0x2A1A0C), 0);
  lv_obj_set_style_arc_width(ring, 4, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(ring, lv_color_hex(0xFF7A18), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(ring, true, LV_PART_INDICATOR);
  lv_obj_align(ring, LV_ALIGN_CENTER, 0, -50);
  anim(ring, animRot, 0, 360, 1400, 0, lv_anim_path_linear, 1);
  anim(ring, animOpa, 0, 255, 500, 0);

  // logo: grows in with a small overshoot
  lv_obj_t* logo = lv_image_create(splash);
  lv_image_set_src(logo, &img_fused_logo);
  lv_obj_set_size(logo, 200, 200);
  lv_image_set_inner_align(logo, LV_IMAGE_ALIGN_CENTER);
  lv_image_set_pivot(logo, 90, 90);
  lv_obj_align(logo, LV_ALIGN_CENTER, 0, -50);
  lv_image_set_scale(logo, 140);
  anim(logo, animScale, 140, 256, 900, 100, lv_anim_path_overshoot);
  anim(logo, animOpa, 0, 255, 600, 100);

  lv_obj_t* name = lv_label_create(splash);
  lv_label_set_text(name, "FusedCloud");
  lv_obj_set_style_text_font(name, &lv_font_montserrat_40, 0);
  lv_obj_set_style_text_color(name, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_text_letter_space(name, 2, 0);
  lv_obj_align(name, LV_ALIGN_CENTER, 0, 102);
  lv_obj_set_style_opa(name, 0, 0);
  anim(name, animOpa, 0, 255, 600, 700);

  lv_obj_t* sub = lv_label_create(splash);
  lv_label_set_text_fmt(sub, "Touch Panel  %s", kPanelFirmwareVersion);
  lv_obj_set_style_text_font(sub, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(sub, lv_color_hex(0xFFB347), 0);
  lv_obj_align(sub, LV_ALIGN_CENTER, 0, 146);
  lv_obj_set_style_opa(sub, 0, 0);
  anim(sub, animOpa, 0, 255, 500, 1100);

  // loading bar
  lv_obj_t* track = lv_obj_create(splash);
  lv_obj_set_size(track, 180, 4);
  lv_obj_set_style_bg_color(track, lv_color_hex(0x2A2A2A), 0);
  lv_obj_set_style_border_width(track, 0, 0);
  lv_obj_set_style_radius(track, 2, 0);
  lv_obj_set_style_pad_all(track, 0, 0);
  lv_obj_remove_flag(track, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_align(track, LV_ALIGN_BOTTOM_MID, 0, -40);
  lv_obj_t* bar = lv_obj_create(track);
  lv_obj_set_size(bar, 0, 4);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0xFF7A18), 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_radius(bar, 2, 0);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
  anim(bar, animW, 0, 180, 2400, 200, lv_anim_path_ease_in_out);
}

// Call when the app is ready underneath; the splash leaves after at least 2.5 s (at most 5 s).
void uiSplashReady() { splashReady = true; }

void uiSplashTick() {
  if (!splash) return;
  uint32_t t = lv_tick_elaps(splashStart);
  if ((splashReady && t > 2500) || t > 5000) {
    lv_obj_t* s = splash;
    splash = nullptr;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s);
    lv_anim_set_exec_cb(&a, animOpa);
    lv_anim_set_values(&a, 255, 0);
    lv_anim_set_duration(&a, 350);
    lv_anim_set_completed_cb(&a, [](lv_anim_t* x) { lv_obj_delete((lv_obj_t*)x->var); });
    lv_anim_start(&a);
    lv_display_trigger_activity(nullptr);   // sleep timer starts after the splash
  }
}

bool uiSplashShowing() { return splash != nullptr; }

}  // namespace ui
