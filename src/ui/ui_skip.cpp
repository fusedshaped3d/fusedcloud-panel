// Skip parts (Bambu Handy style): the plate's top view with numbered parts;
// tap parts on the picture or in the list, then Skip. Already skipped parts
// are greyed with a cross. Uses top_N.png + pick_N.png from the job's 3MF.
#include <cstdio>
#include <cstring>
#include <set>

#include "file_service.h"
#include "skip_pick.h"
#include "ui_internal.h"

// LVGL's built-in PNG decoder (lodepng inside LVGL). Note: LVGL's copy returns an
// lv_draw_buf_t* (RGBA pixels in ->data), not a plain pixel buffer.
extern "C" unsigned lodepng_decode32(unsigned char** out, unsigned* w, unsigned* h, const unsigned char* in, size_t insize);

namespace ui {
namespace {
constexpr int kBox = 340;   // picture area

struct SkipUi {
  lv_obj_t *root = nullptr, *pic = nullptr, *top = nullptr, *overlay = nullptr, *badges = nullptr, *list = nullptr,
           *info = nullptr, *skipBtn = nullptr, *clearBtn = nullptr, *wait = nullptr, *warn = nullptr;
  lv_timer_t* timer = nullptr;
  uint32_t dataVersion = 0;
  bool loaded = false;
  SkipData data;
  PickMap map;
  std::set<int> selected;
  std::vector<int> skippedShown;
  int dispW = kBox, dispH = kBox, offX = 0, offY = 0;
  lv_image_dsc_t topDsc{}, ovDsc{};
  std::vector<uint8_t> ovBuf;
  std::vector<int> order;   // object ids in display order (numbering)
} S;

bool isSkipped(int id) {
  for (int s : st().skippedObjects)
    if (s == id) return true;
  return false;
}
int numberOf(int id) {
  for (size_t i = 0; i < S.order.size(); i++)
    if (S.order[i] == id) return (int)i + 1;
  return 0;
}
std::string nameOf(int id) {
  for (const SliceObject& o : S.data.objects)
    if (o.id == id) return o.name.empty() ? "Part " + std::to_string(numberOf(id)) : o.name;
  return "Part " + std::to_string(numberOf(id));
}

// Red tint on selected parts, dark grey on skipped ones.
void drawOverlay() {
  if (!S.overlay || S.map.objects.empty()) return;
  int w = S.dispW, h = S.dispH;
  S.ovBuf.assign((size_t)w * h * 4, 0);
  for (int y = 0; y < h; y++) {
    int py = y * S.map.h / h;
    for (int x = 0; x < w; x++) {
      int k = S.map.index[(size_t)py * S.map.w + x * S.map.w / w];
      if (k < 0) continue;
      int id = S.map.objects[k].id;
      uint8_t* q = &S.ovBuf[((size_t)y * w + x) * 4];   // B G R A
      if (isSkipped(id)) { q[0] = 20; q[1] = 20; q[2] = 20; q[3] = 190; }
      else if (S.selected.count(id)) { q[0] = 50; q[1] = 50; q[2] = 235; q[3] = 140; }
    }
  }
  lv_image_cache_drop(&S.ovDsc);
  S.ovDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  S.ovDsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
  S.ovDsc.header.w = (uint32_t)w;
  S.ovDsc.header.h = (uint32_t)h;
  S.ovDsc.header.stride = (uint32_t)w * 4;
  S.ovDsc.data = S.ovBuf.data();
  S.ovDsc.data_size = (uint32_t)S.ovBuf.size();
  lv_image_set_src(S.overlay, &S.ovDsc);
  lv_obj_invalidate(S.overlay);
}

void refreshList();
void placeBadges();
void toggle(int id) {
  if (isSkipped(id)) {
    toast("Already skipped", cMuted());
    return;
  }
  if (S.selected.count(id)) S.selected.erase(id);
  else S.selected.insert(id);
  drawOverlay();
  if (!S.map.objects.empty()) placeBadges();
  refreshList();
}

void refreshList() {
  if (!S.list) return;
  lv_obj_clean(S.list);
  int total = (int)S.order.size(), skipped = 0;
  for (int id : S.order) {
    bool sk = isSkipped(id), sel = S.selected.count(id) > 0;
    skipped += sk;
    lv_obj_t* r = lv_button_create(S.list);
    lv_obj_set_size(r, 330, 48);
    lv_obj_set_style_bg_color(r, sel ? lv_color_hex(0x7f1d1d) : cCard2(), 0);
    lv_obj_set_style_border_width(r, sel ? 2 : 0, 0);
    lv_obj_set_style_border_color(r, cRed(), 0);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_radius(r, 10, 0);
    lv_obj_t* n = label(r, std::to_string(numberOf(id)).c_str(), &lv_font_montserrat_14, lv_color_white());
    lv_obj_set_style_bg_color(n, sk ? cMuted() : sel ? cRed() : cBlue(), 0);
    lv_obj_set_style_bg_opa(n, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(n, 11, 0);
    lv_obj_set_style_pad_hor(n, 7, 0);
    lv_obj_set_style_pad_ver(n, 2, 0);
    lv_obj_align(n, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* t = label(r, nameOf(id).c_str(), &lv_font_montserrat_16, sk ? cMuted() : cText());
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_width(t, 190);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 36, 0);
    lv_obj_t* stt = label(r, sk ? LV_SYMBOL_CLOSE " Skipped" : sel ? LV_SYMBOL_OK " Selected" : "Printing", &lv_font_montserrat_14,
                          sk ? cMuted() : sel ? lv_color_hex(0xfca5a5) : cGreen());
    lv_obj_align(stt, LV_ALIGN_RIGHT_MID, 0, 0);
    if (sk) setEnabled(r, false);
    else onClick(r, [id] { toggle(id); });
  }
  int sel = (int)S.selected.size();
  bool all = total > 0 && sel + skipped >= total;
  bool tooMany = total > 64;
  char b[96];
  snprintf(b, sizeof b, "%d of %d parts selected  •  %d already skipped", sel, total, skipped);
  lv_label_set_text(S.info, b);
  lv_label_set_text(S.warn, tooMany ? LV_SYMBOL_WARNING " The printer only allows skipping on plates with 64 parts or fewer."
                            : all   ? LV_SYMBOL_WARNING " At least one part must keep printing. Use Stop to cancel the whole print."
                                    : "Skipped parts are not printed from now on. This cannot be undone.");
  lv_obj_set_style_text_color(S.warn, tooMany || all ? cAmber() : cMuted(), 0);
  snprintf(b, sizeof b, LV_SYMBOL_CLOSE "  Skip %d", sel);
  lv_label_set_text(lv_obj_get_child(S.skipBtn, 0), b);
  setEnabled(S.skipBtn, sel > 0 && !all && !tooMany && online() && st().isPrinting());
  setEnabled(S.clearBtn, sel > 0);
}

void placeBadges() {
  lv_obj_clean(S.badges);
  for (const PickObject& o : S.map.objects) {
    int x = S.offX + o.cx * S.dispW / S.map.w, y = S.offY + o.cy * S.dispH / S.map.h;
    bool sk = isSkipped(o.id);
    lv_obj_t* b = label(S.badges, sk ? LV_SYMBOL_CLOSE : std::to_string(numberOf(o.id)).c_str(), &lv_font_montserrat_14, lv_color_white());
    lv_obj_set_style_bg_color(b, sk ? lv_color_hex(0x111111) : S.selected.count(o.id) ? cRed() : cBlue(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 11, 0);
    lv_obj_set_style_pad_hor(b, 6, 0);
    lv_obj_set_style_pad_ver(b, 2, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_white(), 0);
    lv_obj_update_layout(b);
    lv_obj_set_pos(b, x - lv_obj_get_width(b) / 2, y - lv_obj_get_height(b) / 2);
  }
}

void loadData() {
  S.loaded = true;
  setVisible(S.wait, false);
  S.order.clear();
  for (const SliceObject& o : S.data.objects) S.order.push_back(o.id);
  // top view
  if (S.data.topPng.size() > 33) {
    const uint8_t* p = S.data.topPng.data();
    memset(&S.topDsc, 0, sizeof S.topDsc);
    S.topDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    S.topDsc.header.cf = LV_COLOR_FORMAT_RAW;
    S.topDsc.header.w = (uint32_t)p[16] << 24 | (uint32_t)p[17] << 16 | (uint32_t)p[18] << 8 | p[19];
    S.topDsc.header.h = (uint32_t)p[20] << 24 | (uint32_t)p[21] << 16 | (uint32_t)p[22] << 8 | p[23];
    S.topDsc.data = S.data.topPng.data();
    S.topDsc.data_size = (uint32_t)S.data.topPng.size();
    uint32_t big = S.topDsc.header.w > S.topDsc.header.h ? S.topDsc.header.w : S.topDsc.header.h;
    S.dispW = big ? (int)(S.topDsc.header.w * kBox / big) : kBox;
    S.dispH = big ? (int)(S.topDsc.header.h * kBox / big) : kBox;
    S.offX = (kBox - S.dispW) / 2;
    S.offY = (kBox - S.dispH) / 2;
    lv_image_set_src(S.top, &S.topDsc);
    lv_image_set_scale(S.top, big ? 256 * kBox / big : 256);
  }
  // pick image -> where each part is
  if (S.data.pickPng.size() > 33) {
    unsigned char* out = nullptr;
    unsigned w = 0, h = 0;
    if (lodepng_decode32(&out, &w, &h, S.data.pickPng.data(), S.data.pickPng.size()) == 0 && out) {
      lv_draw_buf_t* buf = (lv_draw_buf_t*)out;
      if (buf->header.stride == w * 4) {
        analysePick(buf->data, (int)w, (int)h, S.order, S.map);
      } else {   // copy rows if the buffer is padded
        std::vector<uint8_t> rgba((size_t)w * h * 4);
        for (unsigned y = 0; y < h; y++) memcpy(&rgba[(size_t)y * w * 4], buf->data + (size_t)y * buf->header.stride, w * 4);
        analysePick(rgba.data(), (int)w, (int)h, S.order, S.map);
      }
      lv_draw_buf_destroy(buf);
    }
  }
  for (const PickObject& o : S.map.objects)   // parts only found in the picture
    if (numberOf(o.id) == 0) S.order.push_back(o.id);
  if (S.map.objects.empty() || S.data.topPng.empty()) {
    lv_obj_t* l = label(S.pic, S.order.empty() ? "This print file has no part list." : "No plate picture in this file:\nchoose parts from the list.",
                        &lv_font_montserrat_16, cMuted());
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
  } else {
    lv_obj_set_size(S.overlay, S.dispW, S.dispH);
    lv_obj_set_pos(S.overlay, S.offX, S.offY);
    drawOverlay();
    placeBadges();
  }
  refreshList();
}

void tick(lv_timer_t*) {
  if (!S.root) return;
  SkipData d = files().skipData();
  if (!S.loaded && !d.busy && d.version != S.dataVersion) {
    S.dataVersion = d.version;
    S.data = d;
    if (!d.ok) {
      lv_label_set_text(lv_obj_get_child(S.wait, 1), ("Could not read the job file: " + d.error).c_str());
      lv_obj_delete(lv_obj_get_child(S.wait, 0));
      S.loaded = true;
      return;
    }
    loadData();
  }
  // skipped list changed on the printer -> redraw
  if (S.loaded && st().skippedObjects != S.skippedShown) {
    S.skippedShown = st().skippedObjects;
    for (int id : S.skippedShown) S.selected.erase(id);
    drawOverlay();
    placeBadges();
    refreshList();
  }
}

void closeSkip() {
  if (S.timer) {
    lv_timer_delete(S.timer);
    S.timer = nullptr;
  }
  if (S.root) {
    lv_obj_t* o = S.root;
    S.root = nullptr;
    lv_obj_delete_async(o);
  }
}
}  // namespace

void skipObjectsDialog() {
  if (activePrinter().isKlipper()) {   // Klipper: exclude_object list in the Klipper centre
    kmodeShow(printers().activeIndex(), 0);
    return;
  }
  closeSkip();
  lv_image_cache_drop(&S.ovDsc);
  lv_image_cache_drop(&S.topDsc);
  S = SkipUi();
  const PrinterState& s = st();
  S.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(S.root, 800, 480);
  lv_obj_set_style_bg_color(S.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(S.root, LV_OPA_70, 0);
  lv_obj_set_style_border_width(S.root, 0, 0);
  lv_obj_set_style_radius(S.root, 0, 0);
  lv_obj_remove_flag(S.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(S.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == S.root) {
      if (S.timer) lv_timer_delete(S.timer);
      S.timer = nullptr;
      S.root = nullptr;
      S.overlay = nullptr;
      S.list = nullptr;
    }
  });
  lv_obj_t* c = card(S.root, 780, 464);
  lv_obj_center(c);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  fadeIn(c, 180);
  std::string t = LV_SYMBOL_CLOSE "  Skip parts  •  " + s.file;
  lv_obj_t* tl = label(c, t.c_str(), &lv_font_montserrat_20, cText());
  lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
  lv_obj_set_width(tl, 560);

  // picture: top view + overlay + numbered badges; tap a part to select it
  S.pic = lv_obj_create(c);
  lv_obj_set_size(S.pic, kBox, kBox);
  lv_obj_align(S.pic, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_set_style_bg_color(S.pic, lv_color_hex(0x15181c), 0);
  lv_obj_set_style_border_width(S.pic, 0, 0);
  lv_obj_set_style_radius(S.pic, 12, 0);
  lv_obj_set_style_pad_all(S.pic, 0, 0);
  lv_obj_set_style_clip_corner(S.pic, true, 0);
  lv_obj_remove_flag(S.pic, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(S.pic, LV_OBJ_FLAG_CLICKABLE);
  S.top = lv_image_create(S.pic);
  lv_obj_set_size(S.top, kBox, kBox);
  lv_image_set_inner_align(S.top, LV_IMAGE_ALIGN_CENTER);
  lv_obj_remove_flag(S.top, LV_OBJ_FLAG_CLICKABLE);
  S.overlay = lv_image_create(S.pic);
  lv_obj_remove_flag(S.overlay, LV_OBJ_FLAG_CLICKABLE);
  S.badges = box(S.pic, kBox, kBox);
  lv_obj_remove_flag(S.badges, LV_OBJ_FLAG_CLICKABLE);
  onEvent(S.pic, LV_EVENT_CLICKED, [](lv_event_t*) {
    if (S.map.objects.empty()) return;
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    lv_area_t a;
    lv_obj_get_coords(S.pic, &a);
    int x = pt.x - a.x1 - S.offX, y = pt.y - a.y1 - S.offY;
    if (x < 0 || y < 0 || x >= S.dispW || y >= S.dispH) return;
    int id = S.map.objectAt(x * S.map.w / S.dispW, y * S.map.h / S.dispH);
    if (id) toggle(id);
  });
  S.wait = box(S.pic, kBox, kBox);
  lv_obj_t* sp = lv_spinner_create(S.wait);
  lv_obj_set_size(sp, 44, 44);
  lv_obj_align(sp, LV_ALIGN_CENTER, 0, -16);
  lv_obj_t* wl = label(S.wait, "Reading the plate from the printer...", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(wl, kBox - 40);
  lv_label_set_long_mode(wl, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(wl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(wl, LV_ALIGN_CENTER, 0, 30);

  // list + info
  S.list = box(c, 346, 250);
  lv_obj_align(S.list, LV_ALIGN_TOP_RIGHT, 0, 36);
  lv_obj_set_flex_flow(S.list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_gap(S.list, 6, 0);
  lv_obj_add_flag(S.list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(S.list, LV_DIR_VER);
  S.info = label(c, "", &lv_font_montserrat_14, cText());
  lv_obj_align(S.info, LV_ALIGN_TOP_RIGHT, -10, 294);
  S.warn = label(c, "", &lv_font_montserrat_14, cMuted());
  lv_obj_set_width(S.warn, 346);
  lv_label_set_long_mode(S.warn, LV_LABEL_LONG_WRAP);
  lv_obj_align(S.warn, LV_ALIGN_TOP_RIGHT, 0, 316);

  lv_obj_t* close = button(c, "Close", cCard2(), 120, 52);
  lv_obj_align(close, LV_ALIGN_BOTTOM_RIGHT, -284, 0);
  onClick(close, [] { closeSkip(); });
  S.clearBtn = button(c, "Clear", cCard2(), 110, 52);
  lv_obj_align(S.clearBtn, LV_ALIGN_BOTTOM_RIGHT, -164, 0);
  onClick(S.clearBtn, [] {
    S.selected.clear();
    drawOverlay();
    placeBadges();
    refreshList();
  });
  S.skipBtn = button(c, LV_SYMBOL_CLOSE "  Skip", cRed(), 154, 52);
  lv_obj_align(S.skipBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  onClick(S.skipBtn, [] {
    std::vector<int> ids(S.selected.begin(), S.selected.end());
    std::string names;
    for (size_t i = 0; i < ids.size() && i < 4; i++) names += (i ? ", " : "") + nameOf(ids[i]);
    if (ids.size() > 4) names += " and " + std::to_string(ids.size() - 4) + " more";
    std::string msg = "Stop printing " + names +
                      "? The rest of the plate keeps printing. Travel moves and (in multicolour prints) purging and the wipe "
                      "tower still happen.";
    confirm("Skip parts?", msg.c_str(), "Skip", cRed(), [ids] {
      if (send(activePrinter().cmd().skipObjects(ids))) {
        toast(("Skipping " + std::to_string(ids.size()) + (ids.size() == 1 ? " part" : " parts")).c_str(), cRed());
        S.selected.clear();
        refreshList();
      }
    });
  });
  setEnabled(S.skipBtn, false);
  setEnabled(S.clearBtn, false);
  lv_label_set_text(S.info, "");
  lv_label_set_text(S.warn, "Tap parts on the picture or in the list.");

  S.dataVersion = files().skipData().version;   // before the request: PC/demo storage answers at once
  files().requestSkipData(s.file, s.gcodeFile);
  S.timer = lv_timer_create(tick, 250, nullptr);
}

}  // namespace ui
