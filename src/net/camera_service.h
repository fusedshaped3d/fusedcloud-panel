// Live camera for the panel. One stream at a time (the camera screen shows the
// active printer). Runs in a background task on the ESP32; the UI polls for the
// newest JPEG and decodes it with LVGL's TJPGD decoder.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum class CamSource : uint8_t { Printer, External };

struct CamStatus {
  bool running = false, connected = false;
  std::string message;    // "Connecting...", "Wrong access code?", ...
  float fps = 0;
  uint32_t frames = 0;
  uint32_t lastFrameMs = 0;   // millis of the newest frame (0 = none yet)
};

// host / code: printer IP + LAN access code (Printer source); url: external MJPEG / JPEG URL.
void cameraStart(CamSource src, const std::string& host, const std::string& code, const std::string& url);
void cameraStop();
// Copies the newest frame if its sequence number differs from `seq` (then updates seq).
bool cameraFrame(uint32_t& seq, std::vector<uint8_t>& jpeg);
CamStatus cameraStatus();
uint32_t cameraNowMs();
