// Camera screen: live picture of the active printer.
//  * P1 / A1 series: the printer's own camera (JPEG, ~1 fps, port 6000).
//  * X1 / H2 / P2S: their camera is H.264 video the ESP32 cannot decode, so the
//    screen explains that and offers an external camera (MJPEG URL, e.g. an
//    ESP32-CAM pointed at the bed). Any printer can use an external camera.
// Frames are decoded with the tiny JPEG decoder bundled in LVGL and scaled to
// fit, into an RGB565 buffer shown by an lv_image.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "camera_proto.h"
#include "camera_service.h"
#include "profiles.h"
#include "ui_internal.h"
#include "src/libs/tjpgd/tjpgd.h"

namespace ui {
namespace {
constexpr int kAreaW = 800, kAreaH = 384;

struct Cam {
  lv_obj_t *root = nullptr, *img = nullptr, *ph = nullptr, *phText = nullptr, *phBtn = nullptr, *status = nullptr,
           *dot = nullptr, *srcSeg = nullptr, *lightBtn = nullptr, *top = nullptr, *bottom = nullptr, *title = nullptr;
  lv_timer_t* timer = nullptr;
  int printer = -1;
  CamSource src = CamSource::Printer;
  uint32_t seq = 0;
  std::vector<uint8_t> jpeg;
  std::vector<uint16_t> pix;
  lv_image_dsc_t dsc{};
  bool bars = true, unsupported = false;
} C;

// ------------------------------------------------------------ decode
struct Dec {
  const std::vector<uint8_t>* in;
  size_t pos;
  int sw, sh, dw, dh;
  uint16_t* out;
};
size_t inFn(JDEC* jd, uint8_t* buf, size_t n) {
  Dec* d = (Dec*)jd->device;
  size_t left = d->in->size() - d->pos;
  if (n > left) n = left;
  if (buf) memcpy(buf, d->in->data() + d->pos, n);
  d->pos += n;
  return n;
}
int outFn(JDEC* jd, void* bmp, JRECT* r) {
  Dec* d = (Dec*)jd->device;
  const uint8_t* p = (const uint8_t*)bmp;
  for (int y = r->top; y <= r->bottom; y++)
    for (int x = r->left; x <= r->right; x++, p += 3) {
      int ox = x * d->dw / d->sw, oy = y * d->dh / d->sh;   // nearest neighbour down-scale
      if (ox < d->dw && oy < d->dh)
        d->out[oy * d->dw + ox] = (uint16_t)(((p[2] & 0xF8) << 8) | ((p[1] & 0xFC) << 3) | (p[0] >> 3));   // LVGL's TJPGD emits B,G,R
    }
  return 1;
}
bool decode(const std::vector<uint8_t>& jpg, int maxW, int maxH, std::vector<uint16_t>& out, int& w, int& h) {
  static uint8_t* work = nullptr;
  const size_t kWork = 4096;
  if (!work) work = (uint8_t*)lv_malloc(kWork);
  JDEC jd;
  Dec d{&jpg, 0, 0, 0, 0, 0, nullptr};
  if (jd_prepare(&jd, inFn, work, kWork, &d) != JDR_OK) return false;
  d.sw = jd.width;
  d.sh = jd.height;
  float k = std::min(1.f, std::min((float)maxW / d.sw, (float)maxH / d.sh));
  d.dw = std::max(1, (int)(d.sw * k));
  d.dh = std::max(1, (int)(d.sh * k));
  out.assign((size_t)d.dw * d.dh, 0);
  d.out = out.data();
  if (jd_decomp(&jd, outFn, 0) != JDR_OK) return false;
  w = d.dw;
  h = d.dh;
  return true;
}

// ------------------------------------------------------------ helpers
PrinterSlot* slotP() { return C.printer >= 0 && C.printer < printers().count() ? &printers().slot(C.printer) : nullptr; }

void startStream() {
  PrinterSlot* s = slotP();
  if (!s) return;
  cameraStop();
  C.seq = 0;
  const Profile& p = profileFor(s->cfg.model.c_str());
  if (C.src == CamSource::Printer && p.camera == CameraKind::Moonraker) {   // Klipper: Moonraker's webcam (MJPEG)
    const std::string& u = s->link.state().klipper.webcamStream;
    setVisible(C.img, false);
    setVisible(C.ph, true);
    C.unsupported = false;
    if (u.empty()) {
      lv_label_set_text(C.phText, "No webcam set up in Moonraker / Crowsnest for this printer.\nAdd one there, or set an external camera URL.");
      setVisible(C.phBtn, true);
      return;
    }
    setVisible(C.phBtn, false);
    lv_label_set_text(C.phText, "Connecting...");
    cameraStart(CamSource::External, s->cfg.host, "", u);
    return;
  }
  C.unsupported = C.src == CamSource::Printer && p.camera != CameraKind::Jpeg6000;
  bool noUrl = C.src == CamSource::External && s->cfg.camUrl.empty();
  setVisible(C.img, false);
  setVisible(C.ph, true);
  if (C.unsupported) {
    std::string t = s->cfg.model + "'s camera sends H.264 video (RTSPS), which this panel's chip can't decode.\n"
                    "Add an external camera (MJPEG URL, e.g. an ESP32-CAM) to see the bed here,\n"
                    "or watch the printer camera in Bambu Handy / Studio.";
    if (p.camera == CameraKind::None) t = "This model has no camera the panel can read. Add an external camera.";
    lv_label_set_text(C.phText, t.c_str());
    setVisible(C.phBtn, true);
    return;
  }
  if (noUrl) {
    lv_label_set_text(C.phText, "No external camera set for this printer yet.\nAny camera that streams MJPEG over HTTP works "
                                "(ESP32-CAM: http://<ip>:81/stream).");
    setVisible(C.phBtn, true);
    return;
  }
  setVisible(C.phBtn, false);
  lv_label_set_text(C.phText, "Connecting...");
  cameraStart(C.src, s->cfg.host, s->cfg.code, s->cfg.camUrl);
}

void closeCam() {
  cameraStop();
  if (C.timer) lv_timer_delete(C.timer);
  C.timer = nullptr;
  if (C.root) {
    lv_obj_t* o = C.root;
    C.root = nullptr;
    lv_obj_delete_async(o);
  }
}

void urlDialog() {
  PrinterSlot* s = slotP();
  if (!s) return;
  lv_obj_t* bg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(bg, 800, 480);
  lv_obj_set_style_bg_color(bg, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(bg, LV_OPA_80, 0);
  lv_obj_set_style_border_width(bg, 0, 0);
  lv_obj_set_style_radius(bg, 0, 0);
  lv_obj_remove_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* t = label(bg, "External camera URL (MJPEG stream or JPEG snapshot)", &lv_font_montserrat_16, cText());
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 10, 8);
  lv_obj_t* ta = lv_textarea_create(bg);
  lv_textarea_set_one_line(ta, true);
  lv_obj_set_size(ta, 780, 48);
  lv_obj_align(ta, LV_ALIGN_TOP_MID, 0, 36);
  lv_textarea_set_text(ta, s->cfg.camUrl.empty() ? "http://" : s->cfg.camUrl.c_str());
  lv_obj_t* kb = lv_keyboard_create(bg);
  lv_obj_set_size(kb, 800, 300);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(kb, ta);
  lv_obj_t* save = button(bg, LV_SYMBOL_OK "  Save", cGreen(), 140, 44);
  lv_obj_align(save, LV_ALIGN_TOP_RIGHT, -10, 90);
  lv_obj_t* clr = button(bg, "Remove", cCard2(), 120, 44);
  lv_obj_align(clr, LV_ALIGN_TOP_RIGHT, -160, 90);
  lv_obj_t* cancel = button(bg, "Cancel", cCard2(), 120, 44);
  lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, -290, 90);
  auto apply = [bg, ta](bool keep) {
    PrinterSlot* sl = slotP();
    if (sl) {
      std::string u = keep ? lv_textarea_get_text(ta) : "";
      if (u == "http://") u = "";
      if (!u.empty() && !parseCamUrl(u).ok) {
        toast("Use http://host[:port]/path", cRed());
        return;
      }
      printers().setCameraUrl(C.printer, u);
      C.src = u.empty() ? C.src : CamSource::External;
      if (C.srcSeg) lv_buttonmatrix_set_button_ctrl(C.srcSeg, C.src == CamSource::External ? 1 : 0, LV_BUTTONMATRIX_CTRL_CHECKED);
      startStream();
    }
    lv_obj_delete_async(bg);
  };
  onClick(save, [apply] { apply(true); });
  onClick(clr, [apply] { apply(false); });
  onClick(cancel, [bg] { lv_obj_delete_async(bg); });
  lv_obj_add_event_cb(kb, [](lv_event_t* e) {
    lv_obj_t* bgp = (lv_obj_t*)lv_event_get_user_data(e);
    if (lv_event_get_code(e) == LV_EVENT_CANCEL) lv_obj_delete_async(bgp);
  }, LV_EVENT_CANCEL, bg);
}

void setBars(bool on) {
  C.bars = on;
  setVisible(C.top, on);
  setVisible(C.bottom, on);
}

void tick(lv_timer_t*) {
  PrinterSlot* s = slotP();
  if (!C.root || !s) return;
  // new picture?
  if (cameraFrame(C.seq, C.jpeg)) {
    int w = 0, h = 0;
    if (decode(C.jpeg, kAreaW, kAreaH + 96, C.pix, w, h)) {
      lv_image_cache_drop(&C.dsc);
      C.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
      C.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
      C.dsc.header.w = w;
      C.dsc.header.h = h;
      C.dsc.header.stride = w * 2;
      C.dsc.data = (const uint8_t*)C.pix.data();
      C.dsc.data_size = (uint32_t)(C.pix.size() * 2);
      lv_image_set_src(C.img, &C.dsc);
      lv_obj_center(C.img);
      lv_obj_invalidate(C.img);
      setVisible(C.img, true);
      setVisible(C.ph, false);
    }
  }
  CamStatus cs = cameraStatus();
  uint32_t age = cs.lastFrameMs ? (cameraNowMs() - cs.lastFrameMs) / 1000 : 0;
  char b[120];
  if (!cs.running && !C.unsupported) snprintf(b, sizeof b, "Camera off");
  else if (C.unsupported) snprintf(b, sizeof b, "Printer camera not supported on this model");
  else if (!cs.lastFrameMs) snprintf(b, sizeof b, "%s", cs.message.c_str());
  else if (age >= 5) snprintf(b, sizeof b, "Last picture %u s ago  •  %s", (unsigned)age, cs.message.c_str());
  else snprintf(b, sizeof b, "Live  •  %.1f fps  •  %u frames", cs.fps, (unsigned)cs.frames);
  lv_label_set_text(C.status, b);
  bool live = cs.lastFrameMs && age < 5;
  lv_obj_set_style_bg_color(C.dot, live ? cRed() : cMuted(), 0);
  pulse(C.dot, live, 1200);
  if (!cs.lastFrameMs && !C.unsupported && lv_obj_has_flag(C.phBtn, LV_OBJ_FLAG_HIDDEN))
    lv_label_set_text(C.phText, cs.message.empty() ? "Connecting..." : cs.message.c_str());
  // light button mirrors the chamber light
  const PrinterState& st = s->link.state();
  lv_obj_set_style_bg_color(C.lightBtn, st.chamberLight == 1 ? cAmber() : cCard2(), 0);
}
}  // namespace

void cameraOpen(int printerIndex) {
  if (printerIndex < 0 || printerIndex >= printers().count()) return;
  closeCam();
  C = Cam();
  C.printer = printerIndex;
  PrinterSlot& s = printers().slot(printerIndex);
  const Profile& p = profileFor(s.cfg.model.c_str());
  C.src = p.camera == CameraKind::Jpeg6000 || p.camera == CameraKind::Moonraker || s.cfg.camUrl.empty()
              ? CamSource::Printer : CamSource::External;

  C.root = lv_obj_create(lv_layer_top());
  lv_obj_set_size(C.root, 800, 480);
  lv_obj_set_style_bg_color(C.root, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(C.root, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(C.root, 0, 0);
  lv_obj_set_style_radius(C.root, 0, 0);
  lv_obj_set_style_pad_all(C.root, 0, 0);
  lv_obj_remove_flag(C.root, LV_OBJ_FLAG_SCROLLABLE);
  onEvent(C.root, LV_EVENT_DELETE, [](lv_event_t* e) {
    if (lv_event_get_target(e) == C.root || !C.root) {
      if (C.timer) lv_timer_delete(C.timer);
      C.timer = nullptr;
      C.root = nullptr;
      cameraStop();
    }
  });
  fadeIn(C.root, 180);

  // picture (tap toggles the bars for a full view)
  lv_obj_t* area = box(C.root, 800, 480);
  lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
  onClick(area, [] { setBars(!C.bars); });
  C.img = lv_image_create(area);
  lv_obj_center(C.img);
  lv_obj_remove_flag(C.img, LV_OBJ_FLAG_CLICKABLE);
  setVisible(C.img, false);

  C.ph = box(C.root, 700, 220);
  lv_obj_center(C.ph);
  lv_obj_t* icon = label(C.ph, LV_SYMBOL_VIDEO, &lv_font_montserrat_28, cMuted());
  lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 0);
  C.phText = label(C.ph, "", &lv_font_montserrat_16, cText());
  lv_obj_set_width(C.phText, 700);
  lv_label_set_long_mode(C.phText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(C.phText, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(C.phText, LV_ALIGN_TOP_MID, 0, 44);
  C.phBtn = button(C.ph, LV_SYMBOL_PLUS "  Add external camera", cBlue(), 280, 52);
  lv_obj_align(C.phBtn, LV_ALIGN_BOTTOM_MID, 0, 0);
  onClick(C.phBtn, [] { urlDialog(); });

  // top bar
  C.top = lv_obj_create(C.root);
  lv_obj_set_size(C.top, 800, 56);
  lv_obj_align(C.top, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_bg_color(C.top, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(C.top, LV_OPA_60, 0);
  lv_obj_set_style_border_width(C.top, 0, 0);
  lv_obj_set_style_radius(C.top, 0, 0);
  lv_obj_remove_flag(C.top, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* back = button(C.top, LV_SYMBOL_LEFT "  Close", cCard2(), 120, 42);
  lv_obj_align(back, LV_ALIGN_LEFT_MID, 0, 0);
  onClick(back, [] { closeCam(); });
  std::string t = s.cfg.name + "  •  " + s.cfg.model;
  C.title = label(C.top, t.c_str(), &lv_font_montserrat_16, cText());
  lv_obj_align(C.title, LV_ALIGN_LEFT_MID, 136, 0);
  static const char* map[] = {"Printer cam", "External", ""};
  C.srcSeg = segmented(C.top, map, 280, 42);
  lv_obj_align(C.srcSeg, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_buttonmatrix_set_button_ctrl(C.srcSeg, C.src == CamSource::External ? 1 : 0, LV_BUTTONMATRIX_CTRL_CHECKED);
  onEvent(C.srcSeg, LV_EVENT_VALUE_CHANGED, [](lv_event_t* e) {
    C.src = lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)) == 1 ? CamSource::External
                                                                                         : CamSource::Printer;
    startStream();
  });

  // bottom bar
  C.bottom = lv_obj_create(C.root);
  lv_obj_set_size(C.bottom, 800, 60);
  lv_obj_align(C.bottom, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_color(C.bottom, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(C.bottom, LV_OPA_60, 0);
  lv_obj_set_style_border_width(C.bottom, 0, 0);
  lv_obj_set_style_radius(C.bottom, 0, 0);
  lv_obj_remove_flag(C.bottom, LV_OBJ_FLAG_SCROLLABLE);
  C.dot = lv_obj_create(C.bottom);
  lv_obj_set_size(C.dot, 12, 12);
  lv_obj_set_style_radius(C.dot, 6, 0);
  lv_obj_set_style_border_width(C.dot, 0, 0);
  lv_obj_align(C.dot, LV_ALIGN_LEFT_MID, 0, 0);
  C.status = label(C.bottom, "", &lv_font_montserrat_14, cText());
  lv_obj_align(C.status, LV_ALIGN_LEFT_MID, 22, 0);
  C.lightBtn = button(C.bottom, LV_SYMBOL_IMAGE "  Light", cCard2(), 120, 44);
  lv_obj_align(C.lightBtn, LV_ALIGN_RIGHT_MID, 0, 0);
  onClick(C.lightBtn, [] {
    PrinterSlot* sl = slotP();
    if (!sl) return;
    sl->link.send(sl->link.cmd().light(sl->link.state().chamberLight != 1));
  });
  lv_obj_t* urlBtn = button(C.bottom, LV_SYMBOL_SETTINGS "  Camera URL", cCard2(), 170, 44);
  lv_obj_align(urlBtn, LV_ALIGN_RIGHT_MID, -130, 0);
  onClick(urlBtn, [] { urlDialog(); });

  startStream();
  C.timer = lv_timer_create(tick, 100, nullptr);
  tick(nullptr);
}

bool cameraIsOpen() { return C.root != nullptr; }

}  // namespace ui
