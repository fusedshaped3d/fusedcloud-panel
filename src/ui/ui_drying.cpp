// Step-by-step drying, matched to the printer and the dryer:
//  * AMS 2 Pro / AMS HT: check the unit is free, unload its filament from the
//    toolhead, (rotate mode) pull the ends out of the feeders, start the dryer,
//    watch temperature / time / humidity, then reload.
//  * Heated bed (any printer): home (nozzle heated first on X1 / H2), park the
//    toolhead and move the bed out of the way (CoreXY: bed to the bottom; bed
//    slinger: gantry up, bed centred), place + cover the spool, heat, dry with a
//    turn-over reminder half way, cool down.
// The left pane animates what the printer / AMS is doing in each step.
#include <cmath>
#include <cstdio>
#include <vector>

#include "ams_info.h"
#include "platform.h"
#include "profiles.h"
#include "ui_internal.h"

namespace ui {
namespace {
enum class Kind { Ams, Bed };
enum class St { Todo, Active, Done, Skip, Blocked };

struct Flow {
  Kind kind = Kind::Bed;
  int printer = -1, unitId = -1, tempC = 0, hours = 0;
  std::string material, model;
  bool rotate = false;
  // progress flags
  bool prepSent = false, placed = false, started = false, unloadSent = false, pulledOut = false, halfWarned = false,
       finished = false, sawDrying = false;
  uint32_t t0 = 0, prepAt = 0, idleSince = 0;
  // ui
  lv_obj_t *root = nullptr, *title = nullptr, *art = nullptr, *artInfo = nullptr, *list = nullptr, *action = nullptr,
           *hint = nullptr;
  std::vector<lv_obj_t*> rowIcon, rowText, rowSpin;
  // art parts
  lv_obj_t *bed = nullptr, *head = nullptr, *cover = nullptr, *spool = nullptr, *amsBox = nullptr, *drop = nullptr, *dropLbl = nullptr;
  lv_obj_t* waves[3] = {};
  int artSig = -1;
  lv_timer_t* timer = nullptr;
  uint32_t ticks = 0;
} F;

struct Row {
  std::string text;
  St st;
};

PrinterSlot* slotP() { return F.printer >= 0 && F.printer < printers().count() ? &printers().slot(F.printer) : nullptr; }

const AmsUnit* unitOf(const PrinterState& s) {
  for (const AmsUnit& u : s.ams)
    if (u.id == F.unitId) return &u;
  return nullptr;
}
bool trayInUnit(int tray, int unitId) {
  if (tray < 0 || tray >= 254) return false;
  return unitId >= 128 ? tray == unitId : tray / 4 == unitId;
}

void closeFlow() {
  if (F.timer) lv_timer_delete(F.timer);
  F.timer = nullptr;
  if (F.root) {
    lv_obj_t* o = F.root;
    F.root = nullptr;
    lv_obj_delete_async(o);
  }
}

// ------------------------------------------------------------------ steps
std::vector<Row> amsRows(const PrinterState& s, PrinterLink& link, uint32_t now) {
  std::vector<Row> r;
  const AmsUnit* u = unitOf(s);
  std::string un = "this unit";
  for (size_t i = 0; i < s.ams.size(); i++)
    if (s.ams[i].id == F.unitId) un = "AMS " + amsUnitName(s, (int)i);
  bool busyPrint = s.isPrinting() && trayInUnit(s.amsTrayNow, F.unitId);
  bool dryingNow = u && u->dryRemainMin > 0;
  if (dryingNow) F.sawDrying = true;

  // 1 free
  r.push_back({busyPrint ? un + " feeds the running print - drying must wait" : "Check " + un + " is not feeding a print",
               busyPrint ? St::Blocked : St::Done});
  if (busyPrint) return r;
  // 2 unload
  bool loadedHere = trayInUnit(s.amsTrayNow, F.unitId);
  if (loadedHere && !F.unloadSent && !F.started) {
    F.unloadSent = true;
    link.send(link.cmd().amsUnload(220));
  }
  St unload = F.started || (!loadedHere && !F.unloadSent) ? (F.unloadSent ? St::Done : St::Skip)
              : loadedHere ? St::Active : St::Done;
  r.push_back({F.unloadSent || loadedHere ? "Unload the filament from the toolhead" : "Toolhead is not using " + un, unload});
  bool unloaded = unload == St::Done || unload == St::Skip;
  // 3 pull out (rotate mode)
  if (F.rotate)
    r.push_back({"Pull the filament ends out of the feeders and tuck them into the spools",
                 F.pulledOut ? St::Done : unloaded ? St::Active : St::Todo});
  bool ready = unloaded && (!F.rotate || F.pulledOut);
  // 4 start
  if (ready && !F.started) {
    F.started = true;
    F.t0 = now;
    link.send(link.cmd().amsDrying(F.unitId, true, F.tempC, F.hours, F.material, F.rotate));
  }
  bool hot = u && !std::isnan(u->temp) && u->temp >= F.tempC - 6;
  char b[96];
  snprintf(b, sizeof b, "Heat the dryer to %d°C%s", F.tempC, F.rotate ? " (spools turning)" : "");
  r.push_back({b, !F.started ? St::Todo : (hot || F.sawDrying && !dryingNow) ? St::Done : St::Active});
  // 5 drying
  std::string dl = "Dry for " + std::to_string(F.hours) + " h";
  if (dryingNow) dl = "Drying - " + fmtDuration(u->dryRemainMin) + " left";
  bool finished = F.sawDrying && !dryingNow;
  r.push_back({dl, finished ? St::Done : (F.started && hot) ? St::Active : St::Todo});
  // 6 done
  r.push_back({"Done - load filament again", finished ? St::Done : St::Todo});
  F.finished = finished;
  return r;
}

std::vector<Row> bedRows(const PrinterState& s, PrinterSlot& slot, uint32_t now) {
  std::vector<Row> r;
  BuildVolume v = buildVolume(F.model.c_str());
  bool busy = stageIsBusy(s.stage);
  if (s.isPrinting()) {
    r.push_back({"A print is running - the bed can't be used for drying now", St::Blocked});
    return r;
  }
  bool homed = s.homedX() && s.homedY() && s.homedZ();
  if (!busy) {
    if (!F.idleSince) F.idleSince = now;
  } else {
    F.idleSince = 0;
  }
  bool settled = F.prepSent && homed && F.idleSince && now - F.idleSince >= 2 && now - F.prepAt >= 4;
  int hot = homeHeatC(F.model.c_str());
  r.push_back({hot ? "Home all axes (nozzle heats to " + std::to_string(hot) + "°C first)" : "Home all axes",
               !F.prepSent ? St::Todo : homed && !(busy && s.stage == 13) ? St::Done : St::Active});
  r.push_back({v.bedSlinger ? "Raise the gantry and centre the bed" : "Park the toolhead at the back, lower the bed to the bottom",
               settled ? St::Done : F.prepSent && homed ? St::Active : St::Todo});
  r.push_back({"Put the spool flat on the plate and cover it with its box", F.placed ? St::Done : settled ? St::Active : St::Todo});
  bool running = slot.dryer.active();
  bool hotBed = !std::isnan(s.bed) && s.bed >= F.tempC - 3;
  char b[64];
  snprintf(b, sizeof b, "Heat the bed to %d°C", F.tempC);
  r.push_back({b, !F.placed ? St::Todo : (hotBed || F.finished) ? St::Done : St::Active});
  int left = running ? slot.dryer.remainingMin(now) : 0;
  std::string dl = "Dry for " + std::to_string(F.hours) + " h";
  if (running) dl = "Drying - " + fmtDuration(left) + " left";
  if (running && !F.halfWarned && left <= slot.dryer.totalMin() / 2 && slot.dryer.totalMin() >= 120) {
    F.halfWarned = true;
    toast("Half way: turn the spool over for even drying", cAmber());
  }
  if (F.placed && !running) F.finished = true;
  r.push_back({dl, F.finished ? St::Done : (F.placed && hotBed) ? St::Active : St::Todo});
  if (slot.dryer.totalMin() >= 120)
    r.push_back({"Turn the spool over half way", F.halfWarned ? St::Done : St::Todo});
  r.push_back({"Bed off - let it cool, then take the spool out", F.finished ? St::Done : St::Todo});
  return r;
}

// ------------------------------------------------------------------ art
lv_obj_t* blk(lv_obj_t* p, int x, int y, int w, int h, uint32_t c, int r = 4) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

void buildBedArt(lv_obj_t* a) {
  // inside of the printer: frame, toolhead, bed (moves), spool + cover on it, heat waves
  blk(a, 20, 10, 360, 6, 0x3a3f46, 3);                       // top / gantry rail
  F.head = blk(a, 170, 16, 46, 50, 0x3a3f46, 9);
  blk(F.head, 9, 10, 28, 28, 0x15171a, LV_RADIUS_CIRCLE);
  F.bed = blk(a, 60, 150, 280, 12, 0x4b525c, 3);
  lv_obj_t* sp = F.spool = blk(a, 160, 96, 80, 54, 0x2b2f35, 6);  // spool seen from the side, on the plate
  lv_obj_set_style_bg_color(sp, lv_color_hex(0x3b82f6), 0);
  lv_obj_set_style_border_width(sp, 6, 0);
  lv_obj_set_style_border_side(sp, (lv_border_side_t)(LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_RIGHT), 0);
  lv_obj_set_style_border_color(sp, lv_color_hex(0x1b1e22), 0);
  lv_obj_remove_flag(F.bed, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(F.bed, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  F.cover = blk(a, 144, 80, 112, 70, 0xc8a46a, 6);       // the box over it
  lv_obj_set_style_bg_opa(F.cover, LV_OPA_30, 0);
  lv_obj_set_style_border_width(F.cover, 2, 0);
  lv_obj_set_style_border_color(F.cover, lv_color_hex(0xc8a46a), 0);
  for (int i = 0; i < 3; i++) {
    F.waves[i] = blk(a, 172 + i * 28, 54, 6, 22, 0xf59e0b, 3);
    lv_obj_set_style_bg_opa(F.waves[i], LV_OPA_0, 0);
  }
}

void buildAmsArt(lv_obj_t* a, const PrinterState& s) {
  const AmsUnit* u = unitOf(s);
  F.amsBox = lv_obj_create(a);
  lv_obj_remove_style_all(F.amsBox);
  int n = u ? amsCaps(u->kind).slots : 4;
  lv_obj_set_size(F.amsBox, n == 1 ? 170 : 380, 150);
  lv_obj_align(F.amsBox, LV_ALIGN_TOP_MID, 0, 6);
  amsBodyStyle(F.amsBox, u ? u->kind : AmsKind::Ams2Pro);
  lv_obj_set_flex_flow(F.amsBox, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(F.amsBox, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(F.amsBox, LV_OBJ_FLAG_SCROLLABLE);
  bool spinning = u && u->dryRemainMin > 0 && F.rotate;
  for (int i = 0; u && i < n; i++)
    spoolTile(F.amsBox, u->trays[i], n == 1 ? 140 : 86, 136, false, false, std::to_string(i + 1), spinning);
  for (int i = 0; i < 3; i++) {   // warm air rising inside the lid
    F.waves[i] = blk(F.amsBox, (n == 1 ? 40 : 110) + i * 34, 4, 6, 16, 0xf59e0b, 3);
    lv_obj_add_flag(F.waves[i], LV_OBJ_FLAG_FLOATING);
    lv_obj_set_style_bg_opa(F.waves[i], LV_OPA_0, 0);
  }
  // humidity water drop
  F.drop = blk(a, 150, 170, 34, 34, 0x3b82f6, LV_RADIUS_CIRCLE);
  lv_obj_set_style_radius(F.drop, 17, 0);
  lv_obj_t* tipd = blk(a, 159, 160, 16, 16, 0x3b82f6, 2);
  lv_obj_set_style_transform_rotation(tipd, 450, 0);
  lv_obj_set_style_transform_pivot_x(tipd, 8, 0);
  lv_obj_set_style_transform_pivot_y(tipd, 8, 0);
  lv_obj_move_background(tipd);
  F.dropLbl = label(a, "", &lv_font_montserrat_20, cText());
  lv_obj_align_to(F.dropLbl, F.drop, LV_ALIGN_OUT_RIGHT_MID, 10, 0);
}

void tickArt(const PrinterState& s, PrinterSlot& slot) {
  F.ticks++;
  float ph = F.ticks * 0.35f;
  bool heating;
  if (F.kind == Kind::Bed) {
    BuildVolume v = buildVolume(F.model.c_str());
    // bed / gantry position follows the steps: down (CoreXY) or gantry up (slinger) once prepared
    bool moved = F.prepSent && s.homedZ() && (!stageIsBusy(s.stage) || F.placed);
    int bedY = v.bedSlinger ? 170 : (moved ? 196 : 120);
    int by = lv_obj_get_y(F.bed) + (bedY - lv_obj_get_y(F.bed)) / 4;
    lv_obj_set_y(F.bed, by);
    lv_obj_set_y(F.spool, by - 54);
    lv_obj_set_y(F.cover, by - 70);
    for (int i = 0; i < 3; i++) lv_obj_set_y(F.waves[i], by - 96);
    int hx = moved ? (v.bedSlinger ? 170 : 300) : 170, hy = v.bedSlinger && moved ? 6 : 16;
    lv_obj_set_pos(F.head, lv_obj_get_x(F.head) + (hx - lv_obj_get_x(F.head)) / 4, hy);
    setVisible(F.cover, F.placed);
    setVisible(F.spool, F.placed);
    float bed = std::isnan(s.bed) ? 25 : s.bed;
    lv_obj_set_style_bg_color(F.bed, bed > 40 ? tempColor(bed) : lv_color_hex(0x4b525c), 0);
    heating = slot.dryer.active();
    char b[64];
    snprintf(b, sizeof b, "Bed %d°C / %d°C", (int)lroundf(bed), heating ? slot.dryer.targetC() : 0);
    lv_label_set_text(F.artInfo, b);
    lv_obj_set_style_text_color(F.artInfo, tempColor(bed), 0);
  } else {
    const AmsUnit* u = unitOf(s);
    heating = u && u->dryRemainMin > 0;
    // rebuild spools when rotation starts / stops so they spin
    int sig = heating ? 1 : 0;
    if (sig != F.artSig) {
      F.artSig = sig;
      lv_obj_clean(F.art);
      buildAmsArt(F.art, s);
      F.artInfo = label(F.art, "", &lv_font_montserrat_16, cText());
      lv_obj_align(F.artInfo, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    int hum = u ? (u->humidityPct >= 0 ? u->humidityPct : u->humidity * 20) : 0;
    lv_label_set_text_fmt(F.dropLbl, "%d%%", hum);
    lv_obj_set_style_bg_color(F.drop, hum >= 40 ? cAmber() : lv_color_hex(0x3b82f6), 0);
    char b[80];
    if (u && !std::isnan(u->temp))
      snprintf(b, sizeof b, "Dryer %d°C / %d°C", (int)lroundf(u->temp), heating ? F.tempC : 0);
    else
      snprintf(b, sizeof b, "Dryer --");
    lv_label_set_text(F.artInfo, b);
  }
  for (int i = 0; i < 3; i++) {
    if (!F.waves[i]) continue;
    float k = (sinf(ph + i * 2.1f) + 1) / 2;
    lv_obj_set_style_bg_opa(F.waves[i], heating ? (lv_opa_t)(60 + k * 150) : LV_OPA_0, 0);
    lv_obj_set_style_translate_y(F.waves[i], heating ? -(int)(k * 10) : 0, 0);
  }
}

// ------------------------------------------------------------------ tick
void tick(lv_timer_t*) {
  PrinterSlot* slot = slotP();
  if (!F.root || !slot) return;
  const PrinterState& s = slot->link.state();
  uint32_t now = uptimeSec();
  std::vector<Row> rows = F.kind == Kind::Ams ? amsRows(s, slot->link, now) : bedRows(s, *slot, now);
  for (size_t i = 0; i < F.rowText.size(); i++) {
    bool has = i < rows.size();
    setVisible(lv_obj_get_parent(F.rowText[i]), has);
    if (!has) continue;
    const Row& r = rows[i];
    lv_label_set_text(F.rowText[i], r.text.c_str());
    bool active = r.st == St::Active;
    lv_label_set_text(F.rowIcon[i], r.st == St::Done ? LV_SYMBOL_OK : r.st == St::Skip ? LV_SYMBOL_MINUS
                                    : r.st == St::Blocked ? LV_SYMBOL_WARNING : active ? "" : LV_SYMBOL_BULLET);
    lv_obj_set_style_text_color(F.rowIcon[i], r.st == St::Done ? cGreen() : r.st == St::Blocked ? cRed() : cMuted(), 0);
    setVisible(F.rowSpin[i], active);
    lv_obj_set_style_text_color(F.rowText[i], r.st == St::Blocked ? cRed() : (active || r.st == St::Done) ? cText() : cMuted(), 0);
  }
  // the one button: whatever the current step needs from the user
  std::string act;
  lv_color_t col = cCard2();
  bool blocked = !rows.empty() && rows[0].st == St::Blocked;
  if (blocked) {
    act = "Close";
  } else if (F.kind == Kind::Ams) {
    bool needPull = false;
    for (const Row& r : rows) needPull |= r.st == St::Active && r.text.rfind("Pull", 0) == 0;
    if (F.finished) { act = "OK"; col = cGreen(); }
    else if (needPull) { act = "Done - filament is out"; col = cBlue(); }
    else if (F.started) { act = "Stop drying"; col = cRed(); }
    else act = "Cancel";
  } else {
    bool placeNow = rows.size() > 2 && rows[2].st == St::Active;
    if (F.finished) { act = "OK"; col = cGreen(); }
    else if (placeNow) { act = "Spool covered - start heating"; col = cGreen(); }
    else if (slot->dryer.active()) { act = "Stop drying"; col = cRed(); }
    else act = "Cancel";
  }
  lv_label_set_text(lv_obj_get_child(F.action, 0), act.c_str());
  lv_obj_set_style_bg_color(F.action, col, 0);
  if (F.finished && F.kind == Kind::Bed) lv_label_set_text(F.title, LV_SYMBOL_OK "  Filament dried");
  if (F.finished && F.kind == Kind::Ams) lv_label_set_text(F.title, LV_SYMBOL_OK "  Drying finished");
  tickArt(s, *slot);
}

void onAction() {
  PrinterSlot* slot = slotP();
  if (!slot) return closeFlow();
  std::string t = lv_label_get_text(lv_obj_get_child(F.action, 0));
  if (t.rfind("Done - filament", 0) == 0) { F.pulledOut = true; return; }
  if (t.rfind("Spool covered", 0) == 0) {
    F.placed = true;
    slot->dryer.start(F.tempC, F.hours * 60, uptimeSec(), !profileFor(F.model.c_str()).openFrame);
    return;
  }
  if (t == "Stop drying") {
    confirm("Stop drying?", "The heater switches off.", "Stop", cRed(), [] {
      PrinterSlot* sl = slotP();
      if (!sl) return;
      if (F.kind == Kind::Ams) sl->link.send(sl->link.cmd().amsDrying(F.unitId, false, 0, 0, "", false));
      else
        for (const std::string& c : sl->dryer.stop(sl->link.cmd(), "").cmds) sl->link.send(c);
      closeFlow();
    });
    return;
  }
  closeFlow();
}

void openFlow(const char* title) {
  closeFlow();
  F.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(F.root, 800, 480);
  lv_obj_set_style_bg_color(F.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(F.root, LV_OPA_70, 0);
  lv_obj_set_style_border_width(F.root, 0, 0);
  lv_obj_set_style_radius(F.root, 0, 0);
  lv_obj_remove_flag(F.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(F.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == F.root || !F.root) {
      if (F.timer) lv_timer_delete(F.timer);
      F.timer = nullptr;
      F.root = nullptr;
    }
  });
  lv_obj_t* c = card(F.root, 780, 464);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 200);
  F.title = label(c, title, &lv_font_montserrat_20, cText());
  lv_obj_align(F.title, LV_ALIGN_TOP_LEFT, 0, 0);
  PrinterSlot* slot = slotP();
  std::string who = slot ? slot->cfg.name + "  •  " + slot->cfg.model : "";
  lv_obj_t* chip = label(c, who.c_str(), &lv_font_montserrat_14, cMuted());
  lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, 0, 4);

  lv_obj_t* pane = lv_obj_create(c);
  lv_obj_set_size(pane, 430, 330);
  lv_obj_align(pane, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_style_bg_color(pane, lv_color_hex(0x15181c), 0);
  lv_obj_set_style_border_width(pane, 0, 0);
  lv_obj_set_style_radius(pane, 16, 0);
  lv_obj_set_style_pad_all(pane, 12, 0);
  lv_obj_remove_flag(pane, LV_OBJ_FLAG_SCROLLABLE);
  F.art = box(pane, 406, 306);
  lv_obj_add_flag(F.art, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  if (F.kind == Kind::Bed) buildBedArt(F.art);
  F.artInfo = label(F.art, "", &lv_font_montserrat_16, cText());
  lv_obj_align(F.artInfo, LV_ALIGN_BOTTOM_MID, 0, 0);

  lv_obj_t* list = box(c, 316, 340);
  lv_obj_align(list, LV_ALIGN_TOP_RIGHT, 0, 36);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(list, 2, 0);
  F.rowIcon.clear();
  F.rowText.clear();
  F.rowSpin.clear();
  for (int i = 0; i < 7; i++) {
    lv_obj_t* r = box(list, 316, 46);
    lv_obj_t* ic = label(r, "", &lv_font_montserrat_20, cMuted());
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 4, 0);
    lv_obj_t* sp = lv_spinner_create(r);
    lv_obj_set_size(sp, 24, 24);
    lv_obj_set_style_arc_width(sp, 4, 0);
    lv_obj_set_style_arc_width(sp, 4, LV_PART_INDICATOR);
    lv_obj_align(sp, LV_ALIGN_LEFT_MID, 0, 0);
    setVisible(sp, false);
    lv_obj_t* t = label(r, "", &lv_font_montserrat_14, cMuted());
    lv_obj_set_width(t, 272);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 38, 0);
    F.rowIcon.push_back(ic);
    F.rowText.push_back(t);
    F.rowSpin.push_back(sp);
  }
  F.action = button(c, "Cancel", cCard2(), 330, 52);
  lv_obj_align(F.action, LV_ALIGN_BOTTOM_RIGHT, -130, 0);
  onClick(F.action, [] { onAction(); });
  lv_obj_t* hide = button(c, "Hide", cCard2(), 120, 52);
  lv_obj_align(hide, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(hide, [] { closeFlow(); });
  F.hint = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_align(F.hint, LV_ALIGN_BOTTOM_LEFT, 0, -16);
  F.timer = lv_timer_create(tick, 150, nullptr);
  tick(nullptr);
}
}  // namespace

void dryingFlowAms(int printerIndex, int unitId, int tempC, int hours, const std::string& material, bool rotate) {
  if (printerIndex < 0 || printerIndex >= printers().count()) return;
  F = Flow();
  F.kind = Kind::Ams;
  F.printer = printerIndex;
  F.unitId = unitId;
  F.tempC = tempC;
  F.hours = hours;
  F.material = material;
  F.rotate = rotate;
  F.model = printers().slot(printerIndex).cfg.model;
  F.t0 = uptimeSec();
  openFlow((LV_SYMBOL_CHARGE "  Drying " + material + " in the AMS").c_str());
}

void dryingFlowBed(int printerIndex, int tempC, int hours, const std::string& material) {
  if (printerIndex < 0 || printerIndex >= printers().count()) return;
  F = Flow();
  F.kind = Kind::Bed;
  F.printer = printerIndex;
  F.tempC = tempC;
  F.hours = hours;
  F.material = material;
  PrinterSlot& slot = printers().slot(printerIndex);
  F.model = slot.cfg.model;
  F.t0 = uptimeSec();
  openFlow((LV_SYMBOL_CHARGE "  Drying " + material + " on the bed").c_str());
  // home + move out of the way right away (the user confirmed the plate is empty)
  F.prepSent = slot.link.send(slot.link.cmd().gcode(dryingPrepareGcode(F.model.c_str())));
  F.prepAt = uptimeSec();
}

}  // namespace ui
