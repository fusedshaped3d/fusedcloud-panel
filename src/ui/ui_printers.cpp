// Printer switcher (tap the printer name) and Add / Edit printer screen.
#include <cstdio>

#include "platform.h"
#include "ui.h"
#include "ui_internal.h"

#ifndef BAMBU_ONLY
#define BAMBU_ONLY 0
#endif

namespace ui {
int gNewPrinterKind = -1;
namespace {

// ================================================================ switcher
struct MiniCard { lv_obj_t *card, *state, *bar, *detail; };
lv_obj_t* switcher = nullptr;
std::vector<MiniCard> minis;

const char* jobText(const PrinterSlot& s, lv_color_t& color) {
  if (s.link.status() == LinkStatus::AuthFailed) { color = cRed(); return "Access code?"; }
  if (s.link.status() != LinkStatus::Online) { color = cCard2(); return "Offline"; }
  PrinterState& st = const_cast<PrinterSlot&>(s).link.state();
  switch (st.job()) {
    case JobState::Running: color = cGreen(); return "Printing";
    case JobState::Paused: color = cAmber(); return "Paused";
    case JobState::Prepare: color = cGreen(); return "Preparing";
    case JobState::Finished: color = cBlue(); return "Finished";
    case JobState::Failed: color = cRed(); return "Failed";
    default: color = cBlue(); return "Idle";
  }
}

void closeSwitcher() {
  // async: this is usually called from a click handler of a child object
  if (switcher) lv_obj_delete_async(switcher);
  switcher = nullptr;
  minis.clear();
}

lv_obj_t* scrimLayer() {
  lv_obj_t* s = lv_obj_create(lv_layer_top());
  lv_obj_set_size(s, 800, 480);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_70, 0);
  lv_obj_set_style_border_width(s, 0, 0);
  lv_obj_set_style_radius(s, 0, 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

// ================================================================ editor
lv_obj_t* editor = nullptr;
lv_obj_t *edName, *edHost, *edSerial, *edCode, *edModel, *edError, *edKb, *edForm, *edFound;
int editIndex = -1;
uint32_t foundShown = 0;
const char* kModelOptions = "Auto (from serial)\nA1 mini\nA1\nA2L\nP1P\nP1S\nP2S\nX1C\nX1E\nX2D\nH2D\nH2D Pro\nH2S\nH2C";
const char* kKlipperModels = "Fused OS\nKlipper";
lv_obj_t *edKind = nullptr, *edSerialLbl = nullptr, *edCodeLbl = nullptr, *edPair = nullptr, *edBambuHint = nullptr;
bool edKlipper = false;

// Bambu: serial + 8-character access code. Klipper (Moonraker): port + optional API key.
void setKindUi(bool klipper) {
  edKlipper = klipper;
  lv_label_set_text(edSerialLbl, klipper ? "Port" : "Serial");
  lv_textarea_set_placeholder_text(edSerial, klipper ? "7125 (Moonraker)" : "Settings > Device");
  lv_label_set_text(edCodeLbl, klipper ? "API key" : "Access code");
  lv_textarea_set_placeholder_text(edCode, klipper ? "optional (Moonraker API key)" : "8 characters (Settings > WLAN)");
  lv_dropdown_set_options(edModel, klipper ? kKlipperModels : kModelOptions);
  if (edPair) setVisible(edPair, !BAMBU_ONLY && klipper && editIndex < 0);
  if (edBambuHint) setVisible(edBambuHint, !klipper);
}

lv_obj_t* lastFieldLabel = nullptr;
lv_obj_t* field(lv_obj_t* parent, const char* name, const char* placeholder, int y) {
  lv_obj_t* l = label(parent, name, &lv_font_montserrat_14, cMuted());
  lastFieldLabel = l;
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, y + 14);
  lv_obj_t* ta = lv_textarea_create(parent);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_placeholder_text(ta, placeholder);
  lv_obj_set_size(ta, 300, 46);
  lv_obj_align(ta, LV_ALIGN_TOP_LEFT, 110, y);
  lv_obj_set_style_bg_color(ta, cCard2(), 0);
  lv_obj_set_style_border_width(ta, 0, 0);
  lv_obj_set_style_text_font(ta, &lv_font_montserrat_16, 0);
  onEvent(ta, LV_EVENT_FOCUSED, [ta](lv_event_t*) {
    lv_keyboard_set_textarea(edKb, ta);
    setVisible(edKb, true);
    lv_obj_set_height(edForm, 480 - 64 - 200);
    lv_obj_scroll_to_view(ta, LV_ANIM_OFF);
  });
  return ta;
}

void hideKeyboard() {
  setVisible(edKb, false);
  lv_obj_set_height(edForm, 480 - 64 - 12);
}

void closeEditor() {
  if (editor) lv_obj_delete_async(editor);
  editor = nullptr;
  edPair = edBambuHint = nullptr;
}

void fillFromDiscovery(const DiscoveredPrinter& d) {
  lv_textarea_set_text(edName, d.name.empty() ? d.serial.c_str() : d.name.c_str());
  lv_textarea_set_text(edHost, d.ip.c_str());
  lv_textarea_set_text(edSerial, d.serial.c_str());
  if (!d.model.empty()) {
    int idx = lv_dropdown_get_option_index(edModel, d.model.c_str());
    if (idx >= 0) lv_dropdown_set_selected(edModel, idx);
  }
  lv_label_set_text(edError, "Now type the 8-character access code (printer screen: Settings > WLAN).");
  lv_obj_set_style_text_color(edError, cBlue(), 0);
  lv_obj_send_event(edCode, LV_EVENT_FOCUSED, nullptr);
  lv_obj_add_state(edCode, LV_STATE_FOCUSED);
}

void renderFound() {
  lv_obj_clean(edFound);
  auto list = printers().discovered(uptimeSec());
  if (list.empty()) {
    lv_obj_t* sp = lv_spinner_create(edFound);
    lv_obj_set_size(sp, 40, 40);
    lv_obj_t* t = label(edFound, "Searching the network...\nThe printer must be on the same Wi-Fi with LAN Only + Developer "
                                 "Mode on. You can also type the details.",
                        &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(t, 300);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    return;
  }
  for (const SeenPrinter& sp : list) {
    lv_obj_t* b = lv_button_create(edFound);
    lv_obj_set_size(b, 316, 64);
    lv_obj_set_style_bg_color(b, cCard2(), 0);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* n = label(b, sp.info.name.empty() ? sp.info.serial.c_str() : sp.info.name.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 0);
    std::string sub = (sp.info.model.empty() ? sp.info.modelCode : sp.info.model) + "  •  " + sp.info.ip;
    lv_obj_t* s = label(b, sub.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t* plus = label(b, LV_SYMBOL_PLUS, &lv_font_montserrat_20, cBlue());
    lv_obj_align(plus, LV_ALIGN_RIGHT_MID, 0, 0);
    DiscoveredPrinter d = sp.info;
    onClick(b, [d] { fillFromDiscovery(d); });
  }
}

}  // namespace

// ---------------------------------------------------------------- switcher
void showPrinterSwitcher() {
  closeSwitcher();
  switcher = scrimLayer();
  lv_obj_add_flag(switcher, LV_OBJ_FLAG_CLICKABLE);
  onEvent(switcher, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == switcher) {
      switcher = nullptr;
      minis.clear();
    }
  });
  lv_obj_t* panel = card(switcher, 660, 430);
  lv_obj_center(panel);
  lv_obj_t* t = label(panel, "Printers", &lv_font_montserrat_20, cText());
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 6);
  lv_obj_t* x = button(panel, LV_SYMBOL_CLOSE, cCard2(), 52, 44);
  lv_obj_align(x, LV_ALIGN_TOP_RIGHT, 0, 0);
  onClick(x, [] { closeSwitcher(); });

  lv_obj_t* grid = box(panel, 632, 360);
  lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(grid, 12, 0);
  Printers& ps = printers();
  for (int i = 0; i < ps.count(); i++) {
    PrinterSlot& slot = ps.slot(i);
    lv_obj_t* c = lv_button_create(grid);
    lv_obj_set_size(c, 310, 168);
    lv_obj_set_style_bg_color(c, cCard2(), 0);
    lv_obj_set_style_radius(c, 14, 0);
    lv_obj_set_style_shadow_width(c, 0, 0);
    lv_obj_set_style_border_color(c, cBlue(), 0);
    lv_obj_set_style_border_width(c, i == ps.activeIndex() ? 3 : 0, 0);
    lv_obj_set_style_pad_all(c, 14, 0);
    lv_obj_t* n = label(c, slot.cfg.name.c_str(), &lv_font_montserrat_20, cText());
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_width(n, 220);
    std::string sub = (slot.cfg.model.empty() ? "Model?" : slot.cfg.model) + "  •  " + slot.cfg.host;
    lv_obj_t* s = label(c, sub.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, 0, 30);
    lv_obj_t* pill = lv_obj_create(c);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, 28);
    lv_obj_set_style_radius(pill, 14, 0);
    lv_obj_set_style_border_width(pill, 0, 0);
    lv_obj_set_style_pad_hor(pill, 12, 0);
    lv_obj_set_style_pad_ver(pill, 0, 0);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(pill, LV_ALIGN_TOP_LEFT, 0, 60);
    lv_obj_t* pl = label(pill, "", &lv_font_montserrat_14, lv_color_white());
    lv_obj_center(pl);
    lv_obj_t* bar = lv_bar_create(c);
    lv_obj_set_size(bar, 282, 10);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 0, -28);
    lv_obj_set_style_bg_color(bar, cCard(), 0);
    lv_obj_t* det = label(c, "", &lv_font_montserrat_14, cMuted());
    lv_obj_align(det, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t* edit = button(c, LV_SYMBOL_EDIT, cCard(), 48, 40);
    lv_obj_align(edit, LV_ALIGN_TOP_RIGHT, 0, -4);
    onClick(edit, [i] {
      closeSwitcher();
      printerEditor(i);
    });
    onClick(c, [i] {
      closeSwitcher();
      printers().setActive(i);
    });
    minis.push_back({c, pill, bar, det});
  }
  if (ps.count() < (int)kMaxPrinters) {
    lv_obj_t* add = lv_button_create(grid);
    lv_obj_set_size(add, 310, 168);
    lv_obj_set_style_bg_opa(add, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(add, 2, 0);
    lv_obj_set_style_border_color(add, cCard2(), 0);
    lv_obj_set_style_radius(add, 14, 0);
    lv_obj_set_style_shadow_width(add, 0, 0);
    lv_obj_t* p = label(add, LV_SYMBOL_PLUS, &lv_font_montserrat_28, cBlue());
    lv_obj_align(p, LV_ALIGN_CENTER, 0, -16);
    lv_obj_t* l = label(add, "Add printer", &lv_font_montserrat_16, cText());
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 22);
    onClick(add, [] {
      closeSwitcher();
      printerEditor(-1);
    });
  }
  printerSwitcherRefresh();
}

void printerSwitcherRefresh() {
  if (!switcher) return;
  Printers& ps = printers();
  for (size_t i = 0; i < minis.size() && (int)i < ps.count(); i++) {
    PrinterSlot& slot = ps.slot((int)i);
    lv_color_t c;
    const char* t = jobText(slot, c);
    lv_label_set_text(lv_obj_get_child(minis[i].state, 0), t);
    lv_obj_set_style_bg_color(minis[i].state, c, 0);
    PrinterState& s = slot.link.state();
    int pct = s.isPrinting() ? (s.progress < 0 ? 0 : s.progress) : 0;
    lv_bar_set_value(minis[i].bar, pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(minis[i].bar, c, LV_PART_INDICATOR);
    std::string d;
    if (s.isPrinting()) d = std::to_string(pct) + "%  •  " + fmtDuration(s.remainingMin) + " left";
    else d = "Nozzle " + fmtTemp(s.nozzle) + "   Bed " + fmtTemp(s.bed);
    lv_label_set_text(minis[i].detail, d.c_str());
  }
}

// ---------------------------------------------------------------- editor
void printerEditor(int index) {
  closeEditor();
  editIndex = index;
  editor = lv_obj_create(lv_layer_top());
  onEvent(editor, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == editor) editor = nullptr;
  });
  lv_obj_set_size(editor, 800, 480);
  lv_obj_set_style_bg_color(editor, cBg(), 0);
  lv_obj_set_style_bg_opa(editor, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(editor, 0, 0);
  lv_obj_set_style_radius(editor, 0, 0);
  lv_obj_set_style_pad_all(editor, 0, 0);
  lv_obj_remove_flag(editor, LV_OBJ_FLAG_SCROLLABLE);

  // header
  lv_obj_t* head = box(editor, 800, 64);
  lv_obj_set_style_bg_color(head, cCard(), 0);
  lv_obj_set_style_bg_opa(head, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(head, 12, 0);
  lv_obj_t* title = label(head, index < 0 ? "Add printer" : "Edit printer", &lv_font_montserrat_20, cText());
  lv_obj_align(title, LV_ALIGN_LEFT_MID, 4, 0);
  bool firstRun = !printers().hasAny();
  lv_obj_t* cancel = button(head, firstRun ? LV_SYMBOL_WIFI " Wi-Fi setup" : "Cancel", cCard2(), 150, 48);
  lv_obj_align(cancel, LV_ALIGN_RIGHT_MID, -140, 0);
  onClick(cancel, [firstRun] {
    if (firstRun) requestPortal();
    closeEditor();
  });
  lv_obj_t* save = button(head, LV_SYMBOL_OK "  Save", cGreen(), 128, 48);
  lv_obj_align(save, LV_ALIGN_RIGHT_MID, 0, 0);
  if (index >= 0) {
    lv_obj_t* del = button(head, LV_SYMBOL_TRASH, cRed(), 56, 48);
    lv_obj_align(del, LV_ALIGN_RIGHT_MID, -300, 0);
    onClick(del, [index] {
      std::string msg = "Remove " + printers().slot(index).cfg.name + " from this panel? The printer itself is not changed.";
      confirm("Remove printer?", msg.c_str(), "Remove", cRed(), [index] {
        printers().remove(index);
        closeEditor();
        toast("Printer removed", cBlue());
      });
    });
  }

  // left: discovered printers
  lv_obj_t* left = card(editor, 348, 480 - 64 - 24);
  lv_obj_align(left, LV_ALIGN_TOP_LEFT, 12, 76);
  label(left, LV_SYMBOL_WIFI "  Found on your network", &lv_font_montserrat_16, cText());
  edFound = box(left, 320, 480 - 64 - 24 - 60);
  lv_obj_align(edFound, LV_ALIGN_TOP_LEFT, 0, 32);
  lv_obj_set_flex_flow(edFound, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(edFound, 8, 0);
  lv_obj_add_flag(edFound, LV_OBJ_FLAG_SCROLLABLE);
  foundShown = 0;

  // right: form
  edForm = lv_obj_create(editor);
  lv_obj_set_size(edForm, 428, 480 - 64 - 12);
  lv_obj_align(edForm, LV_ALIGN_TOP_RIGHT, -4, 70);
  lv_obj_set_style_bg_opa(edForm, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(edForm, 0, 0);
  lv_obj_set_style_pad_all(edForm, 6, 0);
  lv_obj_set_scroll_dir(edForm, LV_DIR_VER);
  static const char* kinds[] = {"Bambu Lab", "Klipper / Fused OS", ""};
  edKind = segmented(edForm, kinds, 410, 44);
  lv_obj_align(edKind, LV_ALIGN_TOP_LEFT, 0, 0);
#if BAMBU_ONLY
  setVisible(edKind, false);   // Bambu-only panel: no printer type choice
#endif
  edPair = button(edForm, LV_SYMBOL_KEYBOARD "  Fused OS? Pair with access code", lv_color_hex(0xF97316), 410, 44, &lv_font_montserrat_16);
  lv_obj_align(edPair, LV_ALIGN_TOP_LEFT, 0, 52);
  onClick(edPair, [] {
    closeEditor();
    fusedPairDialog();
  });
  edBambuHint = label(edForm, "Serial: Settings > Device.  Access code: Settings > WLAN.", &lv_font_montserrat_14, cMuted());
  lv_obj_align(edBambuHint, LV_ALIGN_TOP_LEFT, 0, 64);
  constexpr int Y = 106;
  edName = field(edForm, "Name", "e.g. Workshop P1S", Y + 0);
  edHost = field(edForm, "IP address", "192.168.1.50", Y + 56);
  edSerial = field(edForm, "Serial", "Settings > Device", Y + 112);
  edSerialLbl = lastFieldLabel;
  edCode = field(edForm, "Access code", "8 characters (Settings > WLAN)", Y + 168);
  edCodeLbl = lastFieldLabel;
  lv_obj_t* ml = label(edForm, "Model", &lv_font_montserrat_14, cMuted());
  lv_obj_align(ml, LV_ALIGN_TOP_LEFT, 0, Y + 238);
  edModel = lv_dropdown_create(edForm);
  lv_dropdown_set_options(edModel, kModelOptions);
  lv_obj_set_size(edModel, 300, 46);
  lv_obj_align(edModel, LV_ALIGN_TOP_LEFT, 110, Y + 224);
  onEvent(edKind, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    setKindUi(lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)) == 1);
  });
  lv_obj_set_style_bg_color(edModel, cCard2(), 0);
  lv_obj_set_style_border_width(edModel, 0, 0);
  edError = label(edForm, "", &lv_font_montserrat_14, cRed());
  lv_obj_set_width(edError, 410);
  lv_label_set_long_mode(edError, LV_LABEL_LONG_WRAP);
  lv_obj_align(edError, LV_ALIGN_TOP_LEFT, 0, Y + 284);
  lv_buttonmatrix_set_button_ctrl(edKind, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
  setKindUi(false);
  if (index < 0 && gNewPrinterKind == 1) {   // opened from the Klipper list
    lv_buttonmatrix_set_button_ctrl(edKind, 1, LV_BUTTONMATRIX_CTRL_CHECKED);
    setKindUi(true);
  }
  gNewPrinterKind = -1;

  if (index >= 0) {
    const PrinterEntry& e = printers().slot(index).cfg;
    if (e.isKlipper()) {
      lv_buttonmatrix_set_button_ctrl(edKind, 1, LV_BUTTONMATRIX_CTRL_CHECKED);
      setKindUi(true);
    }
    lv_textarea_set_text(edName, e.name.c_str());
    lv_textarea_set_text(edHost, e.host.c_str());
    lv_textarea_set_text(edSerial, e.isKlipper() ? (e.port ? std::to_string(e.port).c_str() : "") : e.serial.c_str());
    lv_textarea_set_text(edCode, e.code.c_str());
    int idx = lv_dropdown_get_option_index(edModel, e.model.c_str());
    if (idx >= 0) lv_dropdown_set_selected(edModel, idx);
  } else if (firstRun) {
    lv_label_set_text(edError, BAMBU_ONLY ? "Welcome! Add your Bambu Lab printer: tap one found on the network, or type its IP, serial and access code." : "Welcome! Add your first printer: Bambu Lab, or Klipper / Fused OS. Tap one found on the network, or type its details.");
    lv_obj_set_style_text_color(edError, cBlue(), 0);
  }

  edKb = keyboard(editor);
  lv_obj_set_size(edKb, 800, 200);
  lv_obj_align(edKb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_color(edKb, cCard(), 0);
  onEvent(edKb, LV_EVENT_READY, [](lv_event_t*) { hideKeyboard(); });
  onEvent(edKb, LV_EVENT_CANCEL, [](lv_event_t*) { hideKeyboard(); });
  setVisible(edKb, false);

  onClick(save, [] {
    PrinterEntry e;
    e.name = lv_textarea_get_text(edName);
    e.host = lv_textarea_get_text(edHost);
    e.serial = lv_textarea_get_text(edSerial);
    e.code = lv_textarea_get_text(edCode);
    char model[24];
    lv_dropdown_get_selected_str(edModel, model, sizeof model);
    e.model = lv_dropdown_get_selected(edModel) == 0 && !edKlipper ? "" : model;
    if (edKlipper) {
      e.kind = "klipper";
      e.port = atoi(e.serial.c_str());
      e.serial.clear();
    }
    if (e.model.empty()) {
      const char* g = guessModelFromSerial(e.serial.c_str());
      if (g) e.model = g;
    }
    std::string err = editIndex < 0 ? printers().add(e) : printers().update(editIndex, e);
    if (!err.empty()) {
      lv_label_set_text(edError, (std::string(LV_SYMBOL_WARNING "  ") + err).c_str());
      lv_obj_set_style_text_color(edError, cRed(), 0);
      return;
    }
    bool added = editIndex < 0;
    closeEditor();
    if (added) printers().setActive(printers().count() - 1);
    toast(added ? LV_SYMBOL_OK "  Printer added" : LV_SYMBOL_OK "  Saved", cGreen());
  });

  renderFound();
  // refresh the found list while the editor is open
  lv_timer_t* t = lv_timer_create([](lv_timer_t* tm) {
    if (!editor) {
      lv_timer_delete(tm);
      return;
    }
    size_t n = printers().discovered(uptimeSec()).size();
    if (n != foundShown) {
      foundShown = (uint32_t)n;
      renderFound();
    }
  }, 1000, nullptr);
  (void)t;
}

}  // namespace ui
