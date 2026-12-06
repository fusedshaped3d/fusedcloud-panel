#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "settings.h"
#include "ui_internal.h"

namespace ui {

// Themes: all dark (the drawn printers, AMS and camera panes are dark by design).
const ThemeDef kThemes[kThemeCount] = {
  {"Midnight",   0x0E1116, 0x1A1F27, 0x252C36, 0xF1F4F8, 0x8F9AA8},
  {"Graphite",   0x121212, 0x1E1E1E, 0x2B2B2B, 0xF2F2F2, 0x9A9A9A},
  {"OLED black", 0x000000, 0x0C0E11, 0x1A1D22, 0xFFFFFF, 0x8A93A0},
  {"Ocean",      0x08131F, 0x0F2136, 0x173150, 0xEAF2FF, 0x8FA6C2},
  {"Forest",     0x0B1310, 0x14201A, 0x1E2F26, 0xEEF6F0, 0x8FA89A},
};
const AccentDef kAccents[kAccentCount] = {
  {"Blue", 0x3B82F6}, {"Bambu green", 0x00AE42}, {"Orange", 0xF97316},
  {"Purple", 0x8B5CF6}, {"Teal", 0x14B8A6}, {"Pink", 0xEC4899},
};
namespace {
uint32_t gThemeVersion = 1;
const ThemeDef& T() { return kThemes[settings().theme < kThemeCount ? settings().theme : 0]; }
}  // namespace
uint32_t themeVersion() { return gThemeVersion; }
void applyTheme(int theme, int accent) {
  if (theme >= 0 && theme < kThemeCount) settings().theme = (uint8_t)theme;
  if (accent >= 0 && accent < kAccentCount) settings().accent = (uint8_t)accent;
  settingsSave();
  gThemeVersion++;
}
bool motionOn() { return settings().motion; }

lv_color_t cBg() { return lv_color_hex(T().bg); }
lv_color_t cCard() { return lv_color_hex(T().card); }
lv_color_t cCard2() { return lv_color_hex(T().card2); }
lv_color_t cText() { return lv_color_hex(T().text); }
lv_color_t cMuted() { return lv_color_hex(T().muted); }
lv_color_t cGreen() { return lv_color_hex(0x22C55E); }
lv_color_t cBlue() { return lv_color_hex(kAccents[settings().accent < kAccentCount ? settings().accent : 0].color); }  // accent
lv_color_t cAmber() { return lv_color_hex(0xF59E0B); }
lv_color_t cRed() { return lv_color_hex(0xEF4444); }

const Profile* prof = nullptr;
const PrinterState& st() { return activePrinter().state(); }
bool online() { return activePrinter().status() == LinkStatus::Online; }

lv_obj_t* box(lv_obj_t* parent, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_pad_all(o, 0, 0);
  lv_obj_set_style_radius(o, 0, 0);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

lv_obj_t* card(lv_obj_t* parent, int w, int h) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_set_size(c, w, h);
  lv_obj_set_style_bg_color(c, cCard(), 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_radius(c, 14, 0);
  lv_obj_set_style_pad_all(c, 14, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  return l;
}

// Pressed look for anything tappable: a white outline, instantly. (It used to shrink the button with an
// animation; scaling makes LVGL render the button into a separate layer every frame - slow on this board,
// and it made taps feel laggy and the picture flicker.)
void pressFeedback(lv_obj_t* o) {
  lv_obj_set_style_outline_color(o, lv_color_white(), LV_STATE_PRESSED);
  lv_obj_set_style_outline_width(o, 2, LV_STATE_PRESSED);
  lv_obj_set_style_outline_pad(o, 0, LV_STATE_PRESSED);
}

// Empty transition descriptor: LVGL reads it without a NULL check (update_obj_state), so never pass nullptr.
const lv_style_transition_dsc_t* noTransition() {
  static const lv_style_prop_t kNoProps[] = {LV_STYLE_PROP_INV};
  static lv_style_transition_dsc_t dsc;
  static bool init = false;
  if (!init) {
    lv_style_transition_dsc_init(&dsc, kNoProps, lv_anim_path_linear, 0, 0, nullptr);
    init = true;
  }
  return &dsc;
}

// Keys (keyboard, numpad, code pad): big flat keys, instant blue on press, no press animation
// (animations redraw large areas, which on this RGB panel showed as flicker while typing).
void styleKeys(lv_obj_t* m, const lv_font_t* font) {
  lv_obj_set_style_bg_color(m, cBg(), 0);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_set_style_pad_all(m, 6, 0);
  lv_obj_set_style_pad_row(m, 6, 0);
  lv_obj_set_style_pad_column(m, 6, 0);
  lv_obj_set_style_bg_color(m, cCard2(), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, cText(), LV_PART_ITEMS);
  lv_obj_set_style_text_font(m, font, LV_PART_ITEMS);
  lv_obj_set_style_radius(m, 10, LV_PART_ITEMS);
  lv_obj_set_style_border_width(m, 0, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
  lv_obj_set_style_outline_width(m, 0, LV_PART_ITEMS | LV_STATE_FOCUS_KEY);
  lv_obj_set_style_transition(m, noTransition(), LV_PART_ITEMS);
  lv_obj_set_style_transition(m, noTransition(), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_transform_width(m, 0, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_transform_height(m, 0, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(m, cBlue(), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_text_color(m, lv_color_white(), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(m, cCard(), LV_PART_ITEMS | LV_STATE_CHECKED);   // mode keys (ABC, 1#, shift)
  lv_obj_set_style_text_color(m, cBlue(), LV_PART_ITEMS | LV_STATE_CHECKED);
}

lv_obj_t* keyboard(lv_obj_t* parent) {
  lv_obj_t* kb = lv_keyboard_create(parent);
  lv_keyboard_set_popovers(kb, false);   // the pop-up key preview redraws a big area each tap
  styleKeys(kb, &lv_font_montserrat_20);
  return kb;
}

lv_obj_t* button(lv_obj_t* parent, const char* text, lv_color_t bg, int w, int h, const lv_font_t* font) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_bg_color(b, bg, 0);
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, cCard2(), LV_STATE_DISABLED);
  lv_obj_set_style_text_color(b, cMuted(), LV_STATE_DISABLED);
  pressFeedback(b);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_center(l);
  return b;
}

lv_obj_t* segmented(lv_obj_t* parent, const char** map, int w, int h) {
  lv_obj_t* m = lv_buttonmatrix_create(parent);
  lv_buttonmatrix_set_map(m, map);
  lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  lv_buttonmatrix_set_one_checked(m, true);
  lv_buttonmatrix_set_button_ctrl(m, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
  lv_obj_set_size(m, w, h);
  lv_obj_set_style_pad_all(m, 4, 0);
  lv_obj_set_style_pad_gap(m, 4, 0);
  lv_obj_set_style_bg_color(m, cCard(), 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_set_style_radius(m, 12, 0);
  lv_obj_set_style_radius(m, 9, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(m, cBlue(), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, cMuted(), LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, cText(), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_font(m, &lv_font_montserrat_16, LV_PART_ITEMS);
  lv_obj_set_style_transition(m, noTransition(), LV_PART_ITEMS);
  lv_obj_set_style_transition(m, noTransition(), LV_PART_ITEMS | LV_STATE_PRESSED);
  return m;
}

lv_color_t trayColor(const AmsTray& t) {
  if (!t.present || t.color.size() < 6) return cCard2();
  return lv_color_hex((uint32_t)strtoul(t.color.substr(0, 6).c_str(), nullptr, 16));
}

lv_obj_t* slotChip(lv_obj_t* parent, const AmsTray& t, int w, int h, bool active, bool selected) {
  lv_obj_t* s = lv_obj_create(parent);
  lv_obj_set_size(s, w, h);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(s, 6, 0);
  lv_obj_set_style_radius(s, 10, 0);
  lv_color_t c = trayColor(t);
  lv_obj_set_style_bg_color(s, c, 0);
  lv_obj_set_style_border_width(s, selected ? 3 : (t.present ? 0 : 2), 0);
  lv_obj_set_style_border_color(s, selected ? cBlue() : cCard2(), 0);
  lv_color_t ink = (t.present && lv_color_brightness(c) > 150) ? lv_color_hex(0x111111) : cText();
  const std::string& disp = !t.subBrands.empty() ? t.subBrands : t.type;
  lv_obj_t* name = label(s, t.present ? disp.c_str() : "Empty", &lv_font_montserrat_16, t.present ? ink : cMuted());
  lv_obj_set_width(name, w - 12);
  lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 2);
  if (t.present && t.remainPct >= 0) {
    lv_obj_t* r = label(s, "", &lv_font_montserrat_14, ink);
    lv_label_set_text_fmt(r, "%d%%", t.remainPct);
    lv_obj_align(r, LV_ALIGN_BOTTOM_MID, 0, -2);
  }
  if (active) {   // the slot feeding the toolhead: spinning spool + pulsing green ring
    int d = (w < h ? w : h) * 36 / 100;
    if (d > 44) d = 44;
    lv_obj_t* sp = spoolSpin(s, d);
    lv_obj_align(sp, LV_ALIGN_CENTER, 0, 2);
    spoolSpinSet(sp, c, st().isPrinting() || st().stage == 24);
    if (!selected) {
      lv_obj_set_style_border_width(s, 3, 0);
      lv_obj_set_style_border_color(s, cGreen(), 0);
      lv_anim_t a;   // breathe the ring only, not the whole chip
      lv_anim_init(&a);
      lv_anim_set_var(&a, s);
      lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_border_opa((lv_obj_t*)o, (lv_opa_t)v, 0); });
      lv_anim_set_values(&a, 90, 255);
      lv_anim_set_duration(&a, 700);
      lv_anim_set_playback_duration(&a, 700);
      lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
      lv_anim_start(&a);
    }
  }
  return s;
}

void setEnabled(lv_obj_t* obj, bool enabled) {
  if (!obj) return;
  if (enabled) lv_obj_remove_state(obj, LV_STATE_DISABLED);
  else lv_obj_add_state(obj, LV_STATE_DISABLED);
}

void setVisible(lv_obj_t* obj, bool visible) {
  if (!obj) return;
  if (visible) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

using Fn = std::function<void(lv_event_t*)>;

void onEvent(lv_obj_t* obj, lv_event_code_t code, Fn fn) {
  Fn* f = new Fn(std::move(fn));
  lv_obj_add_event_cb(obj, [](lv_event_t* e) { (*(Fn*)lv_event_get_user_data(e))(e); }, code, f);
  lv_obj_add_event_cb(obj, [](lv_event_t* e) { delete (Fn*)lv_event_get_user_data(e); }, LV_EVENT_DELETE, f);
}

void toast(const char* text, lv_color_t color) {
  lv_obj_t* t = lv_obj_create(lv_layer_top());
  lv_obj_set_size(t, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(t, cCard2(), 0);
  lv_obj_set_style_border_color(t, color, 0);
  lv_obj_set_style_border_width(t, 2, 0);
  lv_obj_set_style_radius(t, 22, 0);
  lv_obj_set_style_pad_hor(t, 20, 0);
  lv_obj_set_style_pad_ver(t, 10, 0);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
  label(t, text, &lv_font_montserrat_16, cText());
  lv_obj_align(t, LV_ALIGN_BOTTOM_MID, kNavW / 2, -18);
  // slide up + fade in, fade out before it disappears
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, t);
  lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t*)o, v, 0); });
  lv_anim_set_values(&a, 40, 0);
  lv_anim_set_duration(&a, 220);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
  lv_obj_fade_in(t, 200, 0);
  lv_obj_fade_out(t, 300, 1900);
  lv_obj_delete_delayed(t, 2200);
}

void confirm(const char* title, const char* text, const char* okText, lv_color_t okColor, std::function<void()> onOk) {
  lv_obj_t* mb = lv_msgbox_create(nullptr);
  lv_obj_set_width(mb, 440);
  lv_obj_set_style_bg_color(mb, cCard(), 0);
  lv_obj_set_style_radius(mb, 16, 0);
  lv_obj_t* t = lv_msgbox_add_title(mb, title);
  lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
  lv_msgbox_add_text(mb, text);
  lv_obj_t* cancel = lv_msgbox_add_footer_button(mb, "Cancel");
  lv_obj_set_style_bg_color(cancel, cCard2(), 0);
  lv_obj_set_height(cancel, 52);
  lv_obj_t* ok = lv_msgbox_add_footer_button(mb, okText);
  lv_obj_set_style_bg_color(ok, okColor, 0);
  lv_obj_set_height(ok, 52);
  // Close asynchronously and copy the action first: closing deletes the button
  // (and this lambda) while its click event is still running.
  onClick(cancel, [mb] { lv_msgbox_close_async(mb); });
  onClick(ok, [mb, onOk] {
    std::function<void()> action = onOk;
    lv_msgbox_close_async(mb);
    action();
  });
}

bool send(const std::string& json, const char* okToast) {
  if (!online()) {
    toast(LV_SYMBOL_WARNING "  Printer not connected", cRed());
    return false;
  }
  if (!activePrinter().send(json)) {
    if (activePrinter().isKlipper() && !activePrinter().lastError().empty())   // e.g. a Bambu-only feature
      toast((LV_SYMBOL_WARNING "  " + activePrinter().lastError()).c_str(), cAmber());
    else
      toast(LV_SYMBOL_WARNING "  Send failed, retrying connection", cRed());
    return false;
  }
  if (okToast) toast(okToast, cGreen());
  return true;
}

std::string fmtTemp(float v) {
  if (std::isnan(v)) return "--";
  char b[16];
  snprintf(b, sizeof b, "%d°C", (int)lroundf(v));
  return b;
}

std::string fmtTempPair(float v, float target) {
  if (std::isnan(v)) return "--";
  if (std::isnan(target) || target <= 0) return fmtTemp(v);
  char b[24];
  snprintf(b, sizeof b, "%d / %d°C", (int)lroundf(v), (int)lroundf(target));
  return b;
}

std::string fmtDuration(int m) {
  if (m < 0) return "--";
  char b[24];
  if (m >= 60) snprintf(b, sizeof b, "%dh %02dm", m / 60, m % 60);
  else snprintf(b, sizeof b, "%dm", m);
  return b;
}

int defaultNozzleTemp(const std::string& t) {
  if (t.rfind("PETG", 0) == 0) return 250;
  if (t.rfind("ABS", 0) == 0 || t.rfind("ASA", 0) == 0) return 260;
  if (t.rfind("TPU", 0) == 0) return 230;
  if (t.rfind("PA", 0) == 0 || t.rfind("PC", 0) == 0) return 280;
  return 220;  // PLA and unknown
}

}  // namespace ui
