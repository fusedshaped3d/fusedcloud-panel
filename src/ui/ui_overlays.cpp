#include <ctime>
// Notifications panel, pop-up alerts, screen lock and PIN keypad.
#include <cstdio>
#include <vector>
#include <cstring>

#include "platform.h"
#include "settings.h"
#include "ui.h"
#include "ui_internal.h"

namespace ui {
namespace {

uint32_t lastSaveUp[kMaxPrinters] = {};
lv_obj_t* popupObj = nullptr;
lv_obj_t* lockObj = nullptr;
lv_obj_t *lockState, *lockDots, *lockMsg;
std::string lockEntry;

lv_obj_t* scrim() {
  lv_obj_t* s = lv_obj_create(lv_layer_top());
  lv_obj_set_size(s, 800, 480);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_60, 0);
  lv_obj_set_style_border_width(s, 0, 0);
  lv_obj_set_style_radius(s, 0, 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

void closePopup() {
  // async: usually called from the pop-up's own button; DELETE handler clears the pointer
  if (popupObj) {
    lv_obj_t* p = popupObj;
    popupObj = nullptr;
    lv_obj_delete_async(p);
  }
}

// A dialog the user is working in (anything modal on the top layer that is not our pop-up).
bool userDialogOpen() {
  lv_obj_t* top = lv_layer_top();
  for (uint32_t i = 0; i < lv_obj_get_child_count(top); i++) {
    lv_obj_t* o = lv_obj_get_child(top, i);
    if (o != popupObj && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) return true;
  }
  return false;
}
std::vector<Event> deferred;   // pop-ups waiting until the user closes their dialog

void popupNow(const Event& e);
void popup(const Event& e) {
  // the same alert is shown once: ignore repeats of the same text for 60 s
  static std::string lastText;
  static uint32_t lastMs = 0;
  if (e.text == lastText && lv_tick_elaps(lastMs) < 60000) return;
  lastText = e.text;
  lastMs = lv_tick_get();
  if (userDialogOpen()) {   // don't cover what the user is doing: short notice now, pop-up later
    deferred.push_back(e);
    if (deferred.size() > 4) deferred.erase(deferred.begin());
    toast(e.text.c_str(), severityColor(e.severity));
    return;
  }
  popupNow(e);
}

void popupNow(const Event& e) {
  closePopup();
  popupObj = scrim();
  // Only forget the pointer if THIS pop-up is the current one: a replaced pop-up is
  // deleted later (async) and must not clear the pointer to its replacement.
  onEvent(popupObj, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == popupObj) popupObj = nullptr;
  });
  lv_obj_t* c = card(popupObj, 460, LV_SIZE_CONTENT);
  lv_obj_center(c);
  lv_obj_set_style_border_width(c, 3, 0);
  lv_obj_set_style_border_color(c, severityColor(e.severity), 0);
  lv_obj_set_style_pad_all(c, 20, 0);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(c, 14, 0);
  label(c, eventSymbol(e.kind), &lv_font_montserrat_40, severityColor(e.severity));
  std::string shortText = e.text.size() > 110 ? e.text.substr(0, 107) + "..." : e.text;   // short description
  lv_obj_t* t = label(c, shortText.c_str(), &lv_font_montserrat_20, cText());
  lv_obj_set_width(t, 410);
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* row = box(c, 410, 56);
  lv_obj_t* ok = button(row, "OK", cBlue(), 190, 56, &lv_font_montserrat_20);
  lv_obj_align(ok, LV_ALIGN_RIGHT_MID, 0, 0);
  onClick(ok, [] { closePopup(); });
  lv_obj_t* more = button(row, LV_SYMBOL_BELL "  All", cCard2(), 190, 56, &lv_font_montserrat_20);
  lv_obj_align(more, LV_ALIGN_LEFT_MID, 0, 0);
  onClick(more, [] {
    closePopup();
    showNotifications();
  });
  // X in the corner closes it too
  lv_obj_t* x = button(c, LV_SYMBOL_CLOSE, cCard2(), 40, 40, &lv_font_montserrat_20);
  lv_obj_add_flag(x, LV_OBJ_FLAG_FLOATING);
  lv_obj_align(x, LV_ALIGN_TOP_RIGHT, 8, -8);
  onClick(x, [] { closePopup(); });
}

bool popupWorthy(const Event& e) {
  switch (e.kind) {
    case EventKind::JobFinished: case EventKind::JobFailed: case EventKind::NeedsUser:
    case EventKind::HmsAlert: case EventKind::BedCool: case EventKind::LayerPause: return true;
    default: return false;
  }
}

void renderLock() {
  std::string dots;
  for (size_t i = 0; i < 4; i++) dots += i < lockEntry.size() ? LV_SYMBOL_BULLET " " : "_ ";
  lv_label_set_text(lockDots, dots.c_str());
}

}  // namespace

Activity& act() { return printers().active().activity; }

const char* eventSymbol(EventKind k) {
  switch (k) {
    case EventKind::JobStarted: return LV_SYMBOL_PLAY;
    case EventKind::JobPaused: return LV_SYMBOL_PAUSE;
    case EventKind::JobResumed: return LV_SYMBOL_PLAY;
    case EventKind::JobFinished: return LV_SYMBOL_OK;
    case EventKind::JobFailed: return LV_SYMBOL_CLOSE;
    case EventKind::NeedsUser: return LV_SYMBOL_WARNING;
    case EventKind::HmsAlert: return LV_SYMBOL_WARNING;
    case EventKind::BedCool: return LV_SYMBOL_DOWNLOAD;
    case EventKind::LayerPause: return LV_SYMBOL_PAUSE;
    case EventKind::MaintenanceDue: return LV_SYMBOL_SETTINGS;
    default: return LV_SYMBOL_BELL;
  }
}

lv_color_t severityColor(Severity s) {
  switch (s) {
    case Severity::Success: return cGreen();
    case Severity::Warning: return cAmber();
    case Severity::Error: return cRed();
    default: return cBlue();
  }
}

std::string fmtWhen(const Event& e) {
  if (e.epoch) {
    std::string s = fmtEpoch(e.epoch);
    if (!s.empty()) return s;
  }
  uint32_t ago = uptimeSec() > e.uptime ? (uptimeSec() - e.uptime) / 60 : 0;
  if (ago < 1) return "just now";
  char b[24];
  if (ago < 60) snprintf(b, sizeof b, "%u min ago", (unsigned)ago);
  else snprintf(b, sizeof b, "%uh ago", (unsigned)(ago / 60));
  return b;
}

void activityBegin() {}  // printers().begin() loads each printer's saved activity

std::string lastKlipperAlert[kMaxPrinters];

void activityTick() {
  Printers& ps = printers();
  int beeps = 0;
  for (int i = 0; i < ps.count(); i++) {
    PrinterSlot& slot = ps.slot(i);
    const PrinterState& s = slot.link.state();
    // Klipper / Fused OS: a new severe alert (Klipper shutdown, AI Guard) opens the Klipper centre
    if (s.klipper.isKlipper && i < (int)kMaxPrinters) {
      bool severe = false;
      std::string a = klipperAlertText(s, severe);
      if (!severe) a.clear();
      if (!a.empty() && a != lastKlipperAlert[i]) {
        std::string text = (ps.count() > 1 ? "[" + slot.cfg.name + "] " : std::string()) + a;
        slot.activity.addEvent(EventKind::HmsAlert, Severity::Error, a, uptimeSec(), epochNow());
        if (settings().popups && !isLocked()) {
          if (!klipperCenterOpen()) klipperCenter(i, 0);
        } else {
          toast(text.c_str(), cRed());
        }
        beeps = 3;
      }
      lastKlipperAlert[i] = a;
    }
    bool linkOnline = slot.link.status() == LinkStatus::Online;
    Commands& cmd = slot.link.cmd();
    for (const std::string& c : slot.activity.update(s, uptimeSec(), epochNow(), cmd))
      if (linkOnline) slot.link.send(c);

    // tool sessions (dryer, heat soak) run per printer
    ToolTick ticks[2] = {slot.dryer.update(s, uptimeSec(), cmd), slot.soak.update(s, uptimeSec(), cmd)};
    for (ToolTick& t : ticks) {
      for (const std::string& c : t.cmds)
        if (linkOnline) slot.link.send(c);
      if (!t.message.empty()) {
        Event e{EventKind::Info, Severity::Success, epochNow(), uptimeSec(),
                (ps.count() > 1 ? "[" + slot.cfg.name + "] " : std::string()) + t.message};
        slot.activity.addEvent(e.kind, e.severity, e.text, e.uptime, e.epoch);
        if (settings().popups && !isLocked()) popup(e);
        beeps = 2;
      }
    }

    // pop-ups held back while a dialog was open
    if (i == 0 && !deferred.empty() && !userDialogOpen() && !popupObj) {
      Event e = deferred.back();   // the newest; older ones are in Notifications
      deferred.clear();
      popupNow(e);
    }

    // pop-ups and beeps from any printer; name it when there are several
    std::string prefix = ps.count() > 1 ? "[" + slot.cfg.name + "] " : "";
    for (const Event& e : slot.activity.fresh()) {
      {   // history on the SD card (if there is one): /fusedcloud/events.log
        char ts[24] = "";
        time_t t = (time_t)e.epoch + settings().tzOffsetMin * 60;
        if (e.epoch) { struct tm tmv; gmtime_r(&t, &tmv); strftime(ts, sizeof ts, "%Y-%m-%d %H:%M", &tmv); }
        sdAppend("/fusedcloud/events.log", std::string(ts) + "  " + slot.cfg.name + "  " + e.text);
      }
      bool attention = e.kind == EventKind::NeedsUser || e.kind == EventKind::HmsAlert;
      if (attention && settings().popups && !isLocked()) {
        if (printerNeedsAttention(s)) errorDialog(i);
      } else if (settings().popups && popupWorthy(e) && !isLocked()) {
        Event shown = e;
        shown.text = prefix + e.text;
        popup(shown);
      }
      if (e.kind == EventKind::JobFinished && slot.activity.automation().beepOnFinish) beeps = 3;
      else if (e.severity == Severity::Error || e.severity == Severity::Warning) beeps = beeps ? beeps : 2;
    }

    // AMS plugged in / removed
    if (s.reports >= 2) {
      AmsSnapshot now = amsSnapshot(s);
      if (!slot.amsPrimed) {
        slot.amsSeen = now;
        slot.amsPrimed = true;
      } else {
        for (const AmsChange& c : diffAms(slot.amsSeen, now, s)) {
          slot.activity.addEvent(EventKind::AmsChange, c.connected ? Severity::Success : Severity::Warning,
                                 prefix + c.text, uptimeSec(), epochNow());
          toast((prefix + c.text).c_str(), c.connected ? cGreen() : cAmber());
          beeps = beeps ? beeps : 1;
        }
        slot.amsSeen = now;
      }
    }

    bool jobEnded = false;
    for (const Event& e : slot.activity.fresh())
      jobEnded |= e.kind == EventKind::JobFinished || e.kind == EventKind::JobFailed;
    if (slot.activity.dirty() && (jobEnded || uptimeSec() - lastSaveUp[i] > 60)) {
      ps.saveActivity(i);
      slot.activity.clearDirty();
      lastSaveUp[i] = uptimeSec();
    }
  }
  if (beeps) uiNoteAttention();   // wake the screen for news
  if (beeps && settings().sound) beep(beeps);
}

void showNotifications() {
  act().markAllRead();
  lv_obj_t* s = scrim();
  lv_obj_t* c = card(s, 600, 420);
  lv_obj_align(c, LV_ALIGN_CENTER, 0, 10);
  lv_obj_t* title = label(c, LV_SYMBOL_BELL "  Notifications", &lv_font_montserrat_20, cText());
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 4);
  lv_obj_t* close = button(c, LV_SYMBOL_CLOSE, cCard2(), 52, 44);
  lv_obj_align(close, LV_ALIGN_TOP_RIGHT, 0, 0);
  onClick(close, [s] { lv_obj_delete_async(s); });
  lv_obj_t* clear = button(c, LV_SYMBOL_TRASH "  Clear", cCard2(), 120, 44);
  lv_obj_align(clear, LV_ALIGN_TOP_RIGHT, -64, 0);

  lv_obj_t* list = lv_obj_create(c);
  lv_obj_set_size(list, 572, 336);
  lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(list, 0, 0);
  lv_obj_set_style_pad_all(list, 0, 0);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(list, 8, 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);

  auto fill = [list] {
    lv_obj_clean(list);
    const auto& ev = act().events();
    if (ev.empty()) {
      label(list, "Nothing yet. Print events, alerts and reminders show up here.", &lv_font_montserrat_16, cMuted());
      return;
    }
    for (auto it = ev.rbegin(); it != ev.rend(); ++it) {
      lv_obj_t* row = lv_obj_create(list);
      lv_obj_set_size(row, 560, 60);
      lv_obj_set_style_bg_color(row, cCard2(), 0);
      lv_obj_set_style_border_width(row, 0, 0);
      lv_obj_set_style_radius(row, 10, 0);
      lv_obj_set_style_pad_hor(row, 12, 0);
      lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_t* ic = label(row, eventSymbol(it->kind), &lv_font_montserrat_20, severityColor(it->severity));
      lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
      lv_obj_t* tx = label(row, it->text.c_str(), &lv_font_montserrat_16, cText());
      lv_label_set_long_mode(tx, LV_LABEL_LONG_DOT);
      lv_obj_set_width(tx, 390);
      lv_obj_align(tx, LV_ALIGN_LEFT_MID, 36, 0);
      lv_obj_t* when = label(row, fmtWhen(*it).c_str(), &lv_font_montserrat_14, cMuted());
      lv_obj_align(when, LV_ALIGN_RIGHT_MID, 0, 0);
    }
  };
  fill();
  onClick(clear, [fill] {
    act().clearEvents();
    fill();
  });
}

// ---------------------------------------------------------- PIN keypad
void pinDialog(const char* title, std::function<void(const std::string&)> onDone) {
  lv_obj_t* s = scrim();
  lv_obj_t* c = card(s, 380, 420);
  lv_obj_center(c);
  label(c, title, &lv_font_montserrat_20, cText());
  lv_obj_t* dots = label(c, "_ _ _ _", &lv_font_montserrat_28, cText());
  lv_obj_align(dots, LV_ALIGN_TOP_MID, 0, 36);
  static const char* map[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n",
                              LV_SYMBOL_CLOSE, "0", LV_SYMBOL_BACKSPACE, ""};
  lv_obj_t* pad = lv_buttonmatrix_create(c);
  lv_buttonmatrix_set_map(pad, map);
  lv_obj_set_size(pad, 352, 300);
  lv_obj_align(pad, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(pad, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(pad, 0, 0);
  lv_obj_set_style_bg_color(pad, cCard2(), LV_PART_ITEMS);
  lv_obj_set_style_text_font(pad, &lv_font_montserrat_28, LV_PART_ITEMS);
  lv_obj_set_style_text_color(pad, cText(), LV_PART_ITEMS);
  auto* entry = new std::string();
  onEvent(pad, LV_EVENT_DELETE, [entry](lv_event_t*) { delete entry; });
  onEvent(pad, LV_EVENT_VALUE_CHANGED, [pad, dots, s, entry, onDone](lv_event_t*) {
    const char* t = lv_buttonmatrix_get_button_text(pad, lv_buttonmatrix_get_selected_button(pad));
    if (!t) return;
    if (!strcmp(t, LV_SYMBOL_CLOSE)) {
      lv_obj_delete_async(s);
      onDone("");
      return;
    }
    if (!strcmp(t, LV_SYMBOL_BACKSPACE)) {
      if (!entry->empty()) entry->pop_back();
    } else if (entry->size() < 4) {
      *entry += t;
    }
    std::string d;
    for (size_t i = 0; i < 4; i++) d += i < entry->size() ? LV_SYMBOL_BULLET " " : "_ ";
    lv_label_set_text(dots, d.c_str());
    if (entry->size() == 4) {
      std::string v = *entry;
      lv_obj_delete_async(s);
      onDone(v);
    }
  });
}

// ---------------------------------------------------------- screen lock
bool isLocked() { return lockObj != nullptr; }

void lockNow() {
  if (lockObj || settings().lockPin.isEmpty()) return;
  closePopup();
  lockEntry.clear();
  lockObj = lv_obj_create(lv_layer_top());
  onEvent(lockObj, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == lockObj) lockObj = nullptr;
  });
  lv_obj_set_size(lockObj, 800, 480);
  lv_obj_set_style_bg_color(lockObj, cBg(), 0);
  lv_obj_set_style_bg_opa(lockObj, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(lockObj, 0, 0);
  lv_obj_set_style_radius(lockObj, 0, 0);
  lv_obj_remove_flag(lockObj, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* left = box(lockObj, 360, 440);
  lv_obj_align(left, LV_ALIGN_LEFT_MID, 30, 0);
  lv_obj_t* ic = label(left, LV_SYMBOL_EYE_CLOSE, &lv_font_montserrat_40, cMuted());
  lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 40);
  lv_obj_t* t = label(left, "Panel locked", &lv_font_montserrat_28, cText());
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 100);
  lockState = label(left, "", &lv_font_montserrat_20, cMuted());
  lv_obj_set_width(lockState, 340);
  lv_label_set_long_mode(lockState, LV_LABEL_LONG_WRAP);
  lv_obj_align(lockState, LV_ALIGN_TOP_LEFT, 0, 150);
  lockMsg = label(left, "Enter PIN to unlock", &lv_font_montserrat_16, cMuted());
  lv_obj_align(lockMsg, LV_ALIGN_BOTTOM_LEFT, 0, -40);

  lv_obj_t* right = card(lockObj, 360, 440);
  lv_obj_align(right, LV_ALIGN_RIGHT_MID, -20, 0);
  lockDots = label(right, "", &lv_font_montserrat_28, cText());
  lv_obj_align(lockDots, LV_ALIGN_TOP_MID, 0, 4);
  renderLock();
  static const char* map[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n",
                              " ", "0", LV_SYMBOL_BACKSPACE, ""};
  lv_obj_t* pad = lv_buttonmatrix_create(right);
  lv_buttonmatrix_set_map(pad, map);
  lv_buttonmatrix_set_button_ctrl(pad, 9, LV_BUTTONMATRIX_CTRL_DISABLED);
  lv_obj_set_style_bg_opa(pad, LV_OPA_TRANSP, LV_PART_ITEMS | LV_STATE_DISABLED);
  lv_obj_set_size(pad, 332, 350);
  lv_obj_align(pad, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(pad, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(pad, 0, 0);
  lv_obj_set_style_bg_color(pad, cCard2(), LV_PART_ITEMS);
  lv_obj_set_style_text_font(pad, &lv_font_montserrat_28, LV_PART_ITEMS);
  lv_obj_set_style_text_color(pad, cText(), LV_PART_ITEMS);
  onEvent(pad, LV_EVENT_VALUE_CHANGED, [pad](lv_event_t*) {
    const char* t = lv_buttonmatrix_get_button_text(pad, lv_buttonmatrix_get_selected_button(pad));
    if (!t || !strcmp(t, " ")) return;
    if (!strcmp(t, LV_SYMBOL_BACKSPACE)) {
      if (!lockEntry.empty()) lockEntry.pop_back();
    } else if (lockEntry.size() < 4) {
      lockEntry += t;
    }
    renderLock();
    if (lockEntry.size() == 4) {
      if (lockEntry == settings().lockPin.c_str()) {
        lv_obj_delete_async(lockObj);  // DELETE handler clears the pointer
      } else {
        lockEntry.clear();
        renderLock();
        lv_label_set_text(lockMsg, LV_SYMBOL_WARNING "  Wrong PIN, try again");
        lv_obj_set_style_text_color(lockMsg, cRed(), 0);
      }
    }
  });
}

void lockRefresh() {
  if (!lockObj) return;
  const PrinterState& s = st();
  std::string t;
  switch (s.job()) {
    case JobState::Running: t = "Printing " + std::to_string(s.progress < 0 ? 0 : s.progress) + "%  •  " + fmtDuration(s.remainingMin) + " left"; break;
    case JobState::Paused: t = "Paused at " + std::to_string(s.progress < 0 ? 0 : s.progress) + "%"; break;
    case JobState::Prepare: t = "Preparing to print"; break;
    case JobState::Finished: t = "Print finished"; break;
    case JobState::Failed: t = "Print failed"; break;
    default: t = online() ? "Idle" : "Printer offline";
  }
  if (!s.file.empty() && s.isPrinting()) t += "\n" + s.file;
  lv_label_set_text(lockState, t.c_str());
}

}  // namespace ui

void uiScreenIdle() {
  if (settings().lockOnDim) ui::lockNow();
}
