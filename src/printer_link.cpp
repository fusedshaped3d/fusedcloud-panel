#include "printer_link.h"

#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <ArduinoJson.h>
#include <HTTPClient.h>

#include "net/fused_net.h"
#include "platform.h"

#include <algorithm>
#include <deque>
#include <mutex>

#include "moonraker.h"
#include "terminal.h"

namespace {
// Full reports can exceed 20 KB on AMS/H2 machines; buffer goes to PSRAM.
constexpr uint16_t kMqttBuffer = 48 * 1024;
// Ask for a full report now and then in case a partial update was missed.
constexpr uint32_t kPushAllEveryMs = 5UL * 60UL * 1000UL;
}  // namespace

struct PrinterLink::Impl {
  WiFiClientSecure tls;
  PubSubClient mqtt{tls};
  // The TLS handshake + MQTT login take seconds (much longer when the printer is off). They run in a
  // short-lived task so the touch screen never freezes; the main loop picks up the result.
  volatile bool connecting = false, connectDone = false, connectOk = false;
  volatile int connectRc = 0;
  String clientId, user, pass;
};

namespace {
void bambuConnectTask(void* arg) {
  auto* im = (PrinterLink::Impl*)arg;
  im->connectOk = im->mqtt.connect(im->clientId.c_str(), im->user.c_str(), im->pass.c_str());
  im->connectRc = im->mqtt.state();
  im->connectDone = true;
  vTaskDelete(nullptr);
}

// HTTP result -> what the user should check
std::string klipperFailText(int code, const std::string& where) {
  if (code == 401 || code == 403)
    return "Moonraker refused this panel (" + std::to_string(code) + "). Add an API key, or add the panel's network to "
           "trusted_clients in moonraker.conf.";
  if (code == 404) return "Something answers at " + where + " but it is not Moonraker. Check the port (usually 7125).";
  if (code == 503) return "Moonraker is up but Klipper is not ready.";
  if (code == -11 || code == -4) return "No reply in time from " + where + ". Printer busy or Wi-Fi weak.";
  if (code < 0) return "Cannot reach " + where + ". Check the IP address and that the printer is on the same Wi-Fi.";
  if (code > 0) return "Printer answered with error " + std::to_string(code) + ".";
  return "Connecting to " + where + "...";
}
}  // namespace

// ---------------------------------------------------------------- Klipper (Moonraker)
// A background task polls Moonraker once a second and runs queued commands, so
// slow HTTP never stalls the touch screen. The main loop applies the answers.
struct PrinterLink::Klipper {
  std::string base, apiKey;
  FusedAuth auth;                 // paired by access code: signed requests through Fused OS
  std::string host, movedHost;    // movedHost: found again at a new IP (main loop saves it)
  int dport = 0, pport = 7125, fails = 0;
  volatile int lastCode = 0;      // last HTTP result (for "why offline")
  std::string hostname;           // Klipper host name (from /printer/info): found again by mDNS if the IP changes
  uint32_t lastHello = 0, lastFind = 0, offlineSince = 0;
  std::mutex mu;
  std::deque<MrRequest> outbox;
  std::string queryPath;                       // set by the main loop from the object list
  std::string listAnswer, queryAnswer, infoAnswer, camAnswer;
  std::deque<std::string> fetch;                               // GET paths asked by the screens
  std::vector<std::pair<std::string, std::string>> fetched;   // path, body
  bool console = false;                                        // poll the console (shown printer only)
  bool needList = true, needCams = true, online = false, stop = false;
  std::string error;
  TaskHandle_t task = nullptr;
  int index = 0;
};

namespace {
bool httpPlain(const std::string& base, const std::string& key, const MrRequest& r, std::string& out, bool get, int* codeOut = nullptr);
// One Moonraker call: straight to Moonraker, or signed through Fused OS for paired printers.
bool httpDo(PrinterLink::Klipper* k, const MrRequest& r, std::string& out, bool get) {
  if (!k->auth.on) {
    std::string base;
    {
      std::lock_guard<std::mutex> l(k->mu);
      base = k->base;
    }
    int code = 0;
    bool ok = httpPlain(base, k->apiKey, r, out, get, &code);
    k->lastCode = code;
    if (code <= 0) k->fails++;
    else k->fails = 0;
    return ok;
  }
  int code = fusedHttp(k->auth, k->base, get ? "GET" : "POST", r.path, get ? std::string() : r.body, out);
  k->lastCode = code;
  if (code <= 0) k->fails++;
  else k->fails = 0;
  return code >= 200 && code < 300;
}

// Paired printer unreachable for a while: look it up by its ID (its IP probably changed).
void fusedRefind(PrinterLink::Klipper* k) {
  if (k->fails < 3 || millis() - k->lastFind < 15000) return;
  if (!k->auth.on) {   // plain Moonraker: ask mDNS for "<hostname>.local"
    std::string hn;
    {
      std::lock_guard<std::mutex> l(k->mu);
      hn = k->hostname;
    }
    k->lastFind = millis();
    std::string ip;
    if (mdnsResolve(hn, ip) && ip != k->host) {
      std::lock_guard<std::mutex> l(k->mu);
      k->host = ip;
      k->base = "http://" + ip + ":" + std::to_string(k->pport);
      k->movedHost = ip + ":" + std::to_string(k->pport);
      k->fails = 0;
      k->needList = k->needCams = true;
    }
    return;
  }
  k->lastFind = millis();
  std::string host;
  int port = 0;
  if (fusedFind(k->auth.printerId, host, port) && (host != k->host || port != k->dport)) {
    std::lock_guard<std::mutex> l(k->mu);
    k->host = host;
    k->dport = port;
    k->base = "http://" + host + ":" + std::to_string(port) + "/mr";
    k->movedHost = host + ":" + std::to_string(port);
    k->fails = 0;
    k->needList = k->needCams = true;
  }
}

void fusedHello(PrinterLink::Klipper* k) {
  if (!k->auth.on || (k->lastHello && millis() - k->lastHello < 60000)) return;
  k->lastHello = millis();
  JsonDocument d;
  d["ssid"] = WiFi.SSID().c_str();
  d["rssi"] = WiFi.RSSI();
  d["fw"] = kPanelFirmwareVersion;
  d["mac"] = panelMac();
  d["uptime"] = millis() / 1000;
  std::string body, out;
  serializeJson(d, body);
  fusedHttp(k->auth, k->base, "POST", "/display/hello", body, out);
}

bool httpPlain(const std::string& base, const std::string& key, const MrRequest& r, std::string& out, bool get, int* codeOut) {
  HTTPClient h;
  h.setTimeout(4000);
  if (!h.begin((base + r.path).c_str())) return false;
  if (!key.empty()) h.addHeader("X-Api-Key", key.c_str());
  int code;
  if (get) {
    code = h.GET();
  } else {
    h.addHeader("Content-Type", "application/json");
    code = h.POST((uint8_t*)r.body.data(), r.body.size());
  }
  if (code > 0) out = h.getString().c_str();
  h.end();
  if (codeOut) *codeOut = code;
  return code >= 200 && code < 300;
}

void klipperTask(void* arg) {
  auto* k = (PrinterLink::Klipper*)arg;
  uint32_t lastPoll = 0;
  while (!k->stop) {
    MrRequest cmd;
    bool haveCmd = false;
    {
      std::lock_guard<std::mutex> l(k->mu);
      if (!k->outbox.empty()) {
        cmd = k->outbox.front();
        k->outbox.pop_front();
        haveCmd = true;
      }
    }
    bool isOnline;
    {
      std::lock_guard<std::mutex> l(k->mu);
      isOnline = k->online;
    }
    if (haveCmd && !isOnline && k->offlineSince && millis() - k->offlineSince > 10000) {
      std::lock_guard<std::mutex> l(k->mu);   // printer unreachable: say so instead of waiting on timeouts
      k->error = "Printer offline - command not sent";
      haveCmd = false;
    }
    if (haveCmd && WiFi.status() == WL_CONNECTED) {
      std::string out;
      bool ok = httpDo(k, cmd, out, !cmd.post);
      if (!ok) {
        std::lock_guard<std::mutex> l(k->mu);
        k->error = out.empty() ? "Printer did not accept the command" : out.substr(0, 160);
      }
      lastPoll = 0;   // show the result right away
    }
    std::string want;
    {
      std::lock_guard<std::mutex> l(k->mu);
      if (!k->fetch.empty()) {
        want = k->fetch.front();
        k->fetch.pop_front();
      }
    }
    if (!want.empty() && WiFi.status() == WL_CONNECTED) {
      MrRequest r;
      r.path = want;
      std::string out;
      if (httpDo(k, r, out, true)) {
        std::lock_guard<std::mutex> l(k->mu);
        k->fetched.push_back({want, out});
      }
    }
    // 1 s while online; back off to 3 s while unreachable (each failed try can block up to 4 s)
    if (millis() - lastPoll >= (isOnline ? 1000u : 3000u) && WiFi.status() == WL_CONNECTED) {
      lastPoll = millis();
      std::string out;
      MrRequest r;
      bool needList, needCams;
      std::string qp;
      {
        std::lock_guard<std::mutex> l(k->mu);
        needList = k->needList;
        needCams = k->needCams;
        qp = k->queryPath;
      }
      if (needList) {
        r.path = "/printer/info";
        std::string info;
        bool ok = httpDo(k, r, info, true);
        r.path = moonrakerListPath();
        ok = ok && httpDo(k, r, out, true);
        std::string hn;
        if (ok) {
          JsonDocument hd;
          JsonDocument filt;
          filt["result"]["hostname"] = true;
          if (!deserializeJson(hd, info, DeserializationOption::Filter(filt))) hn = hd["result"]["hostname"] | "";
        }
        std::lock_guard<std::mutex> l(k->mu);
        k->online = ok;
        k->offlineSince = ok ? 0 : (k->offlineSince ? k->offlineSince : millis());
        if (ok) {
          k->listAnswer = out;
          k->infoAnswer = info;
          k->needList = false;
          if (!hn.empty()) k->hostname = hn;
        }
      } else if (!qp.empty()) {
        r.path = qp;
        bool ok = httpDo(k, r, out, true);
        std::lock_guard<std::mutex> l(k->mu);
        k->online = ok;
        k->offlineSince = ok ? 0 : (k->offlineSince ? k->offlineSince : millis());
        if (ok) k->queryAnswer = out;
        else k->needList = true;   // Klipper restarted: objects may have changed
      }
      bool con;
      {
        std::lock_guard<std::mutex> l(k->mu);
        con = k->console;
      }
      if (con && !needList) {
        r.path = moonrakerConsolePath();
        std::string c;
        if (httpDo(k, r, c, true)) {
          std::lock_guard<std::mutex> l(k->mu);
          k->fetched.push_back({r.path, c});
        }
      }
      if (needCams) {
        r.path = "/server/webcams/list";
        if (httpDo(k, r, out, true)) {
          std::lock_guard<std::mutex> l(k->mu);
          k->camAnswer = out;
          k->needCams = false;
        }
      }
    }
    if (WiFi.status() == WL_CONNECTED) {
      fusedRefind(k);
      fusedHello(k);
    }
    delay(50);
  }
  k->task = nullptr;
  vTaskDelete(nullptr);
}
}  // namespace

void PrinterLink::klipperLoop() {
  if (!kl_) return;
  if (WiFi.status() != WL_CONNECTED) {
    status_ = LinkStatus::NoWifi;
    return;
  }
  std::string list, query, info, cams, err;
  bool online;
  std::vector<std::pair<std::string, std::string>> fetched;
  {
    std::lock_guard<std::mutex> l(kl_->mu);
    fetched.swap(kl_->fetched);
    kl_->console = logging_;
    list.swap(kl_->listAnswer);
    query.swap(kl_->queryAnswer);
    info.swap(kl_->infoAnswer);
    cams.swap(kl_->camAnswer);
    err.swap(kl_->error);
    online = kl_->online;
    if (!kl_->movedHost.empty()) {
      movedHost_ = kl_->movedHost;
      host_ = kl_->host.c_str();
      kl_->movedHost.clear();
    }
    removed_ = kl_->auth.removed;
  }
  for (auto& f : fetched) moonrakerApplyFetch(f.first, f.second.data(), f.second.size(), state_);
  if (!info.empty()) moonrakerApplyInfo(info.data(), info.size(), state_);
  if (!list.empty() && moonrakerApplyList(list.data(), list.size(), state_)) {
    std::lock_guard<std::mutex> l(kl_->mu);
    kl_->queryPath = moonrakerQueryPath(state_.klipper);
  }
  if (!cams.empty()) moonrakerApplyWebcams(cams.data(), cams.size(), state_, host_.c_str());
  if (!query.empty() && moonrakerApplyQuery(query.data(), query.size(), state_)) {
    lastReportMs_ = millis();
    if (state_.klipper.kinematics.size()) {   // drop configfile from the poll once known
      std::lock_guard<std::mutex> l(kl_->mu);
      kl_->queryPath = moonrakerQueryPath(state_.klipper);
    }
  }
  if (!err.empty()) {
    lastError_ = err;
    if (logging_) terminal().info("Klipper: " + err, millis() / 1000);
  }
  status_ = removed_ ? LinkStatus::AuthFailed : online ? LinkStatus::Online : LinkStatus::Connecting;
  if (!online) {
    int lc = kl_->lastCode;
    std::string where = std::string(host_.c_str()) + ":" + std::to_string(kl_->auth.on ? kl_->dport : kl_->pport);
    if (kl_->auth.on && (lc == 401 || lc == 403)) offline_ = "The printer did not accept this panel. Pair it again with a new code.";
    else offline_ = klipperFailText(lc, where);
  }
  if (removed_) lastError_ = "This display was removed on the printer. Pair it again with a new code.";
}

bool PrinterLink::klipperGet(const std::string& path) {
  if (!kl_) return false;
  std::lock_guard<std::mutex> l(kl_->mu);
  if (kl_->fetch.size() < 16 && std::find(kl_->fetch.begin(), kl_->fetch.end(), path) == kl_->fetch.end())
    kl_->fetch.push_back(path);
  return true;
}

bool PrinterLink::klipperPost(const std::string& path, const std::string& body) {
  if (!kl_) return false;
  MrRequest r;
  r.ok = true;
  r.path = path;
  r.body = body;
  if (logging_) terminal().sent(path + " " + body, millis() / 1000);
  std::lock_guard<std::mutex> l(kl_->mu);
  if (kl_->outbox.size() >= 24) kl_->outbox.pop_front();   // never grow without bound while offline
  kl_->outbox.push_back(r);
  return true;
}

void PrinterLink::begin(const String& host, const String& serial, const String& code, int index,
                        const std::string& kind, int port) {
  end();
  klipper_ = kind == "klipper";
  removed_ = false;
  movedHost_.clear();
  if (klipper_) {
    host_ = host;
    index_ = index;
    state_ = PrinterState();
    state_.klipper.isKlipper = true;
    status_ = host.isEmpty() ? LinkStatus::Off : LinkStatus::Connecting;
    if (host.isEmpty()) return;
    kl_ = new Klipper();
    kl_->host = host.c_str();
    if (serial.startsWith("FX-") && fusedAuthFrom(kl_->auth, serial.c_str(), code.c_str())) {
      kl_->dport = port ? port : 7131;   // paired by access code: Fused OS display port
      kl_->base = "http://" + kl_->host + ":" + std::to_string(kl_->dport) + "/mr";
    } else {
      kl_->pport = port ? port : 7125;
      kl_->base = "http://" + kl_->host + ":" + std::to_string(kl_->pport);
      kl_->apiKey = code.c_str();
    }
    kl_->index = index;
    xTaskCreatePinnedToCore(klipperTask, "klipper", 12 * 1024, kl_, 1, &kl_->task, 0);
    return;
  }
  host_ = host;
  serial_ = serial;
  code_ = code;
  index_ = index;
  state_ = PrinterState();
  status_ = host.isEmpty() ? LinkStatus::Off : LinkStatus::Connecting;
  if (host.isEmpty()) return;
  reportTopic_ = "device/" + serial_ + "/report";
  requestTopic_ = "device/" + serial_ + "/request";
  impl_ = new Impl();
  impl_->tls.setInsecure();  // printer uses a self-signed certificate
  impl_->tls.setHandshakeTimeout(8);
  impl_->mqtt.setServer(host_.c_str(), 8883);
  impl_->mqtt.setBufferSize(kMqttBuffer);
  impl_->mqtt.setKeepAlive(30);
  impl_->mqtt.setSocketTimeout(5);
  impl_->mqtt.setCallback([this](char*, uint8_t* p, unsigned int n) { onMessage(p, n); });
  lastAttemptMs_ = 0;
  retryDelayMs_ = 500 + index * 300;  // connect quickly on boot/add
}

void otaBeat();
void PrinterLink::end() {
  if (kl_) {
    kl_->stop = true;
    for (int i = 0; i < 100 && kl_->task; i++) delay(20);
    if (!kl_->task) delete kl_;   // else leak rather than free memory the task still uses
    kl_ = nullptr;
  }
  if (impl_) {
    for (int i = 0; i < 450 && impl_->connecting && !impl_->connectDone; i++) {
      otaBeat();
      delay(20);   // let a running connect finish without tripping hangWatch
    }
    if (impl_->connecting && !impl_->connectDone) {   // still stuck: leave it to the task rather than free it under it
      impl_ = nullptr;
      status_ = LinkStatus::Off;
      return;
    }
    impl_->mqtt.disconnect();
    impl_->tls.stop();
    delete impl_;
    impl_ = nullptr;
  }
  status_ = LinkStatus::Off;
}

void PrinterLink::onMessage(uint8_t* payload, unsigned int len) {
  if (state_.applyReport((const char*)payload, len)) lastReportMs_ = millis();
  if (logging_) terminal().onMessage((const char*)payload, len, millis() / 1000);
}

void PrinterLink::connect() {
  status_ = LinkStatus::Connecting;
  if (!impl_->connectDone) {   // start the background attempt; loop() comes back for the result
    impl_->clientId = "panel-" + String((uint32_t)ESP.getEfuseMac(), HEX) + "-" + String(index_);
    impl_->user = "bblp";
    impl_->pass = code_;
    impl_->connectOk = false;
    impl_->connecting = true;
    if (xTaskCreate(bambuConnectTask, "bambu-conn", 16 * 1024, impl_, 1, nullptr) != pdPASS) {
      impl_->connecting = false;
      offline_ = "Out of memory starting the connection";
    }
    return;
  }
  impl_->connecting = false;
  impl_->connectDone = false;
  if (impl_->connectOk) {
    offline_.clear();
    impl_->mqtt.subscribe(reportTopic_.c_str());
    status_ = LinkStatus::Online;
    retryDelayMs_ = 2000;
    if (logging_) terminal().info("connected to " + std::string(host_.c_str()), millis() / 1000);
    send(cmd_.getVersion());
    send(cmd_.pushAll());
    lastPushAllMs_ = millis();
  } else {
    // 4 = bad credentials, 5 = not authorised (wrong code / Developer Mode off)
    int rc = impl_->connectRc;
    status_ = (rc == 4 || rc == 5) ? LinkStatus::AuthFailed : LinkStatus::Connecting;
    offline_ = (rc == 4 || rc == 5) ? "Wrong access code, or LAN mode / Developer mode is off on the printer."
             : rc == -2 ? "Cannot reach " + std::string(host_.c_str()) + ":8883. Check the IP, LAN-only mode and that it is on the same Wi-Fi."
             : rc == -4 ? "The printer did not answer in time."
                        : "Connection failed (" + std::to_string(rc) + ").";
    retryDelayMs_ = min<uint32_t>(retryDelayMs_ * 2, 60000);
  }
}

void PrinterLink::loop() {
  if (klipper_) return klipperLoop();
  if (!impl_) return;
  if (WiFi.status() != WL_CONNECTED) {
    status_ = LinkStatus::NoWifi;
    return;
  }
  if (impl_->connecting) {   // background connect running: don't touch the MQTT client
    if (impl_->connectDone) connect();
    return;
  }
  if (!impl_->mqtt.connected()) {
    if (status_ == LinkStatus::Online) status_ = LinkStatus::Connecting;
    if (millis() - lastAttemptMs_ >= retryDelayMs_) {
      lastAttemptMs_ = millis();
      connect();
    }
    return;
  }
  impl_->mqtt.loop();
  if (millis() - lastPushAllMs_ > kPushAllEveryMs) {
    send(cmd_.pushAll());
    lastPushAllMs_ = millis();
  }
}

bool PrinterLink::send(const std::string& json) {
  if (klipper_) {
    if (!kl_) return false;
    MrRequest r = moonrakerTranslate(json, state_);
    if (logging_) terminal().sent(r.ok ? r.path + " " + r.body : json, millis() / 1000);
    if (!r.ok) {
      lastError_ = r.why;
      return false;
    }
    std::lock_guard<std::mutex> l(kl_->mu);
    if (r.refreshOnly) kl_->needCams = kl_->needCams;   // next poll comes within a second anyway
    else kl_->outbox.push_back(r);
    return true;
  }
  if (!impl_ || impl_->connecting || !impl_->mqtt.connected()) return false;
  if (logging_) terminal().sent(json, millis() / 1000);
  return impl_->mqtt.publish(requestTopic_.c_str(), (const uint8_t*)json.data(), json.size(), false);
}
