// Model preview image for the Home screen.
// The printer does not send a preview over MQTT; the hub (Phase 3) pulls the
// .3mf over FTPS, extracts Metadata/plate_N.png and serves it at
//   <hub>/api/printers/<serial>/thumbnail.png
// Without a hub the Home screen shows a placeholder.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// Replace the current image with PNG bytes (copied). Empty = clear.
void thumbnailSetPng(const uint8_t* png, size_t len);
// LVGL image source (lv_image_dsc_t*) or nullptr when there is no image.
const void* thumbnailSrc();
// Bumps every time the image changes, so the UI knows when to redraw.
uint32_t thumbnailVersion();

// ESP32 only: fetch from the hub when the print file changes.
void thumbnailLoop(const std::string& file);
