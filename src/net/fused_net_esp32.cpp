// Fused Display pairing and signed Moonraker access (ESP32).
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_random.h>
#include <fcntl.h>
#include <lwip/sockets.h>

#include <cstring>
#include <ctime>
#include <mutex>
#include <vector>

#include "../core/fused_pair.h"
#include "../platform.h"
#include "board_pins.h"
#include "fused_net.h"

namespace {
std::mutex mdnsMu;
bool mdnsUp = false;
void mdnsBegin() {
  if (!mdnsUp) mdnsUp = MDNS.begin(("touch-panel-" + panelDisplayId().substr(8)).c_str());
}

}  // namespace

bool mdnsResolve(const std::string& hostname, std::string& ip, uint32_t timeoutMs) {
  if (hostname.empty()) return false;
  std::lock_guard<std::mutex> l(mdnsMu);
  mdnsBegin();
  if (!mdnsUp) return false;
  std::string h = hostname;
  size_t dot = h.find(".local");
  if (dot != std::string::npos) h = h.substr(0, dot);
  IPAddress a = MDNS.queryHost(h.c_str(), timeoutMs);
  if (a == IPAddress(0, 0, 0, 0)) return false;
  ip = a.toString().c_str();
  return true;
}

namespace {
long nowUnix() {
  time_t t = time(nullptr);
  return t > 1600000000 ? (long)t : 0;   // 0 = not synced yet
}

int httpRaw(const std::string& url, const char* method, const std::string& body, std::string& out, int timeoutMs,
            const std::vector<std::pair<std::string, std::string>>& hdr) {
  HTTPClient h;
  h.setTimeout(timeoutMs);
  h.setConnectTimeout(std::min(timeoutMs, 3000));
  if (!h.begin(url.c_str())) return -1;
  for (auto& kv : hdr) h.addHeader(kv.first.c_str(), kv.second.c_str());
  int code;
  if (!strcmp(method, "GET")) code = h.GET();
  else if (!strcmp(method, "DELETE")) code = h.sendRequest("DELETE");
  else {
    h.addHeader("Content-Type", "application/json");
    code = h.POST((uint8_t*)body.data(), body.size());
  }
  out.clear();
  if (code > 0) {   // binary-safe (thumbnails are PNG)
    int len = h.getSize();
    WiFiClient* st = h.getStreamPtr();
    uint32_t t0 = millis();
    char buf[1024];
    while (h.connected() && (len < 0 || (int)out.size() < len) && millis() - t0 < 10000 && out.size() < 512 * 1024) {
      size_t n = st->available();
      if (!n) {
        if (len < 0 && !st->connected()) break;
        delay(2);
        continue;
      }
      int r = st->readBytes(buf, n > sizeof buf ? sizeof buf : n);
      if (r <= 0) break;
      out.append(buf, r);
    }
  }
  h.end();
  return code;
}

struct Found {
  std::string id, name, host;
  int dport;
};
std::vector<Found> browse(uint32_t timeoutMs) {
  std::lock_guard<std::mutex> l(mdnsMu);
  mdnsBegin();
  std::vector<Found> v;
  if (!mdnsUp) return v;
  int n = MDNS.queryService("fused", "tcp");
  for (int i = 0; i < n; i++) {
    Found f;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    f.host = MDNS.address(i).toString().c_str();
#else
    f.host = MDNS.IP(i).toString().c_str();
#endif
    f.id = MDNS.txt(i, "id").c_str();
    f.name = MDNS.txt(i, "n").c_str();
    f.dport = MDNS.txt(i, "d").toInt();
    if (f.dport <= 0) f.dport = 7131;
    if (!f.host.empty() && f.host != "0.0.0.0") v.push_back(f);
  }
  (void)timeoutMs;
  return v;
}

// Fallback when Wi-Fi routers block mDNS multicast: fast non-blocking scan of port 7131 on the local /24 subnet.
std::vector<Found> scanSubnet7131(volatile bool* cancel = nullptr) {
  std::vector<Found> v;
  if (WiFi.status() != WL_CONNECTED) return v;
  IPAddress me = WiFi.localIP();
  if (me[0] == 0) return v;
  constexpr int kBatch = 16;
  for (int base = 1; base <= 254 && !(cancel && *cancel); base += kBatch) {
    int fds[kBatch];
    int ips[kBatch];
    int cnt = 0;
    for (int j = 0; j < kBatch && base + j <= 254; j++) {
      int hostByte = base + j;
      if (hostByte == me[3]) continue;
      int fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
      if (fd < 0) continue;
      int fl = lwip_fcntl(fd, F_GETFL, 0);
      lwip_fcntl(fd, F_SETFL, fl | O_NONBLOCK);
      sockaddr_in sa = {};
      sa.sin_family = AF_INET;
      sa.sin_port = htons(7131);
      sa.sin_addr.s_addr = htonl(((uint32_t)me[0] << 24) | ((uint32_t)me[1] << 16) | ((uint32_t)me[2] << 8) | hostByte);
      int rc = lwip_connect(fd, (sockaddr*)&sa, sizeof(sa));
      if (rc == 0 || errno == EINPROGRESS) {
        fds[cnt] = fd;
        ips[cnt] = hostByte;
        cnt++;
      } else {
        lwip_close(fd);
      }
    }
    if (!cnt) continue;
    fd_set wfds;
    FD_ZERO(&wfds);
    int maxfd = -1;
    for (int k = 0; k < cnt; k++) {
      FD_SET(fds[k], &wfds);
      if (fds[k] > maxfd) maxfd = fds[k];
    }
    timeval tv = {0, 140000};   // 140 ms per batch of 16 -> ~2.2 s for whole /24
    if (lwip_select(maxfd + 1, nullptr, &wfds, nullptr, &tv) > 0) {
      for (int k = 0; k < cnt; k++) {
        if (!FD_ISSET(fds[k], &wfds)) continue;
        int err = 0;
        socklen_t el = sizeof(err);
        if (lwip_getsockopt(fds[k], SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0) {
          char ipStr[20];
          snprintf(ipStr, sizeof ipStr, "%u.%u.%u.%u", me[0], me[1], me[2], ips[k]);
          std::string out;
          if (httpRaw(std::string("http://") + ipStr + ":7131/display/info", "GET", "", out, 1500, {}) == 200) {
            JsonDocument d;
            if (!deserializeJson(d, out)) v.push_back({d["id"] | "", d["name"] | "", ipStr, 7131});
          }
        }
      }
    }
    for (int k = 0; k < cnt; k++) lwip_close(fds[k]);
  }
  return v;
}
}  // namespace

std::string panelMac() {
  uint8_t m[6];
  WiFi.macAddress(m);
  char b[20];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return b;
}

std::string panelDisplayId() {
  uint8_t m[6];
  WiFi.macAddress(m);
  return fpair::displayIdFromMac(m);
}

bool fusedAuthFrom(FusedAuth& a, const std::string& id, const std::string& tok) {
  std::vector<uint8_t> t;
  a = FusedAuth();
  if (id.empty() || !fpair::b64d(tok, t) || t.size() != 32) return false;
  memcpy(a.token, t.data(), 32);
  a.printerId = id;
  a.display = panelDisplayId();
  a.on = true;
  return true;
}

int fusedHttp(FusedAuth& a, const std::string& base, const char* method, const std::string& path, const std::string& body,
              std::string& out, int timeoutMs) {
  for (int attempt = 0; attempt < 2; attempt++) {
    long t = nowUnix();
    if (!t) t = (long)(millis() / 1000) + 1700000000L;   // before SNTP: the printer tells us its clock
    fpair::SignedHeaders sh = fpair::sign(a.token, a.display, t + a.clockOffset, esp_random(), method, path, body);
    int code = httpRaw(base + path, method, body, out, timeoutMs,
                       {{"X-Fused-Display", sh.display}, {"X-Fused-Time", sh.time}, {"X-Fused-Nonce", sh.nonce}, {"X-Fused-Sig", sh.sig}});
    if (code != 401) return code;
    JsonDocument d;
    if (deserializeJson(d, out)) return code;
    std::string why = d["code"] | "";
    if (why == "clock" && attempt == 0) {   // our clock is off: take the printer's and retry once
      a.clockOffset = (long)(d["time"] | 0L) - t;
      continue;
    }
    if (why == "not_paired") a.removed = true;
    return code;
  }
  return 401;
}

bool fusedFind(const std::string& id, std::string& host, int& dport, uint32_t timeoutMs) {
  for (const Found& f : browse(timeoutMs))
    if (f.id == id) {
      host = f.host;
      dport = f.dport;
      return true;
    }
  for (const Found& f : scanSubnet7131())
    if (f.id == id) {
      host = f.host;
      dport = f.dport;
      return true;
    }
  return false;
}

// ------------------------------------------------------------------ pairing task
namespace {
std::mutex pmu;
PairProgress prog;
std::string pCode, pHint;
volatile bool pBusy = false, pCancel = false;

void setP(PairStep s, const std::string& msg) {
  std::lock_guard<std::mutex> l(pmu);
  prog.step = s;
  prog.msg = msg;
}

void pairTask(void*) {
  std::vector<Found> cands;
  setP(PairStep::Searching, "Looking for Fused OS printers on this Wi-Fi...");
  if (!pHint.empty()) {   // typed address first
    std::string out;
    std::string host = pHint;
    int port = 7131;
    size_t c = host.find(':');
    if (c != std::string::npos) { port = atoi(host.c_str() + c + 1); host = host.substr(0, c); }
    int hc = httpRaw("http://" + host + ":" + std::to_string(port) + "/display/info", "GET", "", out, 3000, {});
    Serial.printf("[pair] %s:%d/display/info -> %d\n", host.c_str(), port, hc);
    if (hc == 200) {
      JsonDocument d;
      if (!deserializeJson(d, out)) cands.push_back({d["id"] | "", d["name"] | "", host, port});
    } else {
      std::lock_guard<std::mutex> l(pmu);
      prog.step = PairStep::Failed;
      prog.err = "not_found";
      prog.msg = hc < 0 ? "Nothing answers at " + host + ":" + std::to_string(port) +
                              ". The printer needs Fused OS 0.18 or newer (Updates page) with the display service running."
                        : "The printer answered " + std::to_string(hc) + " at " + host + ":" + std::to_string(port) +
                              ". Update Fused OS (0.18.1 or newer) and restart fused-guard.";
      pBusy = false;
      vTaskDelete(nullptr);
    }
  }
  for (int round = 0; round < 2 && cands.empty() && !pCancel; round++)
    for (const Found& f : browse(2500)) cands.push_back(f);
  if (cands.empty() && !pCancel) {
    setP(PairStep::Searching, "Scanning local Wi-Fi for Fused OS (port 7131)...");
    cands = scanSubnet7131(&pCancel);
  }
  Serial.printf("[pair] mDNS found %u Fused OS printer(s)\n", (unsigned)cands.size());
  {
    std::lock_guard<std::mutex> l(pmu);
    prog.found = cands.size();
  }
  if (pCancel) { pBusy = false; vTaskDelete(nullptr); }
  if (cands.empty()) {
    std::lock_guard<std::mutex> l(pmu);
    prog.step = PairStep::Failed;
    prog.err = "not_found";
    prog.msg = "No Fused OS printer found on this Wi-Fi. Type the printer's IP address in the address box, or check: "
               "Fused OS 0.18 or newer, same Wi-Fi, and the code is from Connect phone > Display (not the phone code).";
    pBusy = false;
    vTaskDelete(nullptr);
  }
  setP(PairStep::Pairing, "Checking the code with " + std::to_string(cands.size()) + (cands.size() == 1 ? " printer..." : " printers..."));
  uint8_t rnd[32];
  esp_fill_random(rnd, 32);
  std::string did = panelDisplayId();
  std::string fw = kPanelFirmwareVersion;
  fpair::PairStart ps = fpair::pairRequest(did, "Touch panel " + did.substr(8), fw, kBoardName, pCode, rnd);
  // add network details for the printer's list
  JsonDocument extra;
  deserializeJson(extra, ps.json);
  extra["mac"] = panelMac();
  extra["ssid"] = WiFi.SSID().c_str();
  extra["rssi"] = WiFi.RSSI();
  std::string body;
  serializeJson(extra, body);
  fpair::PairResult best;
  best.err = "expired";
  bool done = false;
  for (const Found& f : cands) {
    if (pCancel) break;
    std::string out;
    int code = httpRaw("http://" + f.host + ":" + std::to_string(f.dport) + "/display/pair", "POST", body, out, 6000, {});
    Serial.printf("[pair] %s:%d/display/pair -> %d %s\n", f.host.c_str(), f.dport, code, out.substr(0, 120).c_str());
    fpair::PairResult r = fpair::pairFinish(ps, did, code, out);
    if (r.ok) {
      std::string tok = fpair::b64e(r.token, 32);
      std::lock_guard<std::mutex> l(pmu);
      prog.step = PairStep::Done;
      prog.printerId = r.printerId;
      prog.name = r.name.empty() ? f.name : r.name;
      prog.host = f.host;
      prog.dport = f.dport;
      prog.token = tok;
      prog.msg = "Paired with " + (prog.name.empty() ? r.printerId : prog.name);
      done = true;
      memset(r.token, 0, 32);
      break;
    }
    if (r.err != "expired" && r.err != "network") best = r;   // this printer is the one showing a code
  }
  memset(ps.sk, 0, 32);
  if (!done) {
    std::lock_guard<std::mutex> l(pmu);
    prog.step = PairStep::Failed;
    prog.err = best.err;
    prog.triesLeft = best.triesLeft;
    prog.msg = best.err == "bad_code" ? "Wrong code." + (best.triesLeft > 0 ? " " + std::to_string(best.triesLeft) + " tries left." : std::string())
               : best.err == "locked" ? "Too many wrong codes. Show a new code on the printer."
               : best.err == "limit"  ? "That printer already has 4 displays. Remove one on the printer first."
               : best.err == "fake_printer" ? "A device answered that does not know the code. Not paired."
                                      : "No printer is showing this code. Open Connect phone > Display on the printer and tap Show access code.";
  }
  pBusy = false;
  vTaskDelete(nullptr);
}
}  // namespace

void fusedPairBegin(const std::string& code, const std::string& hint) {
  if (pBusy) return;
  {
    std::lock_guard<std::mutex> l(pmu);
    prog = PairProgress();
    prog.step = PairStep::Searching;
  }
  pCode = code;
  pHint = hint;
  pCancel = false;
  pBusy = true;
  xTaskCreatePinnedToCore(pairTask, "fpair", 16384, nullptr, 1, nullptr, 0);
}

PairProgress fusedPairPoll() {
  std::lock_guard<std::mutex> l(pmu);
  return prog;
}

void fusedPairCancel() {
  pCancel = true;
  std::lock_guard<std::mutex> l(pmu);
  prog = PairProgress();
}
