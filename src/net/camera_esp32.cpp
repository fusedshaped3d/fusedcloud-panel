#ifdef ARDUINO
#include <Arduino.h>
#include <WiFi.h>

#include <mutex>

#include "camera_proto.h"
#include "camera_service.h"
#include "tls_transport.h"

namespace {
std::mutex mu;
std::vector<uint8_t> frame;
uint32_t frameSeq = 0;
CamStatus status;
CamSource source;
std::string host, code, url;
volatile bool stopReq = false, running = false;
TaskHandle_t task = nullptr;

void setMsg(const char* m, bool connected) {
  std::lock_guard<std::mutex> l(mu);
  status.message = m;
  status.connected = connected;
}

void publish(std::vector<uint8_t>& f) {
  std::lock_guard<std::mutex> l(mu);
  frame.swap(f);
  frameSeq++;
  uint32_t now = millis();
  if (status.lastFrameMs) {
    float dt = (now - status.lastFrameMs) / 1000.f;
    if (dt > 0) status.fps = status.fps ? status.fps * 0.7f + 0.3f / dt : 1.f / dt;
  }
  status.lastFrameMs = now;
  status.frames++;
  status.connected = true;
  status.message = "";
}

void runPrinter() {
  auto t = makeTlsTransport();
  setMsg("Connecting to the printer camera...", false);
  if (!t->tcpConnect(host, 6000, 6000) || !t->handshake(nullptr, 8000)) {
    setMsg("Camera port 6000 not reachable (P1 / A1 series, LAN mode).", false);
    return;
  }
  std::vector<uint8_t> login = bambuCameraLogin(code);
  if (t->write(login.data(), login.size()) != (int)login.size()) {
    setMsg("Camera login failed.", false);
    return;
  }
  setMsg("Waiting for the first picture...", false);
  BambuFrameReader r;
  std::vector<uint8_t> out;
  std::vector<uint8_t> buf(4096);
  uint32_t lastData = millis();
  while (!stopReq) {
    int n = t->read(buf.data(), buf.size(), 1000);
    if (n > 0) {
      lastData = millis();
      if (r.feed(buf.data(), (size_t)n, out)) publish(out);
    } else if (n == 0) {
      setMsg("Printer closed the camera stream (wrong access code?).", false);
      break;
    } else if (millis() - lastData > 10000) {
      setMsg("No pictures for 10 s - reconnecting.", false);
      break;
    }
  }
  t->close();
}

void runExternal() {
  CamUrl u = parseCamUrl(url);
  if (!u.ok) {
    setMsg("Camera URL must look like http://192.168.1.80:81/stream", false);
    return;
  }
  WiFiClient c;
  setMsg("Connecting to the external camera...", false);
  if (!c.connect(u.host.c_str(), u.port, 6000)) {
    setMsg("External camera not reachable.", false);
    return;
  }
  c.printf("GET %s HTTP/1.1\r\nHost: %s\r\nConnection: keep-alive\r\n\r\n", u.path.c_str(), u.host.c_str());
  JpegSplitter sp;
  std::vector<uint8_t> out;
  uint8_t buf[4096];
  uint32_t lastData = millis();
  while (!stopReq && c.connected()) {
    int avail = c.available();
    if (avail > 0) {
      int n = c.read(buf, avail > (int)sizeof buf ? sizeof buf : avail);
      if (n > 0) {
        lastData = millis();
        if (sp.feed(buf, (size_t)n, out)) publish(out);
      }
    } else {
      if (millis() - lastData > 10000) break;
      delay(5);
    }
  }
  c.stop();
  // a snapshot URL (single JPEG per request) ends here; loop() asks again
}

void camLoop(void*) {
  while (!stopReq) {
    if (source == CamSource::Printer) runPrinter();
    else runExternal();
    for (int i = 0; i < 20 && !stopReq; i++) delay(100);   // back off 2 s before reconnecting
  }
  {
    std::lock_guard<std::mutex> l(mu);
    status = CamStatus();
  }
  running = false;
  task = nullptr;
  vTaskDelete(nullptr);
}
}  // namespace

void cameraStart(CamSource src, const std::string& h, const std::string& c, const std::string& u) {
  cameraStop();
  source = src;
  host = h;
  code = c;
  url = u;
  stopReq = false;
  running = true;
  {
    std::lock_guard<std::mutex> l(mu);
    status = CamStatus();
    status.running = true;
    status.message = "Starting...";
    frame.clear();
  }
  xTaskCreatePinnedToCore(camLoop, "camera", 14 * 1024, nullptr, 1, &task, 0);
}

void cameraStop() {
  if (!running) return;
  stopReq = true;
  for (int i = 0; i < 60 && running; i++) delay(50);   // the task notices within ~1 s
}

bool cameraFrame(uint32_t& seq, std::vector<uint8_t>& jpeg) {
  std::lock_guard<std::mutex> l(mu);
  if (frameSeq == seq || frame.empty()) return false;
  jpeg = frame;
  seq = frameSeq;
  return true;
}

CamStatus cameraStatus() {
  std::lock_guard<std::mutex> l(mu);
  return status;
}
uint32_t cameraNowMs() { return millis(); }
#endif
