// Farm: every printer on one screen. Each card shows the drawn printer (live:
// light, heat, motion), state, job + progress + finish time, temperatures, the
// filament in use and alerts. Tap a card to make it the active printer.
#include <cmath>
#include <cstdio>

#include "platform.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
struct FarmCard {
  lv_obj_t *card = nullptr, *art = nullptr, *state = nullptr, *job = nullptr, *bar = nullptr, *pct = nullptr,
           *eta = nullptr, *temps = nullptr, *fil = nullptr, *filDot = nullptr, *alert = nullptr, *link = nullptr;
  bool compact = false;
};
FarmCard cards[kMaxPrinters];
lv_obj_t *summary = nullptr, *grid = nullptr;
int built = -1;

void buildCards() {
  lv_obj_clean(grid);
  built = printers().count();
  int n = built;
  int cols = n <= 1 ? 1 : n <= 4 ? 2 : 3;
  int cw = (kContentW - 12 * (cols - 1)) / cols;
  int ch = n <= 2 ? kContentH - 40 : (kContentH - 40 - 12) / 2;
  bool compact = cols == 3;
  for (int i = 0; i < n; i++) {
    FarmCard& f = cards[i];
    f = FarmCard();
    f.compact = compact;
    PrinterSlot& s = printers().slot(i);
    f.card = card(grid, cw, ch);
    lv_obj_add_flag(f.card, LV_OBJ_FLAG_CLICKABLE);
    pressFeedback(f.card);
    onClick(f.card, [i] {
      printers().setActive(i);
      goTo(Page::Home);
    });
    int artW = ch > 250 ? 150 : compact ? 70 : 100, artH = ch > 250 ? 150 : compact ? 76 : 104;
    f.art = printerArt(f.card, artW, artH, s.cfg.model.c_str());
    lv_obj_align(f.art, LV_ALIGN_BOTTOM_LEFT, -4, 4);
    lv_obj_remove_flag(f.art, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* name = label(f.card, s.cfg.name.c_str(), &lv_font_montserrat_16, cText());
    lv_obj_set_size(name, cw - (compact ? 108 : 130), 20);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, -4);
    f.link = label(f.card, s.cfg.model.c_str(), &lv_font_montserrat_14, cMuted());
    lv_obj_align(f.link, LV_ALIGN_TOP_LEFT, 0, 16);
    lv_obj_set_size(f.link, cw - (compact ? 108 : 130), 18);
    lv_label_set_long_mode(f.link, LV_LABEL_LONG_DOT);
    f.state = button(f.card, "", cCard2(), LV_SIZE_CONTENT, 28, &lv_font_montserrat_14);
    lv_obj_set_style_pad_hor(f.state, 10, 0);
    lv_obj_set_style_radius(f.state, 14, 0);
    lv_obj_remove_flag(f.state, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(f.state, LV_ALIGN_TOP_RIGHT, 0, -6);
    int x = artW + 4, w = cw - 28 - x;
    if (compact) {   // 3 columns: drawing smaller, text under the header
      x = artW + 2;
      w = cw - 28 - x;
    }
    f.job = label(f.card, "", &lv_font_montserrat_14, cText());
    lv_obj_set_width(f.job, w);
    lv_label_set_long_mode(f.job, LV_LABEL_LONG_DOT);
    lv_obj_align(f.job, LV_ALIGN_TOP_LEFT, x, 44);
    f.bar = lv_bar_create(f.card);
    lv_obj_set_size(f.bar, w - 52, 10);
    lv_bar_set_range(f.bar, 0, 100);
    lv_obj_set_style_bg_color(f.bar, cCard2(), 0);
    lv_obj_set_style_bg_color(f.bar, cGreen(), LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(f.bar, 600, 0);
    lv_obj_align(f.bar, LV_ALIGN_TOP_LEFT, x, 70);
    f.pct = label(f.card, "", &lv_font_montserrat_16, cText());
    lv_obj_align(f.pct, LV_ALIGN_TOP_RIGHT, 0, 62);
    f.eta = label(f.card, "", &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(f.eta, w);
    lv_label_set_long_mode(f.eta, LV_LABEL_LONG_DOT);
    lv_obj_align(f.eta, LV_ALIGN_TOP_LEFT, x, 88);
    f.temps = label(f.card, "", &lv_font_montserrat_14, cMuted());
    lv_obj_align(f.temps, LV_ALIGN_BOTTOM_LEFT, x, -22);
    f.filDot = lv_obj_create(f.card);
    lv_obj_set_size(f.filDot, 14, 14);
    lv_obj_set_style_radius(f.filDot, 7, 0);
    lv_obj_set_style_border_width(f.filDot, 1, 0);
    lv_obj_set_style_border_color(f.filDot, cMuted(), 0);
    lv_obj_remove_flag(f.filDot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(f.filDot, LV_ALIGN_BOTTOM_LEFT, x, 0);
    f.fil = label(f.card, "", &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(f.fil, w - 20);
    lv_label_set_long_mode(f.fil, LV_LABEL_LONG_DOT);
    lv_obj_align(f.fil, LV_ALIGN_BOTTOM_LEFT, x + 20, 2);
    f.alert = label(f.card, "", &lv_font_montserrat_14, cRed());
    lv_obj_align(f.alert, LV_ALIGN_BOTTOM_RIGHT, 0, 2);
    // the whole card is the button: children must not swallow the tap
    for (uint32_t k = 0; k < lv_obj_get_child_count(f.card); k++) {
      lv_obj_t* ch = lv_obj_get_child(f.card, k);
      lv_obj_remove_flag(ch, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_flag(ch, LV_OBJ_FLAG_EVENT_BUBBLE);
    }
    if (motionOn()) fadeIn(f.card, 150 + i * 80);
  }
  if (n == 0) label(grid, "No printers yet. Add one in Settings > Connection.", &lv_font_montserrat_16, cMuted());
}
}  // namespace

void farmBuild(lv_obj_t* page) {
  built = -1;
  summary = label(page, "", &lv_font_montserrat_16, cText());
  lv_obj_align(summary, LV_ALIGN_TOP_LEFT, 4, 4);
  grid = box(page, kContentW, kContentH - 40);
  lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, 40);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(grid, 12, 0);
  buildCards();
}

void farmRefresh() {
  if (built != printers().count()) buildCards();
  int printing = 0, alerts = 0, idle = 0, offline = 0;
  for (int i = 0; i < built; i++) {
    FarmCard& f = cards[i];
    PrinterSlot& slot = printers().slot(i);
    const PrinterState& s = slot.link.state();
    bool on = slot.link.status() == LinkStatus::Online;
    printerArtSet(f.art, s);
    const char* text = "Offline";
    lv_color_t col = cCard2();
    if (on) switch (s.job()) {
        case JobState::Running: text = "Printing"; col = cGreen(); printing++; break;
        case JobState::Paused: text = "Paused"; col = cAmber(); break;
        case JobState::Prepare: text = "Preparing"; col = cGreen(); printing++; break;
        case JobState::Finished: text = "Finished"; col = cBlue(); idle++; break;
        case JobState::Failed: text = "Failed"; col = cRed(); break;
        default: text = "Idle"; col = cBlue(); idle++; break;
      }
    else offline++;
    if (on && stageIsBusy(s.stage) && s.job() != JobState::Running) text = stageText(s.stage);
    lv_label_set_text(lv_obj_get_child(f.state, 0), text);
    lv_obj_set_style_bg_color(f.state, col, 0);
    bool active = s.job() == JobState::Running || s.job() == JobState::Paused || s.job() == JobState::Prepare;
    std::string file = s.file;
    size_t sl = file.find_last_of('/');
    if (sl != std::string::npos) file = file.substr(sl + 1);
    lv_label_set_text(f.job, active && !file.empty() ? file.c_str() : on ? (f.compact ? "Ready" : "Ready for a new print") : "Not connected");
    int p = active && s.progress >= 0 ? s.progress : 0;
    lv_bar_set_value(f.bar, p, LV_ANIM_ON);
    lv_obj_set_style_bg_color(f.bar, s.job() == JobState::Paused ? cAmber() : cGreen(), LV_PART_INDICATOR);
    lv_label_set_text_fmt(f.pct, active ? "%d%%" : "", p);
    char b[96];
    if (active && s.remainingMin >= 0) {
      char hm[8];
      std::string at = !f.compact && localTimeHM(s.remainingMin, hm, sizeof hm) ? std::string("  •  done at ") + hm : "";
      snprintf(b, sizeof b, "%s left%s", fmtDuration(s.remainingMin).c_str(), at.c_str());
      lv_label_set_text(f.eta, b);
    } else {
      lv_label_set_text(f.eta, "");
    }
    auto t = [](float v) { return std::isnan(v) ? std::string("--") : std::to_string((int)lroundf(v)); };
    std::string tt = "N " + t(s.nozzle) + "°  B " + t(s.bed) + "°" + (std::isnan(s.chamber) || f.compact ? "" : "  C " + t(s.chamber) + "°");
    lv_label_set_text(f.temps, tt.c_str());
    const AmsTray* tr = nullptr;
    std::string where = trayLabel(s, s.amsTrayNow, &tr);
    bool loaded = s.amsTrayNow != 255 && !where.empty() && tr;
    lv_obj_set_style_bg_color(f.filDot, loaded ? trayColor(*tr) : cCard2(), 0);
    std::string fl = loaded ? where + "  " + tr->type : f.compact ? "" : "No filament loaded";
    if (!loaded && s.klipper.isKlipper && !s.klipper.tools.empty()) {   // Klipper: active tool + its spool
      const KlipperTool& kt = s.klipper.tools[std::min<size_t>(s.klipper.activeTool, s.klipper.tools.size() - 1)];
      fl = kt.name + (kt.type.empty() ? "" : "  " + kt.type);
      if (!kt.color.empty()) lv_obj_set_style_bg_color(f.filDot, lv_color_hex(strtoul(kt.color.c_str(), nullptr, 16)), 0);
    }
    lv_label_set_text(f.fil, fl.c_str());
    int al = (int)s.hms.size() + (s.printError ? 1 : 0);
    alerts += al;
    lv_label_set_text_fmt(f.alert, al ? LV_SYMBOL_WARNING " %d" : "", al);
    lv_obj_set_style_border_width(f.card, i == printers().activeIndex() ? 2 : 0, 0);
    lv_obj_set_style_border_color(f.card, cBlue(), 0);
  }
  char b[128];
  snprintf(b, sizeof b, "%d printer%s  •  %d printing  •  %d idle%s%s", built, built == 1 ? "" : "s", printing, idle,
           offline ? ("  •  " + std::to_string(offline) + " offline").c_str() : "",
           alerts ? ("  •  " + std::to_string(alerts) + " alert" + (alerts == 1 ? "" : "s")).c_str() : "");
  lv_label_set_text(summary, b);
}

}  // namespace ui
