#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "display_touch.h"
#include "platform.h"

const char* const kPanelFirmwareVersion = "0.16.10";

std::string panelIp() { return WiFi.localIP().toString().c_str(); }
int wifiRssi() { return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : -127; }
uint32_t freeHeapKb() { return ESP.getFreeHeap() / 1024; }
uint32_t freePsramKb() { return ESP.getFreePsram() / 1024; }
uint32_t uptimeSec() { return millis() / 1000; }
void panelRestart() { ESP.restart(); }
void setBacklightPct(uint8_t pct) { setBacklight(pct); }

void timeSyncBegin(int tzOffsetMin) {
  configTime((long)tzOffsetMin * 60, 0, "pool.ntp.org", "time.google.com");
}

bool localTimeHM(int minutesFromNow, char* out, size_t outLen) {
  time_t now = time(nullptr);
  if (now < 1700000000) return false;  // not synced yet
  now += (time_t)minutesFromNow * 60;
  struct tm t;
  localtime_r(&now, &t);
  snprintf(out, outLen, "%02d:%02d", t.tm_hour, t.tm_min);
  return true;
}

#include <Preferences.h>

#include "board_pins.h"

uint32_t epochNow() {
  time_t now = time(nullptr);
  return now < 1700000000 ? 0 : (uint32_t)now;
}

std::string fmtEpoch(uint32_t epoch) {
  if (!epoch) return "";
  time_t t = epoch;
  struct tm tmv;
  localtime_r(&t, &tmv);
  char b[24];
  strftime(b, sizeof b, "%d %b %H:%M", &tmv);
  return b;
}

std::string storeLoad(const char* key) {
  Preferences p;
  p.begin("store", false);
  String v = p.getString(key, "");
  p.end();
  return v.c_str();
}

void storeSave(const char* key, const std::string& value) {
  Preferences p;
  p.begin("store", false);
  p.putString(key, value.c_str());
  p.end();
}

namespace {
int beepsLeft = 0;
bool beepOn = false;
uint32_t beepNext = 0;
bool beepReady = false;
}  // namespace

void beep(int count) {
#if PIN_BUZZER >= 0
  if (!beepReady) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(PIN_BUZZER, 2700, 8);
#else
    ledcSetup(2, 2700, 8);
    ledcAttachPin(PIN_BUZZER, 2);
#endif
    beepReady = true;
  }
  beepsLeft = count;
  beepOn = false;
  beepNext = millis();
#else
  (void)count;
#endif
}

// Non-blocking beep pattern; call from loop().
void beepLoop() {
#if PIN_BUZZER >= 0
  if (!beepsLeft || millis() < beepNext) return;
  beepOn = !beepOn;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, beepOn ? 2700 : 0);
#else
  ledcWriteTone(2, beepOn ? 2700 : 0);
#endif
  if (!beepOn) beepsLeft--;
  beepNext = millis() + (beepOn ? 90 : 110);
#endif
}

// ---------------------------------------------------------------- Wi-Fi setup
#include <algorithm>
namespace {
bool scanning = false;
uint32_t connectStart = 0;
bool connecting = false;
}
void wifiScanStart() {
  if (scanning) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true /*async*/, false /*hidden*/);
  scanning = true;
}
bool wifiScanResult(std::vector<WifiNet>& out) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return false;
  scanning = false;
  out.clear();
  if (n < 0) return true;
  for (int i = 0; i < n; i++) {
    std::string ss = WiFi.SSID(i).c_str();
    if (ss.empty()) continue;
    bool dup = false;
    for (WifiNet& w : out)
      if (w.ssid == ss) { dup = true; w.rssi = std::max(w.rssi, (int)WiFi.RSSI(i)); }
    if (!dup) out.push_back({ss, (int)WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN});
  }
  std::sort(out.begin(), out.end(), [](const WifiNet& a, const WifiNet& b) { return a.rssi > b.rssi; });
  WiFi.scanDelete();
  return true;
}
// ---- saved networks: "ssid\tpassword\n" lines in the store, most recent first
namespace {
struct Saved { std::string ssid, pass; };
std::string pendSsid, pendPass;
std::vector<Saved> loadSaved() {
  std::vector<Saved> v;
  std::string all = storeLoad("wifi_nets"), line;
  for (size_t i = 0; i <= all.size(); i++) {
    if (i == all.size() || all[i] == '\n') {
      size_t t = line.find('\t');
      if (t != std::string::npos && t > 0) v.push_back({line.substr(0, t), line.substr(t + 1)});
      line.clear();
    } else {
      line += all[i];
    }
  }
  return v;
}
void storeSaved(const std::vector<Saved>& v) {
  std::string all;
  for (size_t i = 0; i < v.size() && i < 6; i++) all += v[i].ssid + "\t" + v[i].pass + "\n";
  storeSave("wifi_nets", all);
}
void rememberNet(const std::string& ssid, const std::string& pass) {
  std::vector<Saved> v = loadSaved();
  v.erase(std::remove_if(v.begin(), v.end(), [&](const Saved& x) { return x.ssid == ssid; }), v.end());
  v.insert(v.begin(), {ssid, pass});
  storeSaved(v);
}
}  // namespace

std::vector<std::string> wifiSavedList() {
  std::vector<std::string> out;
  for (const Saved& s : loadSaved()) out.push_back(s.ssid);
  if (out.empty() && WiFi.SSID().length()) out.push_back(WiFi.SSID().c_str());   // set up by the phone portal
  return out;
}
void wifiForget(const std::string& ssid) {
  std::vector<Saved> v = loadSaved();
  v.erase(std::remove_if(v.begin(), v.end(), [&](const Saved& x) { return x.ssid == ssid; }), v.end());
  storeSaved(v);
}

void wifiRemember(const std::string& ssid, const std::string& pass) {
  if (!ssid.empty()) rememberNet(ssid, pass);
}

void wifiConnectTo(const std::string& ssid, const std::string& passIn) {
  std::string pass = passIn;
  if (pass.empty())   // a saved network: use its stored password
    for (const Saved& s : loadSaved())
      if (s.ssid == ssid) pass = s.pass;
  WiFi.persistent(true);   // the core also keeps the last one for the next boot
  WiFi.setSleep(false);    // keep Wi-Fi responsive so MQTT / Moonraker don't drop
  WiFi.disconnect(false, false);
  WiFi.begin(ssid.c_str(), pass.empty() ? nullptr : pass.c_str());
  pendSsid = ssid;
  pendPass = pass;
  connectStart = millis();
  connecting = true;
}

bool wifiBootConnect(uint32_t timeoutMs, void (*pump)()) {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);    // keep Wi-Fi responsive so MQTT / Moonraker don't drop
  WiFi.setAutoReconnect(true);
  std::vector<Saved> saved = loadSaved();
  if (!saved.empty()) {   // the strongest saved network in range
    WiFi.scanNetworks(true, false);   // async so the start-up animation keeps moving
    int n;
    uint32_t ts = millis();
    while ((n = WiFi.scanComplete()) == WIFI_SCAN_RUNNING && millis() - ts < 6000) {
      if (pump) pump();
      delay(10);
    }
    int best = -1, bestRssi = -1000;
    for (int i = 0; i < n; i++)
      for (size_t k = 0; k < saved.size(); k++)
        if (saved[k].ssid == WiFi.SSID(i).c_str() && WiFi.RSSI(i) > bestRssi) { best = (int)k; bestRssi = WiFi.RSSI(i); }
    WiFi.scanDelete();
    if (best >= 0) WiFi.begin(saved[best].ssid.c_str(), saved[best].pass.empty() ? nullptr : saved[best].pass.c_str());
    else if (WiFi.SSID().length()) WiFi.begin();
    else return false;   // no saved network in range: the first screen is the Wi-Fi setup
  } else if (WiFi.SSID().length()) {
    WiFi.begin();   // whatever the phone portal / core stored last
  } else {
    return false;   // first start: nothing stored, nothing to connect to (no 0x300a error)
  }
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
    if (pump) pump();
    delay(10);
  }
  return WiFi.status() == WL_CONNECTED;
}

void wifiLoop() {
  // lost Wi-Fi for 30 s: try the next saved network (roams between workshop / office)
  static uint32_t downSince = 0, lastTry = 0;
  static size_t next = 0;
  if (WiFi.status() == WL_CONNECTED || connecting) { downSince = 0; return; }
  if (!downSince) { downSince = millis(); return; }
  if (millis() - downSince < 30000 || millis() - lastTry < 30000) return;
  std::vector<Saved> v = loadSaved();
  if (v.empty()) return;
  lastTry = millis();
  const Saved& s = v[next++ % v.size()];
  WiFi.disconnect(false, false);
  WiFi.begin(s.ssid.c_str(), s.pass.empty() ? nullptr : s.pass.c_str());
}

WifiState wifiState() {
  wl_status_t s = WiFi.status();
  if (s == WL_CONNECTED) {
    if (connecting && !pendSsid.empty() && pendSsid == WiFi.SSID().c_str()) rememberNet(pendSsid, pendPass);
    connecting = false;
    pendSsid.clear();
    pendPass.clear();
    return WifiState::Connected;
  }
  if (connecting) {
    if (s == WL_CONNECT_FAILED || s == WL_NO_SSID_AVAIL || millis() - connectStart > 20000) { connecting = false; return WifiState::Failed; }
    return WifiState::Connecting;
  }
  return WifiState::Off;
}
std::string wifiSsid() { return WiFi.status() == WL_CONNECTED ? std::string(WiFi.SSID().c_str()) : std::string(); }
