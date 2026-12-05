// TLS MQTT link straight to one printer (LAN Only + Developer Mode).
// One instance per configured printer (see printers.h).
#pragma once
#include <Arduino.h>

#include <string>

#include "commands.h"
#include "printer_state.h"

enum class LinkStatus { Off, NoWifi, Connecting, Online, AuthFailed };

class PrinterLink {
 public:
  struct Klipper;
  struct Impl;      // Bambu MQTT (public for the background connect task)
  PrinterLink() = default;
  PrinterLink(const PrinterLink&) = delete;
  PrinterLink& operator=(const PrinterLink&) = delete;

  // (Re)configure; resets the state. Empty host = slot unused.
  // kind "klipper": Moonraker over HTTP (port 7125 unless given; accessCode = optional API key).
  void begin(const String& host, const String& serial, const String& accessCode, int index,
             const std::string& kind = "", int port = 0);
  bool isKlipper() const { return klipper_; }
  // Klipper only: raw Moonraker calls for the Klipper screens (restart, reboot, updates, files, help ...).
  // GET answers are routed into state() by moonrakerApplyFetch().
  bool klipperGet(const std::string& path);
  bool klipperPost(const std::string& path, const std::string& body = "");
  std::string lastError() const { return lastError_; }
  // Why the printer is offline, in plain words (empty when online / unknown)
  std::string offlineReason() const { return status_ == LinkStatus::Online ? std::string() : offline_; }
  // Paired Fused OS printer found again at a new address ("host:port"); empty if not. Clears it.
  std::string takeMovedHost() { std::string h; h.swap(movedHost_); return h; }
  bool removedOnPrinter() const { return removed_; }   // e.g. why a Klipper command was refused
  void end();
  void loop();                       // call every loop()
  bool send(const std::string& json);
  void setLogging(bool on) { logging_ = on; }   // terminal log only for the shown printer
  LinkStatus status() const { return status_; }
  PrinterState& state() { return state_; }
  Commands& cmd() { return cmd_; }
  uint32_t msSinceReport() const { return millis() - lastReportMs_; }

 private:
  void connect();
  void onMessage(uint8_t* payload, unsigned int len);

  Impl* impl_ = nullptr;
  Klipper* kl_ = nullptr;
  bool klipper_ = false;
  std::string lastError_, movedHost_, offline_;
  bool removed_ = false;
  void klipperLoop();
  String host_, serial_, code_, reportTopic_, requestTopic_;
  int index_ = 0;
  bool logging_ = false;
  LinkStatus status_ = LinkStatus::Off;
  PrinterState state_;
  Commands cmd_;
  uint32_t lastAttemptMs_ = 0, lastReportMs_ = 0, lastPushAllMs_ = 0;
  uint32_t retryDelayMs_ = 2000;
};
