#include <cstdio>
#include "Arduino.h"
#include "platform.h"
#include "printer_link.h"
#include "settings.h"
#include "terminal.h"
EspClass ESP; SerialT Serial;
uint32_t gUp = 3 * 3600 + 17 * 60;
LinkStatus gStatus = LinkStatus::Online;
std::vector<std::string> sent;
void PrinterLink::begin(const String& host, const String& serial, const String& code, int index) {
  host_ = host; serial_ = serial; code_ = code; index_ = index; state_ = PrinterState();
  status_ = host.isEmpty() ? LinkStatus::Off : gStatus;
}
void PrinterLink::end() { status_ = LinkStatus::Off; }
void PrinterLink::loop() { if (!host_.isEmpty()) status_ = gStatus; }
bool PrinterLink::send(const std::string& j) { sent.push_back(j); if (logging_) terminal().sent(j, gUp); return true; }
static PanelSettings gs;
PanelSettings& settings() { return gs; }
void settingsLoad() {} void settingsSave() {} void settingsFactoryReset() {}
bool wifiSetup(bool) { return true; }
const char* const kPanelFirmwareVersion = "0.4.0";
std::string panelIp() { return "192.168.1.77"; }
int wifiRssi() { return -52; }
uint32_t freeHeapKb() { return 182; } uint32_t freePsramKb() { return 6420; } uint32_t uptimeSec() { return gUp; }
void panelRestart() {} void setBacklightPct(uint8_t) {} void timeSyncBegin(int) {}
bool localTimeHM(int m, char* out, size_t n) { int t = 13 * 60 + 9 + m; snprintf(out, n, "%02d:%02d", (t / 60) % 24, t % 60); return true; }
uint32_t epochNow() { return 1764000000u + gUp; }
std::string fmtEpoch(uint32_t e) { if (!e) return ""; int m = (e / 60) % (24 * 60); char b[24]; snprintf(b, sizeof b, "%d Nov %02d:%02d", 20 + (int)((e - 1764000000u) / 86400), m / 60, m % 60); return b; }
std::string storeLoad(const char*) { return ""; }
void storeSave(const char*, const std::string&) {}
int gBeeps = 0; void beep(int n) { gBeeps += n; } void beepLoop() {}
