#include "thumbnail.h"

#include <lvgl.h>

#include <cstdlib>
#include <cstring>

namespace {
lv_image_dsc_t dsc;
uint8_t* buf = nullptr;
uint32_t version = 0;
bool hasImage = false;

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
}  // namespace

void thumbnailSetPng(const uint8_t* png, size_t len) {
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  version++;
  hasImage = false;
  // Keep the old picture's bytes alive until a new one replaces them: image
  // widgets may still point at dsc for a frame, and freed bytes would be drawn
  // as raw data.
  if (!png || len < 33 || memcmp(png, sig, 8) != 0) return;

  uint8_t* nb = (uint8_t*)malloc(len);  // large allocations land in PSRAM on ESP32
  if (!nb) return;
  memcpy(nb, png, len);
  lv_image_cache_drop(&dsc);
  free(buf);
  buf = nb;
  memset(&dsc, 0, sizeof(dsc));
  dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  dsc.header.cf = LV_COLOR_FORMAT_RAW;
  dsc.header.w = be32(png + 16);  // IHDR width / height
  dsc.header.h = be32(png + 20);
  dsc.data_size = len;
  dsc.data = buf;
  hasImage = true;
}

const void* thumbnailSrc() { return hasImage ? &dsc : nullptr; }
uint32_t thumbnailVersion() { return version; }
