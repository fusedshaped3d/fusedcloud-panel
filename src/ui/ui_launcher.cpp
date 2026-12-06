// Launcher: the panel's one home screen.
//
//   Wi-Fi first      first start (or no Wi-Fi): pick a network, type the password
//   Brands           big cards: Bambu Lab, Klipper / Fused OS, other brands (soon)
//   Machines         tap a brand -> its printers (state, progress, temps) -> tap one
//                    to open it: Bambu printers open the Bambu screens, Klipper and
//                    Fused OS printers open the Klipper screen
//   Panel            Wi-Fi (saved networks), updates (online / from a computer), about
//
// Every printer screen has a home button (top left) that comes back here.
#include <algorithm>
#include <cstring>
#include <cmath>

#include "../platform.h"
#include "../display_touch.h"
#include "../printers.h"
#include "../settings.h"
#include "net/cloud_relay.h"
#include "ui_internal.h"
#include "../core/fused_pair.h"

#ifndef BAMBU_ONLY
#define BAMBU_ONLY 0
#endif

namespace ui {
extern int gNewPrinterKind;

void fusedPairDialog();
namespace {
std::string fpairNorm(const std::string& s) { return fpair::normCode(s); }
enum View { vBrands, vMachines, vWifi, vPanel, vUpdates, vSleep, vStorage, vRelay };

struct Card {
  int printer;
  lv_obj_t *pill, *pillLbl, *bar, *detail, *art;
};

struct L {
  lv_obj_t* root = nullptr;
  lv_obj_t* body = nullptr;
  lv_obj_t* wifiChip = nullptr;
  lv_obj_t* clock = nullptr;
  View view = vBrands, prev = vBrands;
  std::string nowSig;
  int brand = 0;            // 0 Bambu, 1 Klipper
  bool firstRun = false;    // Wi-Fi page shown before anything else
  uint32_t sig = 0;
  std::vector<Card> cards;
  lv_obj_t* brandStat[2] = {nullptr, nullptr};
  lv_obj_t* brandWarn[2] = {nullptr, nullptr};
  lv_obj_t* nowRow = nullptr;
  // wifi
  lv_obj_t *wList = nullptr, *wNow = nullptr, *wSpin = nullptr;
  std::vector<WifiNet> nets;
  bool scanning = false, connecting = false;
  std::string target;
  // updates
  lv_obj_t *uState = nullptr, *uBar = nullptr, *uBtn = nullptr, *uWeb = nullptr;
  OtaState uLast = OtaState::Idle;
} Lc;

constexpr int kTop = 56;

bool isKl(int i) { return printers().slot(i).cfg.isKlipper(); }
int brandOf(int i) { return isKl(i) ? 1 : 0; }

int countBrand(int b, int* printing = nullptr, int* attention = nullptr) {
  int n = 0, p = 0, a = 0;
  for (int i = 0; i < printers().count(); i++) {
    if (brandOf(i) != b) continue;
    n++;
    const PrinterState& s = printers().slot(i).link.state();
    if (s.isPrinting()) p++;
    if (printerNeedsAttention(s)) a++;
  }
  if (printing) *printing = p;
  if (attention) *attention = a;
  return n;
}

const char* stateText(int i, lv_color_t& c) {
  PrinterSlot& sl = printers().slot(i);
  if (sl.link.removedOnPrinter()) { c = cRed(); return "Removed - pair again"; }
  if (sl.link.status() == LinkStatus::AuthFailed) { c = cRed(); return "Check access code"; }
  if (sl.link.status() != LinkStatus::Online) { c = cCard2(); return "Offline"; }
  const PrinterState& s = sl.link.state();
  if (s.klipper.isKlipper && (s.klipper.klippyState == "shutdown" || s.klipper.klippyState == "error")) { c = cRed(); return "Klipper error"; }
  if (printerNeedsAttention(s)) { c = cRed(); return "Needs attention"; }
  switch (s.job()) {
    case JobState::Running: c = cGreen(); return "Printing";
    case JobState::Paused: c = cAmber(); return "Paused";
    case JobState::Prepare: c = cGreen(); return "Preparing";
    case JobState::Finished: c = cBlue(); return "Finished";
    case JobState::Failed: c = cRed(); return "Failed";
    default: c = cBlue(); return "Ready";
  }
}

std::string modelOf(int i) {
  PrinterSlot& sl = printers().slot(i);
  if (sl.cfg.isKlipper()) return sl.link.state().klipper.fused ? "Fused OS" : "Klipper";
  return sl.cfg.model.empty() ? "Bambu Lab" : sl.cfg.model;
}

lv_obj_t* tapCard(lv_obj_t* parent, int w, int h, std::function<void()> fn) {
  lv_obj_t* c = card(parent, w, h);
  lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  pressFeedback(c);
  onClick(c, fn);
  return c;
}

void noClick(lv_obj_t* o) {   // children pass the tap to the card
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE);
}

void show(View v);

// ------------------------------------------------------------------ top bar
void buildTop() {
  lv_obj_t* top = box(Lc.root, 800, kTop);
  lv_obj_align(top, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(top, cCard(), 0);
  lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(top, 14, 0);

  const char* title = Lc.view == vMachines ? (BAMBU_ONLY ? "My Bambu printers" : Lc.brand ? "Klipper / Fused OS" : "Bambu Lab")
                      : Lc.view == vWifi   ? "Wi-Fi"
                      : Lc.view == vPanel  ? "Panel"
                      : Lc.view == vUpdates ? "Updates"
                      : Lc.view == vSleep   ? "Sleep & screen"
                      : Lc.view == vStorage ? "SD card"
                      : Lc.view == vRelay   ? "Cloud Relay"
                                            : "My printers";
  if (Lc.view == vBrands || (Lc.view == vWifi && Lc.firstRun) || (BAMBU_ONLY && Lc.view == vMachines)) {
    lv_obj_align(label(top, (std::string(LV_SYMBOL_HOME "  ") + title).c_str(), &lv_font_montserrat_20, cText()), LV_ALIGN_LEFT_MID, 0, 0);
  } else {
    lv_obj_t* back = button(top, (std::string(LV_SYMBOL_LEFT "  ") + title).c_str(), cCard2(), LV_SIZE_CONTENT, 42,
                            &lv_font_montserrat_20);
    lv_obj_set_style_pad_hor(back, 16, 0);
    lv_obj_align(back, LV_ALIGN_LEFT_MID, -4, 0);
    onClick(back, [] { show(Lc.view == vUpdates || Lc.view == vSleep || Lc.view == vStorage || Lc.view == vRelay || (Lc.view == vWifi && Lc.prev == vPanel) ? vPanel : vBrands); });
  }

  if (!(Lc.view == vWifi && Lc.firstRun)) {
    lv_obj_t* gear = button(top, LV_SYMBOL_SETTINGS, cCard2(), 48, 42, &lv_font_montserrat_20);
    lv_obj_align(gear, LV_ALIGN_RIGHT_MID, 4, 0);
    onClick(gear, [] { show(vPanel); });
  }
  Lc.clock = label(top, "", &lv_font_montserrat_16, cText());
  lv_obj_align(Lc.clock, LV_ALIGN_RIGHT_MID, -62, 0);
  Lc.wifiChip = button(top, "", cCard2(), LV_SIZE_CONTENT, 38, &lv_font_montserrat_14);
  lv_obj_set_style_pad_hor(Lc.wifiChip, 12, 0);
  lv_obj_align(Lc.wifiChip, LV_ALIGN_RIGHT_MID, -126, 0);
  onClick(Lc.wifiChip, [] { if (!(Lc.view == vWifi)) show(vWifi); });
}

void refreshTop() {
  if (!Lc.clock) return;
  char hm[8];
  lv_label_set_text(Lc.clock, localTimeHM(0, hm, sizeof hm) ? hm : "");
  std::string ss = wifiSsid();
  std::string t = std::string(LV_SYMBOL_WIFI "  ") + (ss.empty() ? "No Wi-Fi" : ss);
  lv_label_set_text(lv_obj_get_child(Lc.wifiChip, 0), t.c_str());
  lv_obj_set_style_bg_color(Lc.wifiChip, ss.empty() ? cAmber() : cCard2(), 0);
}

// ------------------------------------------------------------------ brands
void brandCard(lv_obj_t* row, int b) {
  bool soon = b == 2;
  lv_obj_t* c = tapCard(row, 248, 290, [b] {
    if (b == 2) { toast("Elegoo and Prusa support is coming in a later update", cBlue()); return; }
    Lc.brand = b;
    show(vMachines);
  });
  if (soon) lv_obj_set_style_opa(c, LV_OPA_60, 0);
  const char* model = b == 0 ? "P1S" : b == 1 ? "Fused OS" : "Klipper";
  lv_obj_t* art = printerArt(c, 150, 140, model);
  lv_obj_align(art, LV_ALIGN_TOP_MID, 0, 0);
  noClick(art);
  lv_obj_t* n = label(c, b == 0 ? "Bambu Lab" : b == 1 ? "Klipper / Fused OS" : "Other brands", &lv_font_montserrat_20, cText());
  lv_obj_align(n, LV_ALIGN_TOP_LEFT, 0, 150);
  lv_obj_t* stat = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(stat, 220);
  lv_label_set_long_mode(stat, LV_LABEL_LONG_WRAP);
  lv_obj_align(stat, LV_ALIGN_TOP_LEFT, 0, 180);
  if (soon) lv_label_set_text(stat, "Elegoo Centauri, Prusa - coming soon");
  else {
    Lc.brandStat[b] = stat;
    Lc.brandWarn[b] = label(c, "", &lv_font_montserrat_14, cRed());
    lv_obj_align(Lc.brandWarn[b], LV_ALIGN_TOP_LEFT, 0, 202);
  }
  lv_obj_t* go = label(c, soon ? "Soon" : "Open  " LV_SYMBOL_RIGHT, &lv_font_montserrat_16, soon ? cMuted() : cBlue());
  lv_obj_align(go, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  if (b == 1) {
    lv_obj_t* tag = label(c, "FUSED OS", &lv_font_montserrat_14, lv_color_hex(0xF97316));
    lv_obj_align(tag, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  }
}

void refreshBrands() {
  for (int b = 0; b < 2; b++) {
    if (!Lc.brandStat[b]) continue;
    int p = 0, a = 0, n = countBrand(b, &p, &a);
    std::string t;
    if (!n) t = "No printers yet - tap to add one";
    else {
      t = std::to_string(n) + (n == 1 ? " printer" : " printers");
      if (p) t += "  •  " + std::to_string(p) + " printing";
    }
    lv_label_set_text(Lc.brandStat[b], t.c_str());
    std::string w = a ? LV_SYMBOL_WARNING " " + std::to_string(a) + (a == 1 ? " needs attention" : " need attention") : "";
    lv_label_set_text(Lc.brandWarn[b], w.c_str());
  }
  if (!Lc.nowRow) return;
  std::string sig;
  for (int i = 0; i < printers().count(); i++) {
    const PrinterState& s = printers().slot(i).link.state();
    if (s.isPrinting()) sig += std::to_string(i) + ":" + std::to_string(s.progress) + (s.job() == JobState::Paused ? "p" : "") + ";";
  }
  if (sig == Lc.nowSig && lv_obj_get_child_count(Lc.nowRow)) return;
  Lc.nowSig = sig;
  lv_obj_clean(Lc.nowRow);
  int shown = 0;
  for (int i = 0; i < printers().count() && shown < 4; i++) {
    const PrinterState& s = printers().slot(i).link.state();
    if (!s.isPrinting()) continue;
    shown++;
    std::string t = printers().slot(i).cfg.name + "  " + std::to_string(std::max(0, s.progress)) + "%";
    lv_obj_t* chip = button(Lc.nowRow, t.c_str(), s.job() == JobState::Paused ? cAmber() : lv_color_mix(cGreen(), cCard2(), 120),
                            LV_SIZE_CONTENT, 40, &lv_font_montserrat_14);
    lv_obj_set_style_pad_hor(chip, 14, 0);
    onClick(chip, [i] { launcherOpenPrinter(i); });
  }
  if (!shown) label(Lc.nowRow, "Nothing printing right now", &lv_font_montserrat_14, cMuted());
}

void buildBrands() {
  lv_obj_t* row = box(Lc.body, 776, 300);
  lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  for (int b = 0; b < 3; b++) brandCard(row, b);

  lv_obj_t* bottom = box(Lc.body, 776, 64);
  lv_obj_align(bottom, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_t* lbl = label(bottom, "Printing now", &lv_font_montserrat_14, cMuted());
  lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, 0, 0);
  Lc.nowRow = box(bottom, 520, 44);
  lv_obj_align(Lc.nowRow, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_flex_flow(Lc.nowRow, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(Lc.nowRow, 8, 0);
  lv_obj_set_flex_align(Lc.nowRow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* farm = button(bottom, LV_SYMBOL_LIST "  All printers", cCard2(), 168, 48);
  lv_obj_align(farm, LV_ALIGN_BOTTOM_RIGHT, -136, 0);
  onClick(farm, [] {
    if (!printers().hasAny()) { toast("Add a printer first", cAmber()); return; }
    launcherClose();
    goToPanel(Page::Farm);
  });
  lv_obj_t* add = button(bottom, LV_SYMBOL_PLUS "  Add", cBlue(), 128, 48);
  lv_obj_align(add, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(add, [] { printerEditor(-1); });
  refreshBrands();
}

// ------------------------------------------------------------------ machines of one brand
// Paired Fused OS printer: who is paired with whom, rename, unpair
void pairedSheet(int i) {
  const PrinterEntry& e = printers().slot(i).cfg;
  lv_obj_t* bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(bg, 800, 480);
  lv_obj_set_style_bg_color(bg, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(bg, LV_OPA_60, 0);
  lv_obj_set_style_border_width(bg, 0, 0);
  lv_obj_set_style_radius(bg, 0, 0);
  lv_obj_t* c = card(bg, 560, 360);
  lv_obj_center(c);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 6, 0);
  label(c, e.name.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_t* ok = label(c, LV_SYMBOL_OK "  Paired by access code - found by ID, not by IP", &lv_font_montserrat_14, cGreen());
  (void)ok;
  auto row = [&](const char* k, const std::string& v) {
    lv_obj_t* r = box(c, 520, 26);
    lv_obj_align(label(r, k, &lv_font_montserrat_14, cMuted()), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(label(r, v.c_str(), &lv_font_montserrat_16, cText()), LV_ALIGN_LEFT_MID, 170, 0);
  };
  row("Printer ID", e.serial);
  row("Address now", e.host + ":" + std::to_string(e.port));
  row("This display ID", panelDisplayId());
  row("This display MAC", panelMac());
  row("Wi-Fi", wifiSsid().empty() ? "-" : wifiSsid() + "  (" + std::to_string(wifiRssi()) + " dBm)");
  lv_obj_t* hint = label(c, "The printer lists this display under Connect phone > Display. Remove it there or here.", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(hint, 520);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
  lv_obj_t* btns = box(c, 520, 50);
  lv_obj_t* close = button(btns, "Close", cCard2(), 120, 46);
  lv_obj_align(close, LV_ALIGN_RIGHT_MID, 0, 0);
  onClick(close, [bg] { lv_obj_delete_async(bg); });
  lv_obj_t* rp = button(btns, LV_SYMBOL_REFRESH "  Pair again", cCard2(), 170, 46);
  lv_obj_align(rp, LV_ALIGN_RIGHT_MID, -130, 0);
  onClick(rp, [bg] {
    lv_obj_delete_async(bg);
    fusedPairDialog();
  });
  lv_obj_t* rm = button(btns, LV_SYMBOL_TRASH "  Unpair", cRed(), 150, 46);
  lv_obj_align(rm, LV_ALIGN_LEFT_MID, 0, 0);
  onClick(rm, [bg, i] {
    confirm("Unpair this printer?", "The panel forgets it and the printer removes this display from its list.", "Unpair", cRed(), [bg, i] {
      printers().slot(i).link.klipperPost("/display/unpair", "{}");   // tell the printer (best effort)
      int at = i;
      lv_obj_delete_async(bg);
      lv_timer_create([](lv_timer_t* t) {   // let the request go out first
        int idx = (int)(intptr_t)lv_timer_get_user_data(t);
        if (idx < printers().count()) printers().remove(idx);
        lv_timer_delete(t);
      }, 1500, (void*)(intptr_t)at);
    });
  });
}

void refreshMachines() {
  for (Card& c : Lc.cards) {
    if (c.printer >= printers().count()) continue;
    lv_color_t col;
    const char* st = stateText(c.printer, col);
    if (strcmp(lv_label_get_text(c.pillLbl), st)) lv_label_set_text(c.pillLbl, st);   // repaint only on change
    if (!lv_color_eq(lv_obj_get_style_bg_color(c.pill, 0), col)) lv_obj_set_style_bg_color(c.pill, col, 0);
    const PrinterState& s = printers().slot(c.printer).link.state();
    int pct = s.isPrinting() ? std::max(0, s.progress) : 0;
    lv_bar_set_value(c.bar, pct, LV_ANIM_OFF);
    if (!lv_color_eq(lv_obj_get_style_bg_color(c.bar, LV_PART_INDICATOR), col)) lv_obj_set_style_bg_color(c.bar, col, LV_PART_INDICATOR);
    std::string d;
    std::string why = printers().slot(c.printer).link.offlineReason();
    if (!why.empty()) d = why;   // offline: say why (wrong IP, refused, wrong code ...)
    else if (s.isPrinting()) d = std::to_string(pct) + "%  •  " + fmtDuration(std::max(0, s.remainingMin)) + " left";
    else d = "Nozzle " + fmtTemp(s.nozzle) + "   Bed " + fmtTemp(s.bed);
    if (strcmp(lv_label_get_text(c.detail), d.c_str())) lv_label_set_text(c.detail, d.c_str());   // redraw only on change
    printerArtSet(c.art, s);
  }
}

void buildMachines() {
  lv_obj_t* grid = box(Lc.body, 784, 480 - kTop - 16);
  lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(grid, 12, 0);
  lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(grid, LV_DIR_VER);
  Lc.cards.clear();
  int n = 0;
  for (int i = 0; i < printers().count(); i++) {
    if (brandOf(i) != Lc.brand) continue;
    n++;
    lv_obj_t* c = tapCard(grid, 252, 196, [i] { launcherOpenPrinter(i); });
    Card k{i};
    k.art = printerArt(c, 96, 90, modelOf(i).c_str());
    lv_obj_align(k.art, LV_ALIGN_TOP_LEFT, -6, -4);
    noClick(k.art);
    lv_obj_t* nm = label(c, printers().slot(i).cfg.name.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_set_width(nm, 140);
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 96, 0);
    lv_obj_t* md = label(c, modelOf(i).c_str(), &lv_font_montserrat_14, isKl(i) && printers().slot(i).link.state().klipper.fused ? lv_color_hex(0xF97316) : cMuted());
    lv_obj_align(md, LV_ALIGN_TOP_LEFT, 96, 24);
    if (printers().slot(i).cfg.fusedPaired()) {
      lv_obj_t* pb = label(c, LV_SYMBOL_OK " Paired by code", &lv_font_montserrat_14, cGreen());
      lv_obj_align(pb, LV_ALIGN_TOP_LEFT, 96, 82);
    }
    k.pill = lv_obj_create(c);
    lv_obj_set_size(k.pill, LV_SIZE_CONTENT, 28);
    lv_obj_set_style_radius(k.pill, 14, 0);
    lv_obj_set_style_border_width(k.pill, 0, 0);
    lv_obj_set_style_pad_hor(k.pill, 12, 0);
    lv_obj_set_style_pad_ver(k.pill, 0, 0);
    lv_obj_remove_flag(k.pill, LV_OBJ_FLAG_SCROLLABLE);
    noClick(k.pill);
    k.pillLbl = label(k.pill, "", &lv_font_montserrat_14, lv_color_white());
    lv_obj_center(k.pillLbl);
    lv_obj_align(k.pill, LV_ALIGN_TOP_LEFT, 96, 50);
    k.bar = lv_bar_create(c);
    lv_obj_set_size(k.bar, 228, 8);
    lv_bar_set_range(k.bar, 0, 100);
    lv_obj_set_style_bg_color(k.bar, cCard2(), 0);
    lv_obj_align(k.bar, LV_ALIGN_BOTTOM_LEFT, 0, -44);
    noClick(k.bar);
    k.detail = label(c, "", &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(k.detail, 200);
    // still text (2 lines, "..."): a scrolling label redraws the screen non-stop - slow and shaky on this panel
    lv_label_set_long_mode(k.detail, LV_LABEL_LONG_DOT);
    lv_obj_set_height(k.detail, 36);
    lv_obj_align(k.detail, LV_ALIGN_BOTTOM_LEFT, 0, -8);
    lv_obj_t* edit = button(c, LV_SYMBOL_EDIT, cCard2(), 44, 36);
    lv_obj_align(edit, LV_ALIGN_BOTTOM_RIGHT, 6, 6);
    onClick(edit, [i] {
      if (printers().slot(i).cfg.fusedPaired()) pairedSheet(i);
      else printerEditor(i);
    });
    Lc.cards.push_back(k);
  }
  if (Lc.brand == 1) {   // Fused OS: just the code, no IP (also re-pairs / upgrades an IP entry when the list is full)
    lv_obj_t* pc = tapCard(grid, 252, 196, [] { fusedPairDialog(); });
    lv_obj_set_style_bg_color(pc, lv_color_mix(lv_color_hex(0xF97316), cCard(), 60), 0);
    lv_obj_t* ic = label(pc, LV_SYMBOL_KEYBOARD, &lv_font_montserrat_28, lv_color_hex(0xF97316));
    lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_align(label(pc, "Pair Fused OS printer", &lv_font_montserrat_16, cText()), LV_ALIGN_TOP_LEFT, 0, 44);
    lv_obj_t* t = label(pc, "Type the access code shown on the printer. No IP needed - it is found again when the IP changes.",
                        &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(t, 226);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 72);
  }
  if (printers().count() < (int)kMaxPrinters) {
    lv_obj_t* add = lv_button_create(grid);
    lv_obj_set_size(add, 252, 196);
    lv_obj_set_style_bg_opa(add, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(add, 2, 0);
    lv_obj_set_style_border_color(add, cCard2(), 0);
    lv_obj_set_style_radius(add, 14, 0);
    lv_obj_set_style_shadow_width(add, 0, 0);
    lv_obj_align(label(add, LV_SYMBOL_PLUS, &lv_font_montserrat_28, cBlue()), LV_ALIGN_CENTER, 0, -18);
    lv_obj_t* al = label(add, Lc.brand ? "Add by IP address" : "Add Bambu Lab printer", &lv_font_montserrat_16, cText());
    lv_obj_align(al, LV_ALIGN_CENTER, 0, 22);
    onClick(add, [] {
      gNewPrinterKind = Lc.brand;
      printerEditor(-1);
    });
  }
  if (!n) {
    lv_obj_t* hint = label(grid, Lc.brand ? "No Klipper printers yet. Add one with its IP address (Moonraker, port 7125)."
                                          : "No Bambu Lab printers yet. Add one: IP, serial and access code from the printer's screen.",
                           &lv_font_montserrat_16, cMuted());
    lv_obj_set_width(hint, 500);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
  }
  refreshMachines();
}

// ------------------------------------------------------------------ Wi-Fi
void wifiPassword(const std::string& ssid, bool secure);

void fillNets() {
  if (!Lc.wList) return;
  lv_obj_clean(Lc.wList);
  std::string cur = wifiSsid();
  std::vector<std::string> saved = wifiSavedList();
  for (const WifiNet& n : Lc.nets) {
    bool isSaved = std::find(saved.begin(), saved.end(), n.ssid) != saved.end();
    lv_obj_t* r = tapCard(Lc.wList, 470, 52, [n, isSaved] {
      if (n.ssid == wifiSsid()) return;
      if (isSaved && n.secure) {   // known network: join with the stored password
        wifiConnectTo(n.ssid, "");
        Lc.target = n.ssid;
        Lc.connecting = true;
        return;
      }
      wifiPassword(n.ssid, n.secure);
    });
    lv_obj_set_style_pad_ver(r, 0, 0);
    lv_obj_set_style_bg_color(r, n.ssid == cur ? lv_color_mix(cBlue(), cCard(), 70) : cCard(), 0);
    int bars = n.rssi > -55 ? 3 : n.rssi > -68 ? 2 : 1;
    lv_obj_t* sig = label(r, LV_SYMBOL_WIFI, &lv_font_montserrat_20, bars == 3 ? cGreen() : bars == 2 ? cAmber() : cRed());
    lv_obj_align(sig, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* nm = label(r, n.ssid.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_set_width(nm, 290);
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_align(nm, LV_ALIGN_LEFT_MID, 36, 0);
    std::string tag = n.ssid == cur ? "Connected" : isSaved ? "Saved" : "";
    if (n.secure) tag += (tag.empty() ? "" : "  ") + std::string(LV_SYMBOL_EYE_CLOSE);
    lv_obj_align(label(r, tag.c_str(), &lv_font_montserrat_14, n.ssid == cur ? cGreen() : cMuted()), LV_ALIGN_RIGHT_MID, 0, 0);
  }
  if (Lc.nets.empty()) label(Lc.wList, Lc.scanning ? "Looking for networks..." : "Tap Scan to look for networks.", &lv_font_montserrat_14, cMuted());
}

void wifiPassword(const std::string& ssid, bool secure) {
  if (!secure) {
    wifiConnectTo(ssid, "");
    Lc.target = ssid;
    Lc.connecting = true;
    return;
  }
  lv_obj_t* bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(bg, 800, 480);
  lv_obj_set_style_bg_color(bg, cBg(), 0);
  lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(bg, 0, 0);
  lv_obj_set_style_radius(bg, 0, 0);
  lv_obj_remove_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_align(label(bg, ("Password for \"" + ssid + "\"").c_str(), &lv_font_montserrat_16, cText()), LV_ALIGN_TOP_LEFT, 10, 10);
  lv_obj_t* ta = lv_textarea_create(bg);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_password_mode(ta, false);   // shown while typing (eye button hides it)
  lv_obj_set_size(ta, 500, 48);
  lv_obj_align(ta, LV_ALIGN_TOP_LEFT, 10, 40);
  lv_obj_t* eye = button(bg, LV_SYMBOL_EYE_OPEN, cCard2(), 56, 48);
  lv_obj_align(eye, LV_ALIGN_TOP_LEFT, 520, 40);
  onClick(eye, [ta, eye] {
    bool hide = !lv_textarea_get_password_mode(ta);
    lv_textarea_set_password_mode(ta, hide);
    lv_label_set_text(lv_obj_get_child(eye, 0), hide ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
  });
  lv_obj_t* ok = button(bg, "Connect", cBlue(), 100, 48);
  lv_obj_align(ok, LV_ALIGN_TOP_RIGHT, -10, 40);
  lv_obj_t* cancel = button(bg, "Cancel", cCard2(), 96, 48);
  lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, -118, 40);
  lv_obj_t* kb = keyboard(bg);
  lv_obj_set_size(kb, 800, 330);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(kb, ta);
  onClick(ok, [bg, ta, ssid] {
    std::string pw = lv_textarea_get_text(ta);
    if (pw.size() < 8) {
      toast("Wi-Fi passwords have at least 8 characters", cAmber());
      return;
    }
    wifiConnectTo(ssid, pw);
    Lc.target = ssid;
    Lc.connecting = true;
    lv_obj_delete_async(bg);
  });
  onClick(cancel, [bg] { lv_obj_delete_async(bg); });
}

void scan() {
  wifiScanStart();
  Lc.scanning = true;
  setVisible(Lc.wSpin, true);
  fillNets();
}

void refreshWifiNow() {
  if (!Lc.wNow) return;
  WifiState w = wifiState();
  std::string t;
  lv_color_t c = cText();
  if (w == WifiState::Connecting || Lc.connecting) { t = "Connecting to " + Lc.target + "..."; c = cAmber(); }
  else if (w == WifiState::Connected) t = LV_SYMBOL_OK "  " + wifiSsid() + "\nIP " + panelIp() + "   signal " + std::to_string(wifiRssi()) + " dBm";
  else if (w == WifiState::Failed) { t = "Could not connect. Check the password."; c = cRed(); }
  else { t = "Not connected"; c = cAmber(); }
  lv_label_set_text(Lc.wNow, t.c_str());
  lv_obj_set_style_text_color(Lc.wNow, c, 0);
}

void buildWifi() {
  // left: networks
  lv_obj_t* left = box(Lc.body, 494, 480 - kTop - 16);
  lv_obj_align(left, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_t* hdr = label(left, Lc.firstRun ? "Welcome! Connect the panel to your Wi-Fi" : "Networks", &lv_font_montserrat_16, cText());
  lv_obj_align(hdr, LV_ALIGN_TOP_LEFT, 0, 4);
  lv_obj_t* sb = button(left, LV_SYMBOL_REFRESH "  Scan", cCard2(), 110, 40);
  lv_obj_align(sb, LV_ALIGN_TOP_RIGHT, -12, -4);
  onClick(sb, [] { scan(); });
  Lc.wSpin = lv_spinner_create(left);
  lv_obj_set_size(Lc.wSpin, 24, 24);
  lv_obj_set_style_arc_width(Lc.wSpin, 3, 0);
  lv_obj_set_style_arc_width(Lc.wSpin, 3, LV_PART_INDICATOR);
  lv_obj_align(Lc.wSpin, LV_ALIGN_TOP_RIGHT, -132, 4);
  setVisible(Lc.wSpin, Lc.scanning);
  Lc.wList = box(left, 494, 480 - kTop - 16 - 50);
  lv_obj_align(Lc.wList, LV_ALIGN_TOP_LEFT, 0, 46);
  lv_obj_set_flex_flow(Lc.wList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(Lc.wList, 8, 0);
  lv_obj_add_flag(Lc.wList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(Lc.wList, LV_DIR_VER);
  fillNets();

  // right: status, saved networks, phone setup
  lv_obj_t* r = card(Lc.body, 270, 480 - kTop - 16);
  lv_obj_align(r, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(r, 8, 0);
  label(r, "Now", &lv_font_montserrat_14, cMuted());
  Lc.wNow = label(r, "", &lv_font_montserrat_14, cText());
  lv_obj_set_width(Lc.wNow, 240);
  lv_label_set_long_mode(Lc.wNow, LV_LABEL_LONG_WRAP);
  refreshWifiNow();
  std::vector<std::string> saved = wifiSavedList();
  label(r, saved.empty() ? "No saved networks" : "Saved (joins the strongest)", &lv_font_montserrat_14, cMuted());
  for (const std::string& ss : saved) {
    lv_obj_t* row = box(r, 240, 40);
    lv_obj_t* n = label(row, ss.c_str(), &lv_font_montserrat_14, cText());
    lv_obj_set_width(n, 150);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* f = button(row, "Forget", cCard2(), 80, 36, &lv_font_montserrat_14);
    lv_obj_align(f, LV_ALIGN_RIGHT_MID, 0, 0);
    onClick(f, [ss] {
      confirm(("Forget \"" + ss + "\"?").c_str(), "The panel will not join this network by itself any more.", "Forget", cRed(), [ss] {
        wifiForget(ss);
        show(vWifi);
      });
    });
  }
  lv_obj_t* ph = button(r, LV_SYMBOL_UPLOAD "  Set up from phone", cCard2(), 240, 44, &lv_font_montserrat_14);
  onClick(ph, [] {
    confirm("Set up from your phone?", "The panel restarts as Wi-Fi \"BambuPanel-XXXX\". Join it on your phone and pick your network.",
            "Start", cBlue(), [] { requestPortal(); });
  });
  if (Lc.firstRun) {
    lv_obj_t* skip = button(r, "Skip for now", cCard2(), 240, 44, &lv_font_montserrat_14);
    onClick(skip, [] {
      Lc.firstRun = false;
      show(vBrands);
    });
  }
  if (Lc.nets.empty() && !Lc.scanning) scan();
}

void refreshWifi() {
  if (Lc.scanning && wifiScanResult(Lc.nets)) {
    Lc.scanning = false;
    setVisible(Lc.wSpin, false);
    fillNets();
  }
  if (Lc.connecting) {
    WifiState w = wifiState();
    if (w == WifiState::Connected && wifiSsid() == Lc.target) {
      Lc.connecting = false;
      toast(("Connected to " + Lc.target).c_str(), cGreen());
      if (Lc.firstRun) {   // next: the printers
        Lc.firstRun = false;
        show(vBrands);
        if (!printers().hasAny()) printerEditor(-1);
        return;
      }
      show(vWifi);
      return;
    }
    if (w == WifiState::Failed) {
      Lc.connecting = false;
      toast("Wrong password or the network is out of reach", cRed());
    }
  }
  refreshWifiNow();
}

// ------------------------------------------------------------------ panel / updates
void tile(lv_obj_t* parent, const char* icon, const char* title, const char* sub, std::function<void()> fn) {
  lv_obj_t* c = tapCard(parent, 250, 120, fn);
  lv_obj_t* ic = label(c, icon, &lv_font_montserrat_28, cBlue());
  lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_align(label(c, title, &lv_font_montserrat_16, cText()), LV_ALIGN_TOP_LEFT, 0, 42);
  lv_obj_t* s = label(c, sub, &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(s, 220);
  lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
  lv_obj_align(s, LV_ALIGN_TOP_LEFT, 0, 66);
}

void buildPanel() {
  lv_obj_t* g = box(Lc.body, 784, 480 - kTop - 16);
  lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(g, 12, 0);
  std::string ws = wifiSsid().empty() ? "Not connected" : wifiSsid();
  tile(g, LV_SYMBOL_WIFI, "Wi-Fi", ws.c_str(), [] { show(vWifi); });
  std::string up = std::string("Version ") + kPanelFirmwareVersion;
  tile(g, LV_SYMBOL_DOWNLOAD, "Updates", up.c_str(), [] { show(vUpdates); });
  {
    static const char* st[] = {"Clock", "Screen off", "Clock, then off"};
    std::string sub = settings().dimAfterSec ? std::to_string(settings().dimAfterSec / 60) + " min  •  " + st[settings().sleepStyle % 3] : "Never sleeps";
    tile(g, LV_SYMBOL_EYE_CLOSE, "Sleep & screen", sub.c_str(), [] { show(vSleep); });
  }
  tile(g, LV_SYMBOL_IMAGE, "Display & theme", "Brightness, colours, sleep, lock", [] {
    launcherClose();
    goToPanel(Page::Settings);
  });
  tile(g, LV_SYMBOL_PLUS, "Add a printer", "Bambu Lab, Klipper or Fused OS", [] { printerEditor(-1); });
  tile(g, LV_SYMBOL_LIST, "All printers", "Farm view of every printer", [] {
    if (!printers().hasAny()) return;
    launcherClose();
    goToPanel(Page::Farm);
  });
  {
    std::string rs = settings().relayOn ? cloudRelayStatusText() : "Off (tap to configure)";
    tile(g, LV_SYMBOL_UPLOAD, "Cloud Relay", rs.c_str(), [] { show(vRelay); });
  }
  {
    SdInfo sd = sdInfo();
    char b[64];
    if (sd.ready) snprintf(b, sizeof b, "%.1f GB, %d%% used", sd.total / 1e9, sd.total ? (int)(sd.used * 100 / sd.total) : 0);
    else snprintf(b, sizeof b, "No card - insert a micro-SD");
    tile(g, LV_SYMBOL_SD_CARD, "SD card", b, [] { show(vStorage); });
  }
  char about[96];
  snprintf(about, sizeof about, "%s  •  IP %s", panelDisplayId().c_str(), panelIp().c_str());
  tile(g, LV_SYMBOL_GPS, "This panel", about, [] {
    std::string t = "Display ID " + panelDisplayId() + "\nMAC " + panelMac() + "\nIP " + panelIp() + "   Wi-Fi " + wifiSsid() +
                    "\nFirmware " + kPanelFirmwareVersion + "\nWeb page: http://" + panelIp();
    confirm("This panel", t.c_str(), "OK", cBlue(), [] {});
  });
}

void refreshUpdates() {
  if (!Lc.uState) return;
  OtaInfo o = otaInfo();
  std::string t;
  lv_color_t c = cText();
  switch (o.state) {
    case OtaState::Idle: t = std::string("You have version ") + kPanelFirmwareVersion + ". Tap Check."; break;
    case OtaState::Checking: t = "Checking..."; c = cMuted(); break;
    case OtaState::Available: t = "New version " + o.latest + " is ready." + (o.notes.empty() ? "" : "\n" + o.notes); c = cGreen(); break;
    case OtaState::UpToDate: t = std::string(LV_SYMBOL_OK " Up to date (") + kPanelFirmwareVersion + ")"; c = cGreen(); break;
    case OtaState::Installing: t = "Installing " + o.latest + "... " + std::to_string(o.pct) + "%  Keep the panel powered."; c = cAmber(); break;
    case OtaState::Failed: t = "Update failed: " + o.message; c = cRed(); break;
    case OtaState::Done: t = o.message.empty() ? "Updated. Restarting..." : o.message; c = cGreen(); break;
  }
  lv_label_set_text(Lc.uState, t.c_str());
  lv_obj_set_style_text_color(Lc.uState, c, 0);
  setVisible(Lc.uBar, o.state == OtaState::Installing);
  lv_bar_set_value(Lc.uBar, o.pct, LV_ANIM_OFF);
  bool avail = o.state == OtaState::Available;
  lv_label_set_text(lv_obj_get_child(Lc.uBtn, 0), avail ? LV_SYMBOL_DOWNLOAD "  Install " : LV_SYMBOL_REFRESH "  Check for updates");
  lv_obj_set_style_bg_color(Lc.uBtn, avail ? cGreen() : cBlue(), 0);
  setEnabled(Lc.uBtn, o.state != OtaState::Checking && o.state != OtaState::Installing && o.state != OtaState::Done);
  if (Lc.uWeb) {
    bool on = otaWebUploadAllowed();
    std::string w = on ? "Open  http://" + panelIp() + "/update  in a browser on the same Wi-Fi and choose firmware.bin (open for 10 min)."
                       : "Lets a computer on the same Wi-Fi upload firmware.bin to the panel.";
    lv_label_set_text(Lc.uWeb, w.c_str());
  }
}

void buildUpdates() {
  lv_obj_t* l = card(Lc.body, 470, 480 - kTop - 16);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(l, 10, 0);
  label(l, "Online update", &lv_font_montserrat_16, cText());
  Lc.uState = label(l, "", &lv_font_montserrat_14, cText());
  lv_obj_set_width(Lc.uState, 430);
  lv_label_set_long_mode(Lc.uState, LV_LABEL_LONG_WRAP);
  Lc.uBar = lv_bar_create(l);
  lv_obj_set_size(Lc.uBar, 430, 12);
  lv_bar_set_range(Lc.uBar, 0, 100);
  lv_obj_set_style_bg_color(Lc.uBar, cCard2(), 0);
  lv_obj_set_style_bg_color(Lc.uBar, cGreen(), LV_PART_INDICATOR);
  Lc.uBtn = button(l, "", cBlue(), 250, 48);
  onClick(Lc.uBtn, [] {
    OtaInfo o = otaInfo();
    if (o.state == OtaState::Available) {
      confirm(("Install " + o.latest + "?").c_str(), "The panel downloads the update, checks it and restarts. Printers keep printing.",
              "Install", cGreen(), [] { otaInstall(); });
    } else {
      otaCheck();
    }
  });
  label(l, "Update address", &lv_font_montserrat_14, cMuted());
  lv_obj_t* url = label(l, otaManifestUrl().empty() ? "(not set)" : otaManifestUrl().c_str(), &lv_font_montserrat_14, cText());
  lv_obj_set_width(url, 430);
  lv_label_set_long_mode(url, LV_LABEL_LONG_DOT);
  lv_obj_t* ch = button(l, LV_SYMBOL_EDIT "  Change", cCard2(), 140, 40, &lv_font_montserrat_14);
  onClick(ch, [] {
    lv_obj_t* bg = lv_obj_create(lv_layer_top());
    lv_obj_set_size(bg, 800, 480);
    lv_obj_set_style_bg_color(bg, cBg(), 0);
    lv_obj_set_style_border_width(bg, 0, 0);
    lv_obj_set_style_radius(bg, 0, 0);
    lv_obj_align(label(bg, "Update address (JSON manifest)", &lv_font_montserrat_16, cText()), LV_ALIGN_TOP_LEFT, 10, 10);
    lv_obj_t* ta = lv_textarea_create(bg);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_text(ta, otaManifestUrl().c_str());
    lv_obj_set_size(ta, 560, 48);
    lv_obj_align(ta, LV_ALIGN_TOP_LEFT, 10, 40);
    lv_obj_t* ok = button(bg, "Save", cBlue(), 100, 48);
    lv_obj_align(ok, LV_ALIGN_TOP_RIGHT, -10, 40);
    lv_obj_t* cancel = button(bg, "Cancel", cCard2(), 96, 48);
    lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, -118, 40);
    lv_obj_t* kb = keyboard(bg);
    lv_obj_set_size(kb, 800, 330);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, ta);
    onClick(ok, [bg, ta] {
      otaSetManifestUrl(lv_textarea_get_text(ta));
      lv_obj_delete_async(bg);
      show(vUpdates);
    });
    onClick(cancel, [bg] { lv_obj_delete_async(bg); });
  });

  lv_obj_t* r = card(Lc.body, 296, 480 - kTop - 16);
  lv_obj_align(r, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(r, 10, 0);
  label(r, "From a computer", &lv_font_montserrat_16, cText());
  lv_obj_t* sw = lv_switch_create(r);
  if (otaWebUploadAllowed()) lv_obj_add_state(sw, LV_STATE_CHECKED);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw](lv_event_t*) {
    otaAllowWebUpload(lv_obj_has_state(sw, LV_STATE_CHECKED));
    refreshUpdates();
  });
  label(r, "Allow update from a computer", &lv_font_montserrat_14, cMuted());
  Lc.uWeb = label(r, "", &lv_font_montserrat_14, cText());
  lv_obj_set_width(Lc.uWeb, 266);
  lv_label_set_long_mode(Lc.uWeb, LV_LABEL_LONG_WRAP);
  lv_obj_t* pc = label(r, "From PlatformIO: pio run -t upload --upload-port <panel IP>", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(pc, 266);
  lv_label_set_long_mode(pc, LV_LABEL_LONG_WRAP);
  refreshUpdates();
}


// ------------------------------------------------------------------ pair a Fused OS printer by access code
struct PairUi {
  lv_obj_t *bg = nullptr, *code = nullptr, *ip = nullptr, *status = nullptr, *spin = nullptr, *go = nullptr, *kb = nullptr;
  lv_timer_t* timer = nullptr;
} Pu;

void pairClose() {
  fusedPairCancel();
  if (Pu.timer) lv_timer_delete(Pu.timer);
  if (Pu.bg) lv_obj_delete_async(Pu.bg);
  Pu = PairUi();
}

void pairStatus(const std::string& t, lv_color_t c, bool busy) {
  lv_label_set_text(Pu.status, t.c_str());
  lv_obj_set_style_text_color(Pu.status, c, 0);
  setVisible(Pu.spin, busy);
  setEnabled(Pu.go, !busy);
}

void pairSaved(const PairProgress& r) {
  PrinterEntry e;
  e.name = r.name.empty() ? r.printerId : r.name;
  e.host = r.host;
  e.serial = r.printerId;     // permanent printer ID: how the panel finds it again
  e.code = r.token;           // this display's own key
  e.kind = "klipper";
  e.model = "Fused OS";
  e.port = r.dport;
  int at = -1;
  for (int i = 0; i < printers().count(); i++) {
    const PrinterEntry& c = printers().slot(i).cfg;
    if (c.serial == r.printerId || (c.isKlipper() && !c.fusedPaired() && c.host == r.host)) at = i;   // re-pair / upgrade an IP entry
  }
  std::string err;
  if (at >= 0) {
    e.camUrl = printers().slot(at).cfg.camUrl;
    if (!printers().slot(at).cfg.name.empty()) e.name = printers().slot(at).cfg.name;
    err = printers().update(at, e);
  } else {
    err = printers().add(e);
    at = printers().count() - 1;
  }
  if (!err.empty()) {
    pairStatus(err, cRed(), false);
    return;
  }
  pairClose();
  toast(("Paired with " + e.name + ". It is found by its ID, even when its IP changes.").c_str(), cGreen());
  launcherOpenPrinter(at);
}

void pairTick() {
  if (!Pu.bg) return;
  PairProgress r = fusedPairPoll();
  switch (r.step) {
    case PairStep::Searching:
    case PairStep::Pairing: pairStatus(r.msg, cMuted(), true); break;
    case PairStep::Done: pairSaved(r); break;
    case PairStep::Failed: pairStatus(r.msg, r.err == "bad_code" ? cAmber() : cRed(), false); break;
    default: break;
  }
}

void pairStart() {
  std::string c = fpairNorm(lv_textarea_get_text(Pu.code));
  if (c.size() != 8) {
    pairStatus("The code has 8 letters and numbers, like K7Q2-M9PD.", cAmber(), false);
    return;
  }
  if (wifiState() != WifiState::Connected) {
    pairStatus("Connect the panel to Wi-Fi first.", cRed(), false);
    return;
  }
  fusedPairBegin(c, lv_textarea_get_text(Pu.ip));
  pairStatus("Looking for Fused OS printers on this Wi-Fi...", cMuted(), true);
}
}  // namespace

void fusedPairDialog() {
  if (Pu.bg) return;
  Pu.bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(Pu.bg, 800, 480);
  lv_obj_set_style_bg_color(Pu.bg, cBg(), 0);
  lv_obj_set_style_bg_opa(Pu.bg, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(Pu.bg, 0, 0);
  lv_obj_set_style_radius(Pu.bg, 0, 0);
  lv_obj_set_style_pad_all(Pu.bg, 10, 0);
  lv_obj_remove_flag(Pu.bg, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* back = button(Pu.bg, LV_SYMBOL_LEFT "  Pair with access code", cCard2(), LV_SIZE_CONTENT, 42, &lv_font_montserrat_20);
  lv_obj_set_style_pad_hor(back, 14, 0);
  lv_obj_align(back, LV_ALIGN_TOP_LEFT, 0, 0);
  onClick(back, [] { pairClose(); });
  lv_obj_t* help = label(Pu.bg, "On the printer: Connect phone > Display > Show access code", &lv_font_montserrat_14, cMuted());
  lv_obj_align(help, LV_ALIGN_TOP_RIGHT, 0, 12);

  Pu.code = lv_textarea_create(Pu.bg);
  lv_textarea_set_one_line(Pu.code, true);
  lv_textarea_set_max_length(Pu.code, 9);
  lv_textarea_set_placeholder_text(Pu.code, "XXXX-XXXX");
  lv_textarea_set_accepted_chars(Pu.code, "ABCDEFGHJKMNPQRSTUVWXYZ23456789abcdefghjkmnpqrstuvwxyz-");
  lv_obj_set_style_text_font(Pu.code, &lv_font_montserrat_28, 0);
  lv_obj_set_style_text_letter_space(Pu.code, 6, 0);
  lv_obj_set_size(Pu.code, 300, 58);
  lv_obj_align(Pu.code, LV_ALIGN_TOP_LEFT, 0, 52);
  onEvent(Pu.code, LV_EVENT_VALUE_CHANGED, [](lv_event_t*) {   // upper case, dash after 4
    static bool busy = false;
    if (busy) return;
    std::string raw = lv_textarea_get_text(Pu.code), n = fpairNorm(raw);
    std::string f = n.size() > 4 ? n.substr(0, 4) + "-" + n.substr(4, 4) : n;
    if (f != raw) {
      busy = true;
      lv_textarea_set_text(Pu.code, f.c_str());
      busy = false;
    }
  });
  onEvent(Pu.code, LV_EVENT_FOCUSED, [](lv_event_t*) {
    lv_keyboard_set_textarea(Pu.kb, Pu.code);
    lv_keyboard_set_mode(Pu.kb, LV_KEYBOARD_MODE_USER_1);
  });

  Pu.ip = lv_textarea_create(Pu.bg);
  lv_textarea_set_one_line(Pu.ip, true);
  lv_textarea_set_placeholder_text(Pu.ip, "Printer IP (only if not found)");
  lv_textarea_set_accepted_chars(Pu.ip, "0123456789.:");
  lv_textarea_set_max_length(Pu.ip, 21);
  lv_obj_set_size(Pu.ip, 250, 58);
  lv_obj_align(Pu.ip, LV_ALIGN_TOP_LEFT, 310, 52);
  onEvent(Pu.ip, LV_EVENT_FOCUSED, [](lv_event_t*) {
    lv_keyboard_set_textarea(Pu.kb, Pu.ip);
    lv_keyboard_set_mode(Pu.kb, LV_KEYBOARD_MODE_NUMBER);
  });

  Pu.go = button(Pu.bg, LV_SYMBOL_OK "  Pair", cBlue(), 210, 58, &lv_font_montserrat_20);
  lv_obj_align(Pu.go, LV_ALIGN_TOP_RIGHT, 0, 52);
  onClick(Pu.go, [] { pairStart(); });

  Pu.spin = lv_spinner_create(Pu.bg);
  lv_obj_set_size(Pu.spin, 22, 22);
  lv_obj_set_style_arc_width(Pu.spin, 3, 0);
  lv_obj_set_style_arc_width(Pu.spin, 3, LV_PART_INDICATOR);
  lv_obj_align(Pu.spin, LV_ALIGN_TOP_LEFT, 0, 122);
  setVisible(Pu.spin, false);
  Pu.status = label(Pu.bg, "", &lv_font_montserrat_16, cMuted());
  lv_obj_set_width(Pu.status, 740);
  lv_label_set_long_mode(Pu.status, LV_LABEL_LONG_WRAP);
  lv_obj_align(Pu.status, LV_ALIGN_TOP_LEFT, 32, 122);
  std::string me = "This display: " + panelDisplayId() + "   MAC " + panelMac() + "   No IP address needed: the printer is found by its ID.";
  pairStatus(me, cMuted(), false);

  Pu.kb = keyboard(Pu.bg);
  static const char* kCodeMap[] = {"A", "B", "C", "D", "E", "F", "G", "H", "J", "K", "\n",
                                   "M", "N", "P", "Q", "R", "S", "T", "U", "V", "W", "\n",
                                   "X", "Y", "Z", "2", "3", "4", "5", "6", "7", "8", "\n",
                                   "9", LV_SYMBOL_BACKSPACE, LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""};
  static lv_buttonmatrix_ctrl_t kCodeCtrl[35];
  for (int i = 0; i < 35; i++) kCodeCtrl[i] = (lv_buttonmatrix_ctrl_t)(i == 31 || i == 34 ? 2 : 1);
  lv_keyboard_set_map(Pu.kb, LV_KEYBOARD_MODE_USER_1, kCodeMap, kCodeCtrl);
  lv_keyboard_set_mode(Pu.kb, LV_KEYBOARD_MODE_USER_1);   // code: only letters and numbers that can appear
  lv_obj_set_size(Pu.kb, 780, 300);
  lv_obj_align(Pu.kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(Pu.kb, Pu.code);
  onEvent(Pu.kb, LV_EVENT_READY, [](lv_event_t*) { pairStart(); });
  lv_obj_add_state(Pu.code, LV_STATE_FOCUSED);
  Pu.timer = lv_timer_create([](lv_timer_t*) { pairTick(); }, 250, nullptr);
}

namespace {
void buildSleep() {
  lv_obj_t* c = card(Lc.body, 784, 480 - kTop - 16);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 10, 0);
  label(c, "Sleep after (no touch)", &lv_font_montserrat_16, cText());
  static const uint16_t secs[] = {60, 120, 300, 600, 0};
  static const char* m1[] = {"1 min", "2 min", "5 min", "10 min", "Never", ""};
  lv_obj_t* s1 = segmented(c, m1, 740, 48);
  for (int i = 0; i < 5; i++)
    if (secs[i] == settings().dimAfterSec) lv_buttonmatrix_set_button_ctrl(s1, i, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(s1, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    uint32_t i = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    if (i < 5) { settings().dimAfterSec = secs[i]; settingsSave(); }
  });
  label(c, "When asleep", &lv_font_montserrat_16, cText());
  static const char* m2[] = {"Clock", "Screen off", "Clock, then off", ""};
  lv_obj_t* s2 = segmented(c, m2, 740, 48);
  lv_buttonmatrix_set_button_ctrl(s2, settings().sleepStyle % 3, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(s2, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    uint32_t i = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    if (i < 3) { settings().sleepStyle = i; settingsSave(); }
  });
  lv_obj_t* r = box(c, 740, 44);
  lv_obj_t* sw = lv_switch_create(r);
  if (settings().stayOnPrinting) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_align(sw, LV_ALIGN_LEFT_MID, 0, 0);
  onEvent(sw, LV_EVENT_VALUE_CHANGED, [sw](lv_event_t*) {
    settings().stayOnPrinting = lv_obj_has_state(sw, LV_STATE_CHECKED);
    settingsSave();
  });
  lv_obj_align(label(r, "While printing: show the clock with progress, never fully dark", &lv_font_montserrat_14, cText()), LV_ALIGN_LEFT_MID, 64, 0);
  lv_obj_t* h = label(c, "Clock: big time, date, Wi-Fi and running prints, dimmed. Screen off: dark. Touch anywhere to wake - that first touch never presses a button. "
                         "New alerts wake the screen. With a PIN set, the screen locks when it sleeps.", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(h, 740);
  lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
  lv_obj_t* now = button(c, LV_SYMBOL_EYE_CLOSE "  Sleep now", cBlue(), 200, 48);
  onClick(now, [] { uiSleepNow(); });
  // LCD pixel clock: lower = steadier picture (the LCD reads its image from PSRAM), higher = smoother animation
  label(c, "Screen clock (if the picture shakes, pick a lower one)", &lv_font_montserrat_16, cText());
  static const int mhz[] = {12, 14, 16};
  static const char* m3[] = {"12 MHz  most stable", "14 MHz  default", "16 MHz  fastest", ""};
  lv_obj_t* s3 = segmented(c, m3, 740, 48);
  for (int i = 0; i < 3; i++)
    if (mhz[i] == displayPclkMhz()) lv_buttonmatrix_set_button_ctrl(s3, i, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(s3, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    uint32_t i = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
    if (i >= 3 || mhz[i] == displayPclkMhz()) return;
    int v = mhz[i];
    confirm("Restart with the new screen clock?", "The panel restarts in a few seconds.", "Restart", cBlue(), [v] {
      displaySetPclkMhz(v);
      panelRestart();
    });
  });
}

void buildStorage() {
  SdInfo sd = sdInfo();
  lv_obj_t* c = card(Lc.body, 784, 480 - kTop - 16);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 10, 0);
  if (!sd.ready) {
    lv_obj_t* t = label(c, "No micro-SD card found. Insert one (FAT32) and restart the panel. Everything works without it; with a card the panel "
                           "keeps a history of events and can back up its settings.", &lv_font_montserrat_16, cText());
    lv_obj_set_width(t, 740);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    return;
  }
  char b[128];
  snprintf(b, sizeof b, "%s card  •  %.1f GB  •  %.1f GB used", sd.type.c_str(), sd.total / 1e9, sd.used / 1e9);
  label(c, b, &lv_font_montserrat_16, cText());
  lv_obj_t* bar = lv_bar_create(c);
  lv_obj_set_size(bar, 740, 12);
  lv_bar_set_value(bar, sd.total ? (int)(sd.used * 100 / sd.total) : 0, LV_ANIM_OFF);
  lv_obj_t* r = box(c, 740, 52);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_gap(r, 10, 0);
  lv_obj_t* bk = button(r, LV_SYMBOL_SAVE "  Back up settings", cBlue(), 240, 48);
  onClick(bk, [] {
    std::string all = "{\"v\":1,\"printers\":" + storeLoad("printers") + "}";
    toast(sdWrite("/fusedcloud/backup.json", all) ? "Settings saved to the SD card (printers, keys, cameras)" : "Could not write to the card", cGreen());
  });
  lv_obj_t* rs = button(r, LV_SYMBOL_DOWNLOAD "  Restore", cCard2(), 180, 48);
  onClick(rs, [] {
    std::string all;
    if (!sdRead("/fusedcloud/backup.json", all) || all.find("\"printers\":") == std::string::npos) {
      toast("No backup on this card", cAmber());
      return;
    }
    confirm("Restore printers from the SD card?", "Replaces the printer list on this panel. The panel restarts.", "Restore", cAmber(), [all] {
      size_t a = all.find("\"printers\":") + 11, z = all.rfind('}');
      storeSave("printers", all.substr(a, z - a));
      panelRestart();
    });
  });
  label(c, "Event history  (/fusedcloud/events.log)", &lv_font_montserrat_14, cMuted());
  std::string log;
  sdRead("/fusedcloud/events.log", log, 8 * 1024);
  std::string tail;
  int lines = 0;
  for (size_t i = log.size(); i > 0 && lines < 8; i--)
    if (log[i - 1] == '\n' && i != log.size()) { lines++; if (lines == 8) { tail = log.substr(i); break; } }
  if (tail.empty()) tail = log;
  lv_obj_t* lg = label(c, tail.empty() ? "Nothing yet." : tail.c_str(), &lv_font_montserrat_14, cText());
  lv_obj_set_width(lg, 740);
  lv_label_set_long_mode(lg, LV_LABEL_LONG_WRAP);
}

void buildRelay() {
  lv_obj_t* c = card(Lc.body, 784, 480 - kTop - 16);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(c, 8, 0);

  lv_obj_t* topRow = box(c, 748, 40);
  lv_obj_t* st = label(topRow, ("Panel ID: " + panelDisplayId() + "   •   Status: " + cloudRelayStatusText()).c_str(),
                       &lv_font_montserrat_16, cloudRelayStatus() == RelayStatus::Online ? cGreen() : cText());
  lv_obj_align(st, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* sw = lv_switch_create(topRow);
  if (settings().relayOn) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);

  lv_obj_t* form = box(c, 748, 220);
  auto mkField = [&](const char* lbl, const char* val, const char* ph, int x, int y, int w, bool pwd = false) {
    lv_obj_align(label(form, lbl, &lv_font_montserrat_14, cMuted()), LV_ALIGN_TOP_LEFT, x, y);
    lv_obj_t* ta = lv_textarea_create(form);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_text(ta, val);
    lv_textarea_set_placeholder_text(ta, ph);
    if (pwd) lv_textarea_set_password_mode(ta, true);
    lv_obj_set_size(ta, w, 42);
    lv_obj_align(ta, LV_ALIGN_TOP_LEFT, x, y + 20);
    lv_obj_set_style_bg_color(ta, cCard2(), 0);
    lv_obj_set_style_border_width(ta, 0, 0);
    return ta;
  };
  lv_obj_t* fHost = mkField("TLS MQTT Broker (HiveMQ / EMQX / Oracle VPS)", settings().relayHost.c_str(), "e.g. xxx.s1.eu.hivemq.cloud", 0, 0, 520);
  lv_obj_t* fPort = mkField("Port", String(settings().relayPort ? settings().relayPort : 8883).c_str(), "8883", 536, 0, 212);
  lv_obj_t* fUser = mkField("Username", settings().relayUser.c_str(), "broker user", 0, 72, 366);
  lv_obj_t* fPass = mkField("Password / Token", settings().relayPass.c_str(), "broker password", 382, 72, 366, true);

  lv_obj_t* save = button(form, LV_SYMBOL_OK "  Save & Connect", cGreen(), 220, 44);
  lv_obj_align(save, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_t* hint = label(form, "Topic: fusedcloud/<Panel ID>/state  &  /cmd", &lv_font_montserrat_14, cMuted());
  lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 0, -12);

  lv_obj_t* kb = keyboard(Lc.root);
  lv_obj_set_size(kb, 800, 200);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  setVisible(kb, false);
  auto bindKb = [kb](lv_obj_t* ta) {
    onEvent(ta, LV_EVENT_FOCUSED, [kb, ta](lv_event_t*) {
      lv_keyboard_set_textarea(kb, ta);
      setVisible(kb, true);
    });
  };
  bindKb(fHost);
  bindKb(fPort);
  bindKb(fUser);
  bindKb(fPass);
  onEvent(kb, LV_EVENT_READY, [kb](lv_event_t*) { setVisible(kb, false); });
  onEvent(kb, LV_EVENT_CANCEL, [kb](lv_event_t*) { setVisible(kb, false); });

  onClick(save, [sw, fHost, fPort, fUser, fPass, kb] {
    setVisible(kb, false);
    settings().relayOn = lv_obj_has_state(sw, LV_STATE_CHECKED);
    settings().relayHost = lv_textarea_get_text(fHost);
    settings().relayHost.trim();
    int p = atoi(lv_textarea_get_text(fPort));
    settings().relayPort = p > 0 && p <= 65535 ? (uint16_t)p : 8883;
    settings().relayUser = lv_textarea_get_text(fUser);
    settings().relayPass = lv_textarea_get_text(fPass);
    settingsSave();
    cloudRelayReconnect();
    toast(settings().relayOn ? "Cloud Relay saved & connecting" : "Cloud Relay disabled", cGreen());
    show(vRelay);
  });
}

void showNow(View v) {
  if (!Lc.root) return;
#if BAMBU_ONLY
  if (v == vBrands) {   // Bambu-only panel: the printer list is the home screen
    v = vMachines;
    Lc.brand = 0;
  }
#endif
  if (v != Lc.view) Lc.prev = Lc.view;
  Lc.view = v;
  Lc.nowSig.clear();
  Lc.cards.clear();
  Lc.brandStat[0] = Lc.brandStat[1] = Lc.brandWarn[0] = Lc.brandWarn[1] = nullptr;
  Lc.nowRow = Lc.wList = Lc.wNow = Lc.wSpin = nullptr;
  Lc.uState = Lc.uBar = Lc.uBtn = Lc.uWeb = nullptr;
  lv_obj_clean(Lc.root);
  buildTop();
  Lc.body = box(Lc.root, 800, 480 - kTop);
  lv_obj_align(Lc.body, LV_ALIGN_TOP_LEFT, 0, kTop);
  lv_obj_set_style_pad_all(Lc.body, 8, 0);
  lv_obj_remove_flag(Lc.body, LV_OBJ_FLAG_SCROLLABLE);
  switch (v) {
    case vBrands: buildBrands(); break;
    case vMachines: buildMachines(); break;
    case vWifi: buildWifi(); break;
    case vPanel: buildPanel(); break;
    case vUpdates: buildUpdates(); break;
    case vSleep: buildSleep(); break;
    case vStorage: buildStorage(); break;
    case vRelay: buildRelay(); break;
  }
  refreshTop();
  Lc.sig = 0;
}

View gPendingView = vBrands;
bool gShowQueued = false;
void show(View v) {
  gPendingView = v;
  if (gShowQueued) return;
  gShowQueued = true;
  lv_async_call([](void*) {
    gShowQueued = false;
    showNow(gPendingView);
  }, nullptr);
}

uint32_t listSig() {
  uint32_t h = (uint32_t)printers().count() * 31u;
  for (int i = 0; i < printers().count(); i++) {
    h = h * 131u + (uint32_t)brandOf(i) + (printers().slot(i).link.state().klipper.fused ? 7u : 0u);
    for (char c : printers().slot(i).cfg.name) h = h * 31u + (uint8_t)c;
  }
  return h;
}
uint32_t gListSig = 0;
}  // namespace

// ------------------------------------------------------------------ public
void launcherShow(int brand) {
  if (!Lc.root) {
    Lc.root = lv_obj_create(lv_layer_top());
    lv_obj_set_size(Lc.root, 800, 480);
    lv_obj_set_style_bg_color(Lc.root, cBg(), 0);
    lv_obj_set_style_bg_opa(Lc.root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(Lc.root, 0, 0);
    lv_obj_set_style_radius(Lc.root, 0, 0);
    lv_obj_set_style_pad_all(Lc.root, 0, 0);
    lv_obj_remove_flag(Lc.root, LV_OBJ_FLAG_SCROLLABLE);
  } else {
    lv_obj_move_foreground(Lc.root);
  }
  Lc.firstRun = false;
  if (brand >= 0) Lc.brand = brand;
  gListSig = listSig();
  showNow(brand >= 0 ? vMachines : vBrands);
}

void launcherWifiFirst() {
  launcherShow(-1);
  Lc.firstRun = true;
  showNow(vWifi);
}

void launcherClose() {
  if (Lc.root) lv_obj_delete_async(Lc.root);
  Lc = L();
}

bool launcherOpen() { return Lc.root != nullptr; }

void launcherOpenPrinter(int i) {
  if (i < 0 || i >= printers().count()) return;
  if (printers().slot(i).link.removedOnPrinter()) {   // removed on the printer: straight to pairing
    toast("This display was removed on the printer. Type a new access code to pair again.", cAmber());
    fusedPairDialog();
    return;
  }
  printers().setActive(i);
  launcherClose();
  if (isKl(i)) {
    kmodeShow(i, 0);
  } else {
    kmodeClose();
    goTo(Page::Home);
  }
}

void launcherRefresh() {
  if (!Lc.root) return;
  refreshTop();
  uint32_t ls = listSig();
  if (ls != gListSig) {   // printer added / removed / renamed: rebuild the lists
    gListSig = ls;
    if (Lc.view == vBrands || Lc.view == vMachines) show(Lc.view);
    return;
  }
  switch (Lc.view) {
    case vBrands: refreshBrands(); break;
    case vMachines: refreshMachines(); break;
    case vWifi: refreshWifi(); break;
    case vUpdates: refreshUpdates(); break;
    default: break;
  }
}

}  // namespace ui
