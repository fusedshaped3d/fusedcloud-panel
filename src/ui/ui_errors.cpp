// Error / attention screen: why the printer stopped, in plain words, what to
// do, the HMS codes with a QR code to Bambu's fix guide, and the actions.
#include <cmath>
#include <cstdio>

#include "hms.h"
#include "ui_internal.h"

namespace ui {
namespace {
lv_obj_t* errObj = nullptr;
int errPrinter = -1;
std::string errSig;

std::string signature(const PrinterState& s) {
  std::string sig = s.gcodeState + "/" + std::to_string(s.stage) + "/" + std::to_string(s.printError);
  for (const std::string& h : s.hms) sig += "/" + h;
  return sig;
}

lv_obj_t* actionButton(lv_obj_t* row, const char* text, lv_color_t bg, std::function<void()> fn) {
  lv_obj_t* b = button(row, text, bg, LV_SIZE_CONTENT, 56, &lv_font_montserrat_16);
  lv_obj_set_style_pad_hor(b, 18, 0);
  lv_obj_set_style_min_width(b, 120, 0);
  onClick(b, fn);
  return b;
}

void closeErr() {
  if (!errObj) return;
  lv_obj_t* o = errObj;
  errObj = nullptr;
  lv_obj_delete_async(o);
}
}  // namespace

bool errorDialogOpen() { return errObj != nullptr; }

bool printerNeedsAttention(const PrinterState& s) {
  if (s.klipper.isKlipper) {
    bool severe = false;
    return !klipperAlertText(s, severe).empty() && severe;
  }
  return (s.job() == JobState::Paused && (stageNeedsUser(s.stage) || !s.hms.empty())) || !s.hms.empty() ||
         (s.printError != 0 && s.isPrinting());
}

void errorDialog(int printerIndex) {
  if (printerIndex < 0 || printerIndex >= printers().count()) return;
  PrinterSlot& slot = printers().slot(printerIndex);
  const PrinterState& s = slot.link.state();
  if (s.klipper.isKlipper) {   // Klipper alerts and their fixes live in the Klipper centre
    if (!klipperCenterOpen()) klipperCenter(printerIndex, 0);
    return;
  }
  closeErr();
  errPrinter = printerIndex;
  errSig = signature(s);

  bool paused = s.job() == JobState::Paused;
  PauseReason why = pauseReason(paused ? s.stage : -1, s.printError);
  std::vector<HmsInfo> hms;
  for (const std::string& h : s.hms) hms.push_back(decodeHms(h));
  int worst = 4;
  for (const HmsInfo& h : hms) worst = h.severity < worst ? h.severity : worst;
  std::string title = paused && why.known ? why.title : !hms.empty() ? hms[0].title : why.title;
  std::string fix = paused && why.known ? why.fix : !hms.empty() ? hms[0].fix : why.fix;
  uint8_t actions = paused && why.known ? why.actions : 0;
  for (const HmsInfo& h : hms) actions |= h.actions;
  if (!paused) actions &= (uint8_t)~ActResume;
  if (!s.isPrinting()) actions &= (uint8_t)~ActStop;
  lv_color_t tone = (worst <= 2 || s.printError) ? cRed() : cAmber();

  errObj = lv_obj_create(lv_layer_top());
  lv_obj_set_size(errObj, 800, 480);
  lv_obj_set_style_bg_color(errObj, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(errObj, LV_OPA_70, 0);
  lv_obj_set_style_border_width(errObj, 0, 0);
  lv_obj_set_style_radius(errObj, 0, 0);
  lv_obj_remove_flag(errObj, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(errObj, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == errObj) errObj = nullptr;
  });

  lv_obj_t* c = card(errObj, 740, 440);
  lv_obj_center(c);
  lv_obj_set_style_border_width(c, 3, 0);
  lv_obj_set_style_border_color(c, tone, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  // slide up + fade in
  lv_obj_set_style_translate_y(c, 30, 0);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, c);
  lv_anim_set_values(&a, 30, 0);
  lv_anim_set_duration(&a, 260);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t*)o, v, 0); });
  lv_anim_start(&a);
  fadeIn(c, 220);

  // ---- header
  lv_obj_t* icon = label(c, LV_SYMBOL_WARNING, &lv_font_montserrat_40, tone);
  lv_obj_align(icon, LV_ALIGN_TOP_LEFT, 0, 0);
  pulse(icon, true, 1100);
  lv_obj_t* t = label(c, title.c_str(), &lv_font_montserrat_28, cText());
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_width(t, 430);
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 58, 2);
  std::string who = slot.cfg.name + "  •  " + slot.cfg.model;
  lv_obj_t* chip = label(c, who.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_set_style_bg_color(chip, cCard2(), 0);
  lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(chip, 12, 0);
  lv_obj_set_style_pad_hor(chip, 10, 0);
  lv_obj_set_style_pad_ver(chip, 5, 0);
  lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, 0, 6);
  if (s.isPrinting() && !s.file.empty()) {
    char job[120];
    snprintf(job, sizeof job, "%s  •  %d%%  •  layer %d/%d", s.file.c_str(), s.progress < 0 ? 0 : s.progress,
             s.layer < 0 ? 0 : s.layer, s.totalLayers < 0 ? 0 : s.totalLayers);
    lv_obj_t* j = label(c, job, &lv_font_montserrat_14, cMuted());
    lv_label_set_long_mode(j, LV_LABEL_LONG_DOT);
    lv_obj_set_width(j, 480);
    lv_obj_align(j, LV_ALIGN_TOP_LEFT, 58, 38);
  }

  // ---- left: what to do + HMS list
  const int lw = hms.empty() ? 690 : 500;
  lv_obj_t* body = box(c, lw, 270);
  lv_obj_align(body, LV_ALIGN_TOP_LEFT, 0, 70);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(body, 8, 0);
  lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  label(body, "What to do", &lv_font_montserrat_14, cMuted());
  lv_obj_t* f = label(body, fix.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_set_width(f, lw - 10);
  lv_label_set_long_mode(f, LV_LABEL_LONG_WRAP);
  if (!hms.empty()) {
    lv_obj_t* gap = box(body, 10, 4);
    (void)gap;
    label(body, "Printer messages (HMS)", &lv_font_montserrat_14, cMuted());
  }
  for (const HmsInfo& h : hms) {
    lv_obj_t* row = lv_obj_create(body);
    lv_obj_set_size(row, lw - 10, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(row, cCard2(), 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_radius(row, 10, 0);
    lv_obj_set_style_pad_all(row, 10, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* sev = label(row, hmsSeverityName(h.severity), &lv_font_montserrat_14, lv_color_white());
    lv_obj_set_style_bg_color(sev, h.severity <= 2 ? cRed() : h.severity == 3 ? cAmber() : cBlue(), 0);
    lv_obj_set_style_bg_opa(sev, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(sev, 8, 0);
    lv_obj_set_style_pad_hor(sev, 8, 0);
    lv_obj_set_style_pad_ver(sev, 2, 0);
    lv_obj_t* ht = label(row, h.title.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_set_width(ht, lw - 140);
    lv_label_set_long_mode(ht, LV_LABEL_LONG_WRAP);
    lv_obj_align(ht, LV_ALIGN_TOP_LEFT, 92, 0);
    std::string meta = h.moduleName + "  •  " + h.code;
    lv_obj_t* hc = label(row, meta.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_align_to(hc, ht, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 4);
  }

  // ---- right: QR to the fix guide
  if (!hms.empty()) {
    lv_obj_t* qbox = lv_obj_create(c);
    lv_obj_set_size(qbox, 190, 262);
    lv_obj_align(qbox, LV_ALIGN_TOP_RIGHT, 0, 70);
    lv_obj_set_style_bg_color(qbox, cCard2(), 0);
    lv_obj_set_style_border_width(qbox, 0, 0);
    lv_obj_set_style_radius(qbox, 12, 0);
    lv_obj_remove_flag(qbox, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* q = lv_qrcode_create(qbox);
    lv_qrcode_set_size(q, 140);
    lv_qrcode_set_dark_color(q, lv_color_black());
    lv_qrcode_set_light_color(q, lv_color_white());
    lv_qrcode_update(q, hms[0].url.c_str(), (uint32_t)hms[0].url.size());
    lv_obj_set_style_border_color(q, lv_color_white(), 0);
    lv_obj_set_style_border_width(q, 6, 0);
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t* ql = label(qbox, "Scan for Bambu's\nfix guide", &lv_font_montserrat_14, cMuted());
    lv_obj_set_style_text_align(ql, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(ql, LV_ALIGN_BOTTOM_MID, 0, 0);
  }

  // ---- actions
  lv_obj_t* row = box(c, 700, 56);
  lv_obj_align(row, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(row, 10, 0);
  int idx = printerIndex;
  actionButton(row, "Later", cCard2(), [] { closeErr(); });
  if (actions & ActStop)
    actionButton(row, LV_SYMBOL_STOP "  Stop", cRed(), [idx] {
      confirm("Stop print?", "The print is cancelled and cannot be resumed.", "Stop", cRed(), [idx] {
        PrinterLink& l = printers().slot(idx).link;
        l.send(l.cmd().stop());
        closeErr();
        toast("Print stopped", cRed());
      });
    });
  if (actions & ActColdPull)
    actionButton(row, LV_SYMBOL_SETTINGS "  Cold pull", cCard2(), [idx] {
      closeErr();
      printers().setActive(idx);
      goTo(Page::Tools);
      toolsWizardStart(1);
    });
  if (actions & ActLoadFilament)
    actionButton(row, LV_SYMBOL_DOWNLOAD "  Load filament", cBlue(), [idx] {
      closeErr();
      printers().setActive(idx);
      openFilament();
    });
  if (actions & ActResume)
    actionButton(row, LV_SYMBOL_PLAY "  Resume", cGreen(), [idx] {
      PrinterLink& l = printers().slot(idx).link;
      if (!l.state().hms.empty() || l.state().printError) l.send(l.cmd().cleanPrintError(l.state().printError));
      l.send(l.cmd().resume());
      closeErr();
      toast("Resuming", cGreen());
    });
}

// Keep the dialog in step with the printer: close when the problem is gone,
// rebuild when it changes.
void errorDialogRefresh() {
  if (!errObj || errPrinter < 0 || errPrinter >= printers().count()) return;
  const PrinterState& s = printers().slot(errPrinter).link.state();
  if (!printerNeedsAttention(s)) {
    closeErr();
    return;
  }
  if (signature(s) != errSig) errorDialog(errPrinter);
}

}  // namespace ui
