// Over-the-air updates for the panel (ESP32).
//
// 1. Online: a JSON manifest at the "update address" (set on the panel, Panel >
//    Updates) names the newest firmware:
//      {"version":"0.11.0","url":"https://.../firmware.bin","sha256":"<64 hex>","notes":"..."}
//    Check compares the version; Install streams the .bin into the spare OTA
//    partition, checks its SHA-256 against the manifest and only then switches.
// 2. From a computer on the same Wi-Fi, only while "Allow update from a computer"
//    is on at the panel (10 minutes): http://<panel-ip>/update (browser upload)
//    or PlatformIO / Arduino IDE network upload (ArduinoOTA, port 3232).
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstring>

#include "../platform.h"

namespace {
WebServer server(80);
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
OtaInfo info;            // guarded by mux (the worker task writes it)
std::string binUrl, binSha;
uint32_t webUntil = 0;   // millis() deadline for computer uploads
bool arduinoOtaOn = false, serverOn = false;
volatile bool busy = false;

void setInfo(OtaState st, int pct, const std::string& msg) {
  portENTER_CRITICAL(&mux);
  info.state = st;
  info.pct = pct;
  if (!msg.empty() || st != OtaState::Installing) info.message = msg;
  portEXIT_CRITICAL(&mux);
}

// "0.11.2" > "0.10.0"
bool newer(const std::string& a, const std::string& b) {
  int x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
  sscanf(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
  sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
  for (int i = 0; i < 3; i++)
    if (x[i] != y[i]) return x[i] > y[i];
  return false;
}

bool begin(HTTPClient& http, WiFiClient& plain, WiFiClientSecure& tls, const std::string& url) {
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setConnectTimeout(8000);
  http.setTimeout(15000);
  if (url.rfind("https://", 0) == 0) {
    // The firmware's integrity comes from the SHA-256 in the manifest; host the
    // manifest somewhere you control.
    tls.setInsecure();
    tls.setHandshakeTimeout(10);
    return http.begin(tls, url.c_str());
  }
  return http.begin(plain, url.c_str());
}

void checkTask(void*) {
  std::string url = otaManifestUrl();
  WiFiClient plain;
  WiFiClientSecure tls;
  HTTPClient http;
  if (url.empty()) {
    setInfo(OtaState::Failed, 0, "No update address set");
  } else if (!begin(http, plain, tls, url)) {
    setInfo(OtaState::Failed, 0, "Bad update address");
  } else {
    int code = http.GET();
    if (code != 200) {
      setInfo(OtaState::Failed, 0, "Server answered " + std::to_string(code));
    } else {
      JsonDocument d;
      if (deserializeJson(d, http.getString().c_str())) {
        setInfo(OtaState::Failed, 0, "The update file is not valid JSON");
      } else {
        std::string v = d["version"] | "", u = d["url"] | "", sh = d["sha256"] | "", notes = d["notes"] | "";
        if (v.empty() || u.empty() || sh.size() != 64) {
          setInfo(OtaState::Failed, 0, "The update file needs version, url and sha256");
        } else {
          binUrl = u;
          binSha = sh;
          for (char& c : binSha) c = tolower(c);
          portENTER_CRITICAL(&mux);
          info.latest = v;
          info.notes = notes;
          portEXIT_CRITICAL(&mux);
          setInfo(newer(v, kPanelFirmwareVersion) ? OtaState::Available : OtaState::UpToDate, 0, "");
        }
      }
    }
    http.end();
  }
  busy = false;
  vTaskDelete(nullptr);
}

std::string installOnce();

void installTask(void*) {
  std::string err = installOnce();
  if (!err.empty() && err.find("Checksum") == std::string::npos && err.find("space") == std::string::npos) {
    setInfo(OtaState::Installing, 0, "Retrying...");   // a dropped connection: try once more
    delay(2000);
    err = installOnce();
  }
  if (err.empty()) {
    setInfo(OtaState::Done, 100, "Updated. Restarting...");
    delay(2500);
    ESP.restart();
  }
  setInfo(OtaState::Failed, 0, err);
  busy = false;
  vTaskDelete(nullptr);
}

std::string installOnce() {
  WiFiClient plain;
  WiFiClientSecure tls;
  HTTPClient http;
  std::string err;
  if (!begin(http, plain, tls, binUrl)) err = "Bad download address";
  int code = err.empty() ? http.GET() : -1;
  if (err.empty() && code != 200) err = "Download failed (" + std::to_string(code) + ")";
  int len = err.empty() ? http.getSize() : 0;
  if (err.empty() && len <= 0) err = "Unknown file size";
  if (err.empty() && !Update.begin(len)) err = "Not enough space for the update";
  if (err.empty()) {
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    WiFiClient* st = http.getStreamPtr();
    static uint8_t buf[4096];
    int got = 0;
    uint32_t lastData = millis();
    while (got < len && err.empty()) {
      size_t avail = st->available();
      if (!avail) {
        if (!http.connected() || millis() - lastData > 20000) err = "Connection lost";
        delay(5);
        continue;
      }
      int n = st->readBytes(buf, std::min(avail, sizeof buf));
      if (n <= 0) continue;
      lastData = millis();
      mbedtls_sha256_update(&sha, buf, n);
      if (Update.write(buf, n) != (size_t)n) err = "Write failed";
      got += n;
      setInfo(OtaState::Installing, (int)((int64_t)got * 100 / len), "");
    }
    uint8_t dig[32];
    mbedtls_sha256_finish(&sha, dig);
    mbedtls_sha256_free(&sha);
    if (err.empty()) {
      char hex[65];
      for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", dig[i]);
      if (binSha != hex) err = "Checksum does not match - update refused";
    }
    if (err.empty() && !Update.end(true)) err = "Update could not be finished";
    if (!err.empty()) Update.abort();
  }
  http.end();
  return err;
}

bool webAllowed() { return webUntil && (int32_t)(webUntil - millis()) > 0; }

const char* kPage =
    "<!doctype html><meta name=viewport content='width=device-width'><title>Touch Panel</title>"
    "<body style='font-family:sans-serif;max-width:520px;margin:24px auto;padding:0 12px'>";

void handleRoot() {
  std::string h = kPage;
  h += "<h2>Touch Panel</h2><p>Firmware ";
  h += kPanelFirmwareVersion;
  h += "<br>Wi-Fi " + std::string(WiFi.SSID().c_str()) + " (" + std::to_string(WiFi.RSSI()) + " dBm)<br>Up " +
       std::to_string(millis() / 60000) + " min</p>";
  h += webAllowed() ? "<p><a href='/update'>Update firmware</a></p>"
                    : "<p>To update from here, switch on <b>Allow update from a computer</b> on the panel (Panel &gt; Updates).</p>";
  server.send(200, "text/html", h.c_str());
}

void handleUpdatePage() {
  if (!webAllowed()) {
    server.send(403, "text/html", (std::string(kPage) + "<p>Switch on <b>Allow update from a computer</b> on the panel first.</p>").c_str());
    return;
  }
  std::string h = kPage;
  h += "<h2>Update firmware</h2><form method=POST enctype=multipart/form-data>"
       "<input type=file name=f accept=.bin> <button>Upload</button></form>"
       "<p>Use the firmware.bin from the build (.pio/build/&lt;env&gt;/firmware.bin).</p>";
  server.send(200, "text/html", h.c_str());
}

bool uploadOk = false;
void handleUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    uploadOk = webAllowed() && Update.begin(UPDATE_SIZE_UNKNOWN);
    if (uploadOk) setInfo(OtaState::Installing, 0, "From a computer");
  } else if (up.status == UPLOAD_FILE_WRITE && uploadOk) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) uploadOk = false;
    setInfo(OtaState::Installing, 0, "Receiving " + std::to_string(up.totalSize / 1024) + " KB from a computer");
  } else if (up.status == UPLOAD_FILE_END && uploadOk) {
    uploadOk = Update.end(true);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    uploadOk = false;
  }
}
void handleUploadDone() {
  if (uploadOk) {
    setInfo(OtaState::Done, 100, "Updated from a computer. Restarting...");
    server.send(200, "text/html", (std::string(kPage) + "<p>Done. The panel restarts now.</p>").c_str());
    delay(1500);
    ESP.restart();
  }
  setInfo(OtaState::Failed, 0, "Upload from a computer failed");
  server.send(400, "text/html", (std::string(kPage) + "<p>Update failed (or not allowed). Nothing was changed.</p>").c_str());
}
}  // namespace

OtaInfo otaInfo() {
  portENTER_CRITICAL(&mux);
  OtaInfo o = info;
  portEXIT_CRITICAL(&mux);
  return o;
}

void otaCheck() {
  if (busy) return;
  busy = true;
  setInfo(OtaState::Checking, 0, "");
  xTaskCreate(checkTask, "ota_check", 12288, nullptr, 1, nullptr);
}

void otaInstall() {
  if (busy || otaInfo().state != OtaState::Available) return;
  busy = true;
  setInfo(OtaState::Installing, 0, "");
  xTaskCreate(installTask, "ota_install", 12288, nullptr, 1, nullptr);
}

std::string otaManifestUrl() {
  std::string u = storeLoad("ota_url");
#if defined(FW_REPO) && defined(FW_ENV)
  if (u.empty()) u = "https://github.com/" FW_REPO "/releases/latest/download/latest-" FW_ENV ".json";   // GitHub releases
#endif
  return u;
}
void otaSetManifestUrl(const std::string& url) {
  std::string u = url;
  while (!u.empty() && (u.back() == ' ' || u.back() == '\n')) u.pop_back();
  storeSave("ota_url", u);
}

void otaAllowWebUpload(bool on) { webUntil = on ? millis() + 600000UL : 0; }
bool otaWebUploadAllowed() { return webAllowed(); }

void otaBeat();   // main.cpp hang watch

void otaBegin() {
  ArduinoOTA.setHostname("touch-panel");
  ArduinoOTA.onStart([] { setInfo(OtaState::Installing, 0, "From a computer"); });
  ArduinoOTA.onProgress([](unsigned int p, unsigned int t) { otaBeat(); setInfo(OtaState::Installing, t ? (int)(p * 100ULL / t) : 0, ""); });
  ArduinoOTA.onEnd([] { setInfo(OtaState::Done, 100, "Updated. Restarting..."); });
  ArduinoOTA.onError([](ota_error_t) { setInfo(OtaState::Failed, 0, "Upload from a computer failed"); });
  server.on("/", HTTP_GET, handleRoot);
  server.on("/update", HTTP_GET, handleUpdatePage);
  server.on("/update", HTTP_POST, handleUploadDone, handleUpload);
}

void otaLoop() {
  bool up = WiFi.status() == WL_CONNECTED;
  // look for a new version by itself: 1 minute after Wi-Fi is up, then every 12 hours (the panel shows a notice)
  static uint32_t upSince = 0, lastAuto = 0;
  if (!up) upSince = 0;
  else if (!upSince) upSince = millis();
  if (up && upSince && millis() - upSince > 60000 && !busy &&
      (!lastAuto || millis() - lastAuto > 12UL * 3600UL * 1000UL)) {
    OtaState st = otaInfo().state;
    if (st != OtaState::Installing && st != OtaState::Done && st != OtaState::Available) {
      lastAuto = millis();
      otaCheck();
    }
  }
  if (up && !serverOn) { server.begin(); serverOn = true; }
  if (serverOn) server.handleClient();
  // ArduinoOTA only listens while the panel allows computer updates
  bool want = up && webAllowed();
  if (want && !arduinoOtaOn) { ArduinoOTA.begin(); arduinoOtaOn = true; }
  if (!want && arduinoOtaOn) { ArduinoOTA.end(); arduinoOtaOn = false; }
  if (arduinoOtaOn) ArduinoOTA.handle();
}
