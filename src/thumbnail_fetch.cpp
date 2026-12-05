// ESP32: download the current model preview from the hub.
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>

#include "file_service.h"
#include "printers.h"
#include "settings.h"
#include "thumbnail.h"

namespace {
std::string lastFile;
uint32_t lastTryMs = 0;
bool pending = false;
constexpr size_t kMaxPng = 400 * 1024;

String urlEncode(const std::string& s) {
  String out;
  const char* hex = "0123456789ABCDEF";
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
  }
  return out;
}
}  // namespace

void thumbnailLoop(const std::string& file) {
  if (file != lastFile) {
    lastFile = file;
    pending = !file.empty();
    lastTryMs = 0;
    if (file.empty()) thumbnailSetPng(nullptr, 0);
  }
  if (!pending || WiFi.status() != WL_CONNECTED) return;
  if (settings().hubUrl.isEmpty()) {
    // no hub: read the preview straight from the printer's storage (FTPS)
    static uint32_t asked = 0, seen = 0;
    if (!asked || millis() - lastTryMs > 60000) {
      lastTryMs = millis();
      asked = files().jobPreview().version + 1;
      const PrinterState& st = activePrinter().state();
      files().requestJobPreview(st.file, st.gcodeFile);
    }
    FileDetails d = files().jobPreview();
    if (d.version >= asked && d.version != seen) {
      seen = d.version;
      int plate = plateFromGcodeFile(activePrinter().state().gcodeFile);
      for (size_t i = 0; i < d.plates.size(); i++)
        if (d.plates[i] == plate && i < d.thumbs.size() && !d.thumbs[i].empty()) {
          thumbnailSetPng(d.thumbs[i].data(), d.thumbs[i].size());
          pending = false;
        }
    }
    return;
  }
  if (lastTryMs && millis() - lastTryMs < 30000) return;  // retry every 30 s
  lastTryMs = millis();

  HTTPClient http;
  String url = settings().hubUrl + "/api/printers/" + String(printers().active().cfg.serial.c_str()) +
               "/thumbnail.png?file=" + urlEncode(file);
  http.setTimeout(4000);
  if (!http.begin(url)) return;
  int code = http.GET();
  int len = http.getSize();
  if (code == 200 && len > 0 && (size_t)len <= kMaxPng) {
    uint8_t* tmp = (uint8_t*)ps_malloc(len);
    if (tmp) {
      int got = http.getStream().readBytes(tmp, len);
      if (got == len) {
        thumbnailSetPng(tmp, len);
        pending = false;
      }
      free(tmp);
    }
  }
  http.end();
}
