// Step-by-step view of a printer task (homing, calibration, or whatever the
// printer is busy with): an animated picture of the current step on the left,
// the checklist on the right, live temperatures, driven by stg_cur.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "platform.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
enum class Art { Heat, Home, Level, Vibration, Motor, Lidar, Generic };

struct Step {
  std::string name;
  std::vector<int> stages;   // stg_cur values that mean "this step is running"
  Art art;
  bool heatStep = false;     // done when the nozzle reaches its target
  int homeAxis = 0;          // 1 = X/Y, 2 = Z: told apart by home_flag (both report stage 13)
};

struct Mon {
  lv_obj_t *root = nullptr, *artBox = nullptr, *title = nullptr, *temps = nullptr, *list = nullptr, *closeBtn = nullptr,
           *elapsed = nullptr;
  std::vector<lv_obj_t*> rowIcon, rowText, rowSpin;
  std::vector<Step> steps;
  int printer = -1, current = -1, maxReached = -1;
  Art shownArt = Art::Generic;
  bool sawBusy = false, done = false;
  uint32_t idleSince = 0, started = 0;
  lv_timer_t* timer = nullptr;
  std::vector<lv_obj_t*> artParts;
  float phase = 0;
} M;

// ---- animated pictures (simple shapes, one timer drives all)
lv_obj_t* dot(lv_obj_t* p, int x, int y, int d, lv_color_t c) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, d, d);
  lv_obj_set_pos(o, x - d / 2, y - d / 2);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  return o;
}
lv_obj_t* bar(lv_obj_t* p, int x, int y, int w, int h, lv_color_t c, int r = 4) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  return o;
}

void buildArt(Art a) {
  lv_obj_clean(M.artBox);
  M.artParts.clear();
  M.shownArt = a;
  lv_obj_t* b = M.artBox;
  lv_color_t grey = lv_color_hex(0x3a414b);
  switch (a) {
    case Art::Heat:   // nozzle with glow; [0]=glow [1]=nozzle
      bar(b, 110, 40, 120, 90, lv_color_hex(0x2c3239), 14);
      M.artParts.push_back(dot(b, 170, 175, 70, cAmber()));
      M.artParts.push_back(bar(b, 158, 130, 24, 40, lv_color_hex(0xd4a24a), 4));
      break;
    case Art::Home:   // frame; [0]=toolhead [1]=bed
      bar(b, 40, 20, 260, 6, grey);
      bar(b, 40, 20, 6, 200, grey);
      bar(b, 294, 20, 6, 200, grey);
      M.artParts.push_back(bar(b, 150, 30, 40, 44, lv_color_hex(0x5b636b), 8));
      M.artParts.push_back(bar(b, 70, 190, 200, 8, lv_color_hex(0x4b525c), 3));
      break;
    case Art::Level:  // 5x5 probe points; all parts are dots
      bar(b, 50, 30, 240, 180, lv_color_hex(0x1f2328), 10);
      for (int y = 0; y < 5; y++)
        for (int x = 0; x < 5; x++) M.artParts.push_back(dot(b, 74 + x * 48, 52 + y * 34, 12, grey));
      break;
    case Art::Vibration:   // bars that shake like a resonance sweep
    case Art::Motor:
      for (int i = 0; i < 12; i++) M.artParts.push_back(bar(b, 40 + i * 22, 120, 14, 10, a == Art::Motor ? cBlue() : cGreen(), 4));
      break;
    case Art::Lidar:  // plate + sweeping laser line
      bar(b, 50, 60, 240, 140, lv_color_hex(0x1f2328), 10);
      M.artParts.push_back(bar(b, 50, 60, 4, 140, cRed(), 2));
      break;
    case Art::Generic: {
      lv_obj_t* sp = lv_spinner_create(b);
      lv_obj_set_size(sp, 90, 90);
      lv_obj_center(sp);
      break;
    }
  }
}

void animate() {
  M.phase += 0.08f;
  float t = M.phase;
  switch (M.shownArt) {
    case Art::Heat: {
      const PrinterState& s = printers().slot(M.printer).link.state();
      float n = std::isnan(s.nozzle) ? 25 : s.nozzle;
      lv_color_t c = tempColor(n);
      lv_obj_set_style_bg_color(M.artParts[1], c, 0);
      lv_obj_set_style_bg_color(M.artParts[0], c, 0);
      int o = n < 50 ? 0 : (int)(60 + 60 * (sinf(t) + 1) / 2);
      lv_obj_set_style_bg_opa(M.artParts[0], (lv_opa_t)(o * (n > 200 ? 1.0f : n / 200)), 0);
      lv_obj_set_style_shadow_color(M.artParts[0], c, 0);
      lv_obj_set_style_shadow_width(M.artParts[0], 0 /* no shadows: costly to draw */, 0);
      lv_obj_set_style_shadow_opa(M.artParts[0], (lv_opa_t)(o / 2), 0);
      break;
    }
    case Art::Home: {   // head to the corner (x, y), then the bed rises (z)
      float k = fmodf(t * 0.25f, 3.0f);
      int hx = 150, by = 190;
      if (k < 1) hx = 150 + (int)(100 * k);
      else hx = 250;
      if (k >= 1 && k < 2) by = 190 - (int)(100 * (k - 1));
      else if (k >= 2) by = 90;
      lv_obj_set_x(M.artParts[0], hx);
      lv_obj_set_y(M.artParts[1], by);
      break;
    }
    case Art::Level: {
      int n = (int)M.artParts.size();
      int lit = (int)(t * 2) % (n + 6);
      for (int i = 0; i < n; i++) {
        int row = i / 5, col = row % 2 ? 4 - i % 5 : i % 5;   // snake order like a real probe
        int idx = row * 5 + col;
        lv_obj_set_style_bg_color(M.artParts[i], idx < lit ? cGreen() : idx == lit ? lv_color_white() : lv_color_hex(0x3a414b), 0);
      }
      break;
    }
    case Art::Vibration:
    case Art::Motor:
      for (size_t i = 0; i < M.artParts.size(); i++) {
        float amp = M.shownArt == Art::Motor ? (sinf(t * 1.7f + i * 0.9f) + 1) * 45 + 8
                                             : fabsf(sinf(t * (1 + i * 0.15f))) * 90 * (0.4f + 0.6f * fabsf(sinf(t * 0.3f))) + 6;
        lv_obj_set_height(M.artParts[i], (int)amp);
        lv_obj_set_y(M.artParts[i], 130 - (int)amp / 2);
      }
      break;
    case Art::Lidar:
      lv_obj_set_x(M.artParts[0], 50 + (int)(236 * (sinf(t * 0.6f) + 1) / 2));
      break;
    default:
      break;
  }
}

Art artForStage(int s) {
  switch (s) {
    case 1: case 9: return Art::Level;
    case 2: case 7: case 15: return Art::Heat;
    case 3: return Art::Vibration;
    case 12: case 18: return Art::Lidar;
    case 13: return Art::Home;
    case 25: case 31: return Art::Motor;
    default: return Art::Generic;
  }
}

void closeMon() {
  if (M.timer) {
    lv_timer_delete(M.timer);
    M.timer = nullptr;
  }
  if (M.root) {
    lv_obj_t* o = M.root;
    M.root = nullptr;
    lv_obj_delete_async(o);
  }
}

void tick(lv_timer_t*) {
  if (!M.root || M.printer < 0 || M.printer >= printers().count()) return;
  const PrinterState& s = printers().slot(M.printer).link.state();
  uint32_t now = uptimeSec();
  bool busy = stageIsBusy(s.stage);
  if (busy) {
    M.sawBusy = true;
    M.idleSince = 0;
  } else if (!M.idleSince) {
    M.idleSince = now;
  }
  // which step is running
  int cur = -1;
  for (size_t i = 0; i < M.steps.size(); i++)
    for (int st : M.steps[i].stages)
      if (st == s.stage) cur = (int)i;
  // homing: X/Y first, Z once the printer reports X and Y homed
  if (s.stage == 13)
    for (size_t i = 0; i < M.steps.size(); i++)
      if (M.steps[i].homeAxis == (s.homedX() && s.homedY() ? 2 : 1)) cur = (int)i;
  if (cur < 0 && !M.steps.empty() && M.steps[0].heatStep && !M.sawBusy && !std::isnan(s.nozzleTarget) && s.nozzleTarget > 0)
    cur = 0;   // heating before the first reported stage
  if (cur >= 0) M.maxReached = cur > M.maxReached ? cur : M.maxReached;
  M.current = cur;
  if (!M.done && M.sawBusy && M.idleSince && now - M.idleSince >= 3) {
    M.done = true;
    lv_label_set_text(M.title, LV_SYMBOL_OK "  Done");
    lv_obj_set_style_text_color(M.title, cGreen(), 0);
    lv_label_set_text(lv_obj_get_child(M.closeBtn, 0), "OK");
    lv_obj_set_style_bg_color(M.closeBtn, cGreen(), 0);
    beep(1);
  }
  for (size_t i = 0; i < M.steps.size(); i++) {
    bool done = M.done || (int)i < M.maxReached || ((int)i == M.maxReached && cur != (int)i && M.sawBusy);
    bool active = (int)i == cur && !M.done;
    lv_label_set_text(M.rowIcon[i], done ? LV_SYMBOL_OK : active ? "" : LV_SYMBOL_BULLET);
    lv_obj_set_style_text_color(M.rowIcon[i], done ? cGreen() : cMuted(), 0);
    setVisible(M.rowSpin[i], active);
    lv_obj_set_style_text_color(M.rowText[i], active || done ? cText() : cMuted(), 0);
  }
  Art want = M.done ? Art::Generic : cur >= 0 ? M.steps[cur].art : artForStage(s.stage);
  if (M.done && M.shownArt != Art::Generic) {
    lv_obj_clean(M.artBox);
    M.artParts.clear();
    M.shownArt = Art::Generic;
    lv_obj_t* ok = label(M.artBox, LV_SYMBOL_OK, &lv_font_montserrat_40, cGreen());
    lv_obj_center(ok);
  } else if (!M.done && want != M.shownArt) {
    buildArt(want);
  }
  char b[96];
  snprintf(b, sizeof b, "Nozzle %d/%d°C   Bed %d/%d°C", std::isnan(s.nozzle) ? 0 : (int)s.nozzle,
           std::isnan(s.nozzleTarget) ? 0 : (int)s.nozzleTarget, std::isnan(s.bed) ? 0 : (int)s.bed,
           std::isnan(s.bedTarget) ? 0 : (int)s.bedTarget);
  lv_label_set_text(M.temps, b);
  uint32_t el = now - M.started;
  lv_label_set_text_fmt(M.elapsed, "%u:%02u elapsed", (unsigned)(el / 60), (unsigned)(el % 60));
}

void animTick(lv_timer_t*) {
  if (M.root && !M.artParts.empty()) animate();
}

void openMon(const std::string& title, const std::vector<Step>& steps) {
  closeMon();
  M = Mon();
  M.printer = printers().activeIndex();
  M.steps = steps;
  M.started = uptimeSec();
  M.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(M.root, 800, 480);
  lv_obj_set_style_bg_color(M.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(M.root, LV_OPA_70, 0);
  lv_obj_set_style_border_width(M.root, 0, 0);
  lv_obj_set_style_radius(M.root, 0, 0);
  lv_obj_remove_flag(M.root, LV_OBJ_FLAG_SCROLLABLE);
  static lv_timer_t* anim = nullptr;
  if (!anim) anim = lv_timer_create(animTick, 40, nullptr);
  onEvent(M.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == M.root) {
      if (M.timer) lv_timer_delete(M.timer);
      M.timer = nullptr;
      M.root = nullptr;
      M.artParts.clear();
    }
  });
  lv_obj_t* c = card(M.root, 780, 464);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 200);
  M.title = label(c, title.c_str(), &lv_font_montserrat_20, cText());
  std::string who = printers().active().cfg.name + "  •  " + prof->model;
  lv_obj_t* chip = label(c, who.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, 0, 4);
  lv_obj_t* pane = lv_obj_create(c);
  lv_obj_set_size(pane, 360, 300);
  lv_obj_align(pane, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_style_bg_color(pane, lv_color_hex(0x15181c), 0);
  lv_obj_set_style_border_width(pane, 0, 0);
  lv_obj_set_style_radius(pane, 16, 0);
  lv_obj_set_style_pad_all(pane, 10, 0);
  lv_obj_remove_flag(pane, LV_OBJ_FLAG_SCROLLABLE);
  M.artBox = box(pane, 340, 240);
  M.temps = label(pane, "", &lv_font_montserrat_14, cText());
  lv_obj_align(M.temps, LV_ALIGN_BOTTOM_MID, 0, 0);
  M.list = box(c, 380, 300);
  lv_obj_align(M.list, LV_ALIGN_TOP_RIGHT, 0, 40);
  lv_obj_set_flex_flow(M.list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(M.list, 4, 0);
  lv_obj_add_flag(M.list, LV_OBJ_FLAG_SCROLLABLE);
  for (const Step& st : steps) {
    lv_obj_t* r = box(M.list, 370, 44);
    lv_obj_t* ic = label(r, LV_SYMBOL_BULLET, &lv_font_montserrat_20, cMuted());
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 4, 0);
    lv_obj_t* sp = lv_spinner_create(r);
    lv_obj_set_size(sp, 24, 24);
    lv_obj_set_style_arc_width(sp, 4, 0);
    lv_obj_set_style_arc_width(sp, 4, LV_PART_INDICATOR);
    lv_obj_align(sp, LV_ALIGN_LEFT_MID, 0, 0);
    setVisible(sp, false);
    lv_obj_t* t = label(r, st.name.c_str(), &lv_font_montserrat_16, cMuted());
    lv_obj_set_width(t, 320);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 40, 0);
    M.rowIcon.push_back(ic);
    M.rowSpin.push_back(sp);
    M.rowText.push_back(t);
  }
  M.elapsed = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(M.elapsed, LV_ALIGN_BOTTOM_LEFT, 0, -16);
  M.closeBtn = button(c, "Hide", cCard2(), 150, 52);
  lv_obj_align(M.closeBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(M.closeBtn, [] { closeMon(); });
  buildArt(steps.empty() ? Art::Generic : steps[0].art);
  M.timer = lv_timer_create(tick, 250, nullptr);
  tick(nullptr);
}
}  // namespace

// Home: heat first on nozzle-probing printers (X1 / H2 / X2), then XY, then Z.
void actionMonitorHome() {
  std::vector<Step> steps;
  if (homeHeatC(prof->model) > 0)
    steps.push_back({"Heat the nozzle to " + std::to_string(homeHeatC(prof->model)) + "°C (it touches the bed to find Z)", {7}, Art::Heat, true});
  steps.push_back({"Home X and Y (toolhead to its corner)", {}, Art::Home, false, 1});
  steps.push_back({"Home Z (bed / nozzle find zero)", {}, Art::Home, false, 2});
  openMon("Homing", steps);
}

// Calibration in the order the printer runs it.
void actionMonitorCalibration(bool lidar, bool vibration, bool bed, bool motor) {
  std::vector<Step> steps;
  steps.push_back({"Home all axes", {13}, Art::Home});
  if (bed || lidar) steps.push_back({"Heat the bed", {2}, Art::Heat});
  if (lidar) steps.push_back({"Calibrate the micro lidar", {12, 18}, Art::Lidar});
  if (bed) steps.push_back({"Auto bed leveling (probing the plate)", {1, 9}, Art::Level});
  if (vibration) steps.push_back({"Vibration compensation (resonance sweep)", {3}, Art::Vibration});
  if (motor) steps.push_back({"Motor noise cancellation", {25, 31}, Art::Motor});
  openMon("Calibrating", steps);
}

// Whatever the printer is busy with now (tap the busy strip on Home).
void actionMonitorOpenCurrent() {
  const PrinterState& s = st();
  if (s.stage == 13) { actionMonitorHome(); return; }
  if (s.stage == 1 || s.stage == 3 || s.stage == 12 || s.stage == 25 || s.stage == 2) {
    actionMonitorCalibration(hasMicroLidar(prof->model), true, true, false);
    return;
  }
  if (s.stage == 22 || s.stage == 24) {
    filamentAnimOpen(printers().activeIndex(), s.stage == 22 ? 255 : (s.amsTrayTarget >= 0 ? s.amsTrayTarget : 0), 220);
    return;
  }
  const char* t = stageText(s.stage);
  openMon(t ? t : "Working", {{t ? t : "Working", {s.stage}, artForStage(s.stage)}});
}

}  // namespace ui
