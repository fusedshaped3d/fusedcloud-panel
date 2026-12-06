// Small hardware/system hooks used by the UI, so the UI builds on a PC too.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

std::string panelIp();
int wifiRssi();                       // dBm
uint32_t freeHeapKb();
uint32_t freePsramKb();
uint32_t uptimeSec();
void panelRestart();
void setBacklightPct(uint8_t pct);
// Local wall-clock "HH:MM", minutesFromNow ahead. false if time not synced yet.
bool localTimeHM(int minutesFromNow, char* out, size_t outLen);
void timeSyncBegin(int tzOffsetMin);
extern const char* const kPanelFirmwareVersion;
// Start-up step for the crash report (main.cpp); survives a crash reset. 9.. = steps inside uiBegin().
void bootStep(int n);

// Wall clock seconds since 1970 (0 if not synced yet).
uint32_t epochNow();
// "24 Nov 13:05" in local time; "" if epoch is 0.
std::string fmtEpoch(uint32_t epoch);
// Small persistent key/value store (NVS on ESP32).
std::string storeLoad(const char* key);
void storeSave(const char* key, const std::string& value);
// Buzzer: count short beeps (no-op if the board has no buzzer pin).
void beep(int count);
void beepLoop();  // call from loop()

// Panel Wi-Fi (on-screen setup). Scanning is asynchronous: start, then poll.
struct WifiNet { std::string ssid; int rssi; bool secure; };
enum class WifiState : uint8_t { Off, Connecting, Connected, Failed };
void wifiScanStart();
bool wifiScanResult(std::vector<WifiNet>& out);   // true once the scan finished (strongest first, no duplicates)
void wifiConnectTo(const std::string& ssid, const std::string& password);   // saved for next boot
WifiState wifiState();
std::string wifiSsid();

// Saved Wi-Fi networks (most recent first). The panel joins the strongest saved
// network it can see, and moves to another saved one if the link drops.
std::vector<std::string> wifiSavedList();
void wifiForget(const std::string& ssid);
void wifiRemember(const std::string& ssid, const std::string& password);

// Over-the-air updates.
//  - From the panel: "Check for updates" reads a small JSON manifest
//      {"version":"0.11.0","url":"https://.../firmware.bin","sha256":"...","notes":"..."}
//    and "Install" downloads the .bin, checks its SHA-256 and flashes it.
//  - From a computer on the same Wi-Fi: http://<panel-ip>/update (only while
//    "Allow update from a computer" is switched on at the panel, 10 minutes).
enum class OtaState : uint8_t { Idle, Checking, Available, UpToDate, Installing, Failed, Done };
struct OtaInfo {
  OtaState state = OtaState::Idle;
  int pct = 0;                 // while installing
  std::string latest, notes, message;
};
OtaInfo otaInfo();
void otaCheck();
void otaInstall();
std::string otaManifestUrl();
void otaSetManifestUrl(const std::string& url);
void otaAllowWebUpload(bool on);   // opens http://<ip>/update for 10 minutes
bool otaWebUploadAllowed();

// ESP32 only (main.cpp): join the strongest saved network at boot (false = none
// reachable; the UI then shows Wi-Fi setup), keep Wi-Fi up, serve OTA.
bool wifiBootConnect(uint32_t timeoutMs, void (*pump)() = nullptr);   // pump: called while waiting (animation)
void wifiLoop();
void otaBegin();
void otaLoop();

// ---- Fused Display pairing (Fused OS printers, by access code, no IP needed)
std::string panelDisplayId();   // "TP-3F9A-12C0", from the Wi-Fi MAC; shown on the printer
std::string panelMac();         // "24:6F:3F:9A:12:C0"
enum class PairStep : uint8_t { Idle, Searching, Pairing, Done, Failed };
struct PairProgress {
  PairStep step = PairStep::Idle;
  std::string msg;                  // for the screen
  std::string err;                  // expired | bad_code | locked | limit | fake_printer | not_found | network
  int triesLeft = -1, found = 0;    // printers seen on the network
  std::string printerId, name, host, token;   // token: base64url, store with the printer
  int dport = 0;
};
// hostHint: optional IP address when the network blocks discovery (mDNS)
void fusedPairBegin(const std::string& code, const std::string& hostHint);
PairProgress fusedPairPoll();
void fusedPairCancel();

// ---- micro-SD card (optional): logs, settings backup, cached data. Everything works without it.
struct SdInfo { bool ready = false; uint64_t total = 0, used = 0; std::string type; };
SdInfo sdInfo();
bool sdAppend(const char* path, const std::string& line);           // creates folders; adds "\n"
bool sdWrite(const char* path, const std::string& data);
bool sdRead(const char* path, std::string& out, size_t maxBytes = 512 * 1024);
