// Numpad (exact temperatures and other numbers), hex pad and a custom colour
// picker (hue / saturation / brightness + hex). Shared by every page.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "ui_internal.h"

namespace ui {
namespace {
lv_obj_t* overlay() {
  lv_obj_t* s = lv_obj_create(lv_layer_top());
  lv_obj_set_size(s, 800, 480);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_70, 0);
  lv_obj_set_style_border_width(s, 0, 0);
  lv_obj_set_style_radius(s, 0, 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

void shake(lv_obj_t* o) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, [](void* v, int32_t x) { lv_obj_set_style_translate_x((lv_obj_t*)v, x, 0); });
  lv_anim_set_values(&a, -10, 10);
  lv_anim_set_duration(&a, 60);
  lv_anim_set_playback_duration(&a, 60);
  lv_anim_set_repeat_count(&a, 3);
  lv_anim_set_deleted_cb(&a, [](lv_anim_t* an) { lv_obj_set_style_translate_x((lv_obj_t*)an->var, 0, 0); });
  lv_anim_start(&a);
}

lv_obj_t* keypad(lv_obj_t* parent, const char** map, int w, int h) {
  lv_obj_t* pad = lv_buttonmatrix_create(parent);
  lv_buttonmatrix_set_map(pad, map);
  lv_obj_set_size(pad, w, h);
  lv_obj_set_style_bg_opa(pad, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(pad, 0, 0);
  lv_obj_set_style_pad_all(pad, 0, 0);
  lv_obj_set_style_pad_gap(pad, 8, 0);
  lv_obj_set_style_bg_color(pad, cCard2(), LV_PART_ITEMS);
  lv_obj_set_style_text_font(pad, &lv_font_montserrat_28, LV_PART_ITEMS);
  lv_obj_set_style_text_color(pad, cText(), LV_PART_ITEMS);
  lv_obj_set_style_radius(pad, 12, LV_PART_ITEMS);
  return pad;
}

struct PadState {
  std::string entry;
  int minV, maxV;
  std::string unit;
  lv_obj_t *display, *hint, *setBtn, *root;
  std::function<void(int)> done;
};
}  // namespace

void numpadDialog(const char* title, const char* unit, int current, int minV, int maxV, const std::vector<int>& presets,
                  std::function<void(int)> onDone) {
  auto* ps = new PadState();
  ps->minV = minV;
  ps->maxV = maxV;
  ps->unit = unit ? unit : "";
  ps->done = std::move(onDone);
  ps->root = overlay();
  onEvent(ps->root, LV_EVENT_DELETE, [ps](lv_event_t*) { delete ps; });
  lv_obj_t* c = card(ps->root, 600, 452);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 150);
  label(c, title, &lv_font_montserrat_20, cText());

  lv_obj_t* disp = lv_obj_create(c);
  lv_obj_set_size(disp, 250, 86);
  lv_obj_align(disp, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_style_bg_color(disp, cCard2(), 0);
  lv_obj_set_style_border_width(disp, 2, 0);
  lv_obj_set_style_border_color(disp, cBlue(), 0);
  lv_obj_set_style_radius(disp, 14, 0);
  lv_obj_remove_flag(disp, LV_OBJ_FLAG_SCROLLABLE);
  ps->display = label(disp, "", &lv_font_montserrat_40, cText());
  lv_obj_align(ps->display, LV_ALIGN_RIGHT_MID, 0, 0);
  char b[64];
  snprintf(b, sizeof b, "Range %d-%d%s  •  0 = off", minV, maxV, ps->unit.c_str());
  ps->hint = label(c, b, &lv_font_montserrat_14, cMuted());
  lv_obj_align(ps->hint, LV_ALIGN_TOP_LEFT, 0, 130);
  snprintf(b, sizeof b, "Now: %d%s", current, ps->unit.c_str());
  lv_obj_t* now = label(c, b, &lv_font_montserrat_14, cMuted());
  lv_obj_align(now, LV_ALIGN_TOP_LEFT, 0, 152);

  // presets
  lv_obj_t* pr = box(c, 250, 200);
  lv_obj_align(pr, LV_ALIGN_TOP_LEFT, 0, 180);
  lv_obj_set_flex_flow(pr, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(pr, 8, 0);
  auto render = [ps]() {
    std::string t = ps->entry.empty() ? "0" : ps->entry;
    lv_label_set_text(ps->display, (t + ps->unit).c_str());
    int v = atoi(t.c_str());
    bool ok = v == 0 || (v >= ps->minV && v <= ps->maxV);   // 0 = off
    lv_obj_set_style_text_color(ps->display, ok ? cText() : cRed(), 0);
    setEnabled(ps->setBtn, ok);
  };
  for (int p : presets) {
    if (p > maxV) continue;
    snprintf(b, sizeof b, "%d%s", p, ps->unit.c_str());
    lv_obj_t* pb = button(pr, b, cCard2(), 76, 48, &lv_font_montserrat_16);
    onClick(pb, [ps, p, render] {
      ps->entry = std::to_string(p);
      render();
    });
  }

  static const char* map[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", "C", "0", LV_SYMBOL_BACKSPACE, ""};
  lv_obj_t* pad = keypad(c, map, 300, 300);
  lv_obj_align(pad, LV_ALIGN_TOP_RIGHT, 0, 36);
  onEvent(pad, LV_EVENT_VALUE_CHANGED, [ps, pad, render](lv_event_t*) {
    const char* t = lv_buttonmatrix_get_button_text(pad, lv_buttonmatrix_get_selected_button(pad));
    if (!t) return;
    if (!strcmp(t, "C")) ps->entry.clear();
    else if (!strcmp(t, LV_SYMBOL_BACKSPACE)) { if (!ps->entry.empty()) ps->entry.pop_back(); }
    else if (ps->entry.size() < 4) {
      if (ps->entry == "0") ps->entry.clear();
      ps->entry += t;
    }
    render();
  });

  lv_obj_t* cancel = button(c, "Cancel", cCard2(), 140, 56);
  lv_obj_align(cancel, LV_ALIGN_BOTTOM_RIGHT, -156, 0);
  lv_obj_t* root = ps->root;
  onClick(cancel, [root] { lv_obj_delete_async(root); });
  ps->setBtn = button(c, LV_SYMBOL_OK "  Set", cGreen(), 140, 56);
  lv_obj_align(ps->setBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(ps->setBtn, [ps, disp] {
    int v = atoi(ps->entry.empty() ? "0" : ps->entry.c_str());
    if (v != 0 && (v < ps->minV || v > ps->maxV)) {
      shake(disp);
      return;
    }
    auto done = ps->done;
    lv_obj_delete_async(ps->root);
    done(v);
  });
  ps->entry = current > 0 ? std::to_string(current) : "";
  render();
}

// ---------------------------------------------------------------- colour picker
namespace {
struct ColorState {
  int h = 0, s = 100, v = 100;
  std::string exact;   // typed/initial hex, kept as-is until a slider moves (HSV round-trip is lossy)
  lv_obj_t *root, *preview, *hexLbl, *sl[3], *vals[3];
  std::function<void(const std::string&)> done;
};
std::vector<std::string> recentColors;

std::string toHex(lv_color_t c) {
  char b[8];
  snprintf(b, sizeof b, "%02X%02X%02X", c.red, c.green, c.blue);
  return b;
}

void colorRefresh(ColorState* cs) {
  lv_color_t c = cs->exact.size() == 6 ? lv_color_hex((uint32_t)strtoul(cs->exact.c_str(), nullptr, 16))
                                       : lv_color_hsv_to_rgb((uint16_t)cs->h, (uint8_t)cs->s, (uint8_t)cs->v);
  lv_obj_set_style_bg_color(cs->preview, c, 0);
  lv_label_set_text(cs->hexLbl, ("#" + toHex(c)).c_str());
  // slider tracks follow the colour so the choice is visible while dragging
  lv_obj_set_style_bg_color(cs->sl[0], lv_color_hsv_to_rgb((uint16_t)cs->h, 100, 100), LV_PART_KNOB);
  lv_obj_set_style_bg_color(cs->sl[1], c, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(cs->sl[2], c, LV_PART_INDICATOR);
  lv_label_set_text_fmt(cs->vals[0], "%d°", cs->h);
  lv_label_set_text_fmt(cs->vals[1], "%d%%", cs->s);
  lv_label_set_text_fmt(cs->vals[2], "%d%%", cs->v);
}
}  // namespace

void hexpadDialog(const std::string& current, std::function<void(const std::string&)> onDone) {
  struct HexState { std::string entry; lv_obj_t *root, *disp, *prev, *setBtn; std::function<void(const std::string&)> done; };
  auto* hs = new HexState();
  hs->done = std::move(onDone);
  hs->entry = current.substr(0, 6);
  hs->root = overlay();
  onEvent(hs->root, LV_EVENT_DELETE, [hs](lv_event_t*) { delete hs; });
  lv_obj_t* c = card(hs->root, 600, 452);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  label(c, "Colour code (hex)", &lv_font_montserrat_20, cText());
  hs->disp = label(c, "", &lv_font_montserrat_40, cText());
  lv_obj_align(hs->disp, LV_ALIGN_TOP_LEFT, 0, 50);
  hs->prev = lv_obj_create(c);
  lv_obj_set_size(hs->prev, 120, 120);
  lv_obj_align(hs->prev, LV_ALIGN_TOP_LEFT, 40, 130);
  lv_obj_set_style_radius(hs->prev, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(hs->prev, 2, 0);
  lv_obj_set_style_border_color(hs->prev, cMuted(), 0);
  static const char* map[] = {"7", "8", "9", "A", "\n", "4", "5", "6", "B", "\n", "1", "2", "3", "C", "\n",
                              "0", "F", "E", "D", "\n", LV_SYMBOL_BACKSPACE, ""};
  lv_obj_t* pad = keypad(c, map, 360, 320);
  lv_obj_align(pad, LV_ALIGN_TOP_RIGHT, 0, 36);
  auto render = [hs]() {
    std::string shown = "#" + hs->entry;
    while (shown.size() < 7) shown += "_";
    lv_label_set_text(hs->disp, shown.c_str());
    bool ok = hs->entry.size() == 6;
    if (ok) lv_obj_set_style_bg_color(hs->prev, lv_color_hex((uint32_t)strtoul(hs->entry.c_str(), nullptr, 16)), 0);
    setEnabled(hs->setBtn, ok);
  };
  onEvent(pad, LV_EVENT_VALUE_CHANGED, [hs, pad, render](lv_event_t*) {
    const char* t = lv_buttonmatrix_get_button_text(pad, lv_buttonmatrix_get_selected_button(pad));
    if (!t) return;
    if (!strcmp(t, LV_SYMBOL_BACKSPACE)) { if (!hs->entry.empty()) hs->entry.pop_back(); }
    else if (hs->entry.size() < 6) hs->entry += t;
    render();
  });
  lv_obj_t* cancel = button(c, "Cancel", cCard2(), 140, 56);
  lv_obj_align(cancel, LV_ALIGN_BOTTOM_RIGHT, -156, 0);
  lv_obj_t* root = hs->root;
  onClick(cancel, [root] { lv_obj_delete_async(root); });
  hs->setBtn = button(c, LV_SYMBOL_OK "  Use", cGreen(), 140, 56);
  lv_obj_align(hs->setBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(hs->setBtn, [hs] {
    std::string v = hs->entry;
    auto done = hs->done;
    lv_obj_delete_async(hs->root);
    done(v);
  });
  render();
}

void colorPickerDialog(const std::string& currentHex, std::function<void(const std::string&)> onDone) {
  auto* cs = new ColorState();
  cs->done = std::move(onDone);
  lv_color_t start = lv_color_hex(currentHex.size() >= 6 ? (uint32_t)strtoul(currentHex.substr(0, 6).c_str(), nullptr, 16) : 0x3B82F6);
  lv_color_hsv_t hsv = lv_color_to_hsv(start);
  cs->h = hsv.h;
  cs->s = hsv.s;
  cs->v = hsv.v;
  cs->exact = currentHex.size() >= 6 ? currentHex.substr(0, 6) : "";
  cs->root = overlay();
  onEvent(cs->root, LV_EVENT_DELETE, [cs](lv_event_t*) { delete cs; });
  lv_obj_t* c = card(cs->root, 700, 452);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 150);
  label(c, "Custom colour", &lv_font_montserrat_20, cText());
  cs->preview = lv_obj_create(c);
  lv_obj_set_size(cs->preview, 170, 170);
  lv_obj_align(cs->preview, LV_ALIGN_TOP_LEFT, 0, 44);
  lv_obj_set_style_radius(cs->preview, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(cs->preview, 3, 0);
  lv_obj_set_style_border_color(cs->preview, cMuted(), 0);
  lv_obj_set_style_shadow_width(cs->preview, 30, 0);
  lv_obj_set_style_shadow_opa(cs->preview, LV_OPA_40, 0);
  lv_obj_remove_flag(cs->preview, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* hexBtn = lv_button_create(c);
  lv_obj_set_size(hexBtn, 170, 48);
  lv_obj_align(hexBtn, LV_ALIGN_TOP_LEFT, 0, 228);
  lv_obj_set_style_bg_color(hexBtn, cCard2(), 0);
  lv_obj_set_style_shadow_width(hexBtn, 0, 0);
  cs->hexLbl = label(hexBtn, "", &lv_font_montserrat_20, cText());
  lv_obj_center(cs->hexLbl);
  onClick(hexBtn, [cs] {
    lv_color_t cc = lv_color_hsv_to_rgb((uint16_t)cs->h, (uint8_t)cs->s, (uint8_t)cs->v);
    hexpadDialog(cs->exact.size() == 6 ? cs->exact : toHex(cc), [cs](const std::string& hx) {
      cs->exact = hx;
      lv_color_hsv_t q = lv_color_to_hsv(lv_color_hex((uint32_t)strtoul(hx.c_str(), nullptr, 16)));
      cs->h = q.h; cs->s = q.s; cs->v = q.v;
      lv_slider_set_value(cs->sl[0], cs->h, LV_ANIM_ON);
      lv_slider_set_value(cs->sl[1], cs->s, LV_ANIM_ON);
      lv_slider_set_value(cs->sl[2], cs->v, LV_ANIM_ON);
      colorRefresh(cs);
    });
  });
  lv_obj_t* hl = label(c, "Tap the code to type it", &lv_font_montserrat_14, cMuted());
  lv_obj_align(hl, LV_ALIGN_TOP_LEFT, 6, 282);

  static const char* names[3] = {"Hue", "Saturation", "Brightness"};
  int maxes[3] = {359, 100, 100};
  int* vals[3] = {&cs->h, &cs->s, &cs->v};
  for (int i = 0; i < 3; i++) {
    lv_obj_t* n = label(c, names[i], &lv_font_montserrat_14, cMuted());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 196, 50 + i * 74);
    cs->vals[i] = label(c, "", &lv_font_montserrat_16, cText());
    lv_obj_align(cs->vals[i], LV_ALIGN_TOP_RIGHT, 0, 48 + i * 74);
    lv_obj_t* s = lv_slider_create(c);
    lv_obj_set_size(s, 470, 22);
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, 200, 78 + i * 74);
    lv_slider_set_range(s, 0, maxes[i]);
    lv_slider_set_value(s, *vals[i], LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, cCard2(), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 6, LV_PART_KNOB);
    cs->sl[i] = s;
    if (i == 0) {   // hue track shows the whole rainbow
      static lv_grad_dsc_t hue;
      static bool init = false;
      if (!init) {
        init = true;
        static const uint32_t cols[7] = {0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF, 0xFF0000};
        hue.stops_count = 7;
        hue.dir = LV_GRAD_DIR_HOR;
        for (int k = 0; k < 7; k++) hue.stops[k] = {lv_color_hex(cols[k]), LV_OPA_COVER, (uint8_t)(k * 255 / 6)};
      }
      lv_obj_set_style_bg_grad(s, &hue, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, LV_PART_INDICATOR);
    }
    int* target = vals[i];
    onEvent(s, LV_EVENT_VALUE_CHANGED, [cs, s, target](lv_event_t*) {
      *target = lv_slider_get_value(s);
      cs->exact.clear();
      colorRefresh(cs);
    });
  }
  // recent custom colours
  lv_obj_t* rl = label(c, "Recent", &lv_font_montserrat_14, cMuted());
  lv_obj_align(rl, LV_ALIGN_TOP_LEFT, 196, 280);
  lv_obj_t* rec = box(c, 470, 50);
  lv_obj_align(rec, LV_ALIGN_TOP_LEFT, 196, 300);
  lv_obj_set_flex_flow(rec, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(rec, 10, 0);
  for (const std::string& hx : recentColors) {
    lv_obj_t* d = lv_obj_create(rec);
    lv_obj_set_size(d, 44, 44);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, lv_color_hex((uint32_t)strtoul(hx.c_str(), nullptr, 16)), 0);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(d, LV_OBJ_FLAG_CLICKABLE);
    onClick(d, [cs, hx] {
      cs->exact = hx;
      lv_color_hsv_t q = lv_color_to_hsv(lv_color_hex((uint32_t)strtoul(hx.c_str(), nullptr, 16)));
      cs->h = q.h; cs->s = q.s; cs->v = q.v;
      for (int k = 0; k < 3; k++) lv_slider_set_value(cs->sl[k], k == 0 ? cs->h : k == 1 ? cs->s : cs->v, LV_ANIM_ON);
      colorRefresh(cs);
    });
  }
  if (recentColors.empty()) label(rec, "Colours you pick here appear here.", &lv_font_montserrat_14, cMuted());

  lv_obj_t* cancel = button(c, "Cancel", cCard2(), 140, 56);
  lv_obj_align(cancel, LV_ALIGN_BOTTOM_RIGHT, -156, 0);
  lv_obj_t* root = cs->root;
  onClick(cancel, [root] { lv_obj_delete_async(root); });
  lv_obj_t* use = button(c, LV_SYMBOL_OK "  Use colour", cGreen(), 140, 56);
  lv_obj_align(use, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(use, [cs] {
    std::string hx = cs->exact.size() == 6 ? cs->exact : toHex(lv_color_hsv_to_rgb((uint16_t)cs->h, (uint8_t)cs->s, (uint8_t)cs->v));
    for (auto it = recentColors.begin(); it != recentColors.end(); ++it)
      if (*it == hx) { recentColors.erase(it); break; }
    recentColors.insert(recentColors.begin(), hx);
    if (recentColors.size() > 8) recentColors.pop_back();
    auto done = cs->done;
    lv_obj_delete_async(cs->root);
    done(hx);
  });
  colorRefresh(cs);
}

}  // namespace ui
