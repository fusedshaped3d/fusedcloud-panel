// Up to 4 printers, like Panda Touch: each has its own link, activity log
// (notifications/history/maintenance) and tool sessions. One is "active"
// (shown on screen); all keep running and can raise alerts.
#pragma once
#include "ams_info.h"
#include <array>
#include <string>
#include <vector>

#include "activity.h"
#include "discovery.h"
#include "printer_link.h"
#include "printer_list.h"
#include "tool_sessions.h"

struct PrinterSlot {
  PrinterEntry cfg;
  PrinterLink link;
  Activity activity;
  DryerSession dryer;
  HeatSoakSession soak;
  AmsSnapshot amsSeen;        // AMS units at the last check (connect/disconnect notices)
  bool amsPrimed = false;
  FilamentChange filChange;   // load/unload in progress (animation screen)
};

struct SeenPrinter {
  DiscoveredPrinter info;
  uint32_t lastSeen = 0;   // uptime seconds
};

class Printers {
 public:
  void begin();
  void loop();
  int count() const { return count_; }
  int activeIndex() const { return active_; }
  PrinterSlot& slot(int i) { return slots_[i]; }
  PrinterSlot& active() { return slots_[active_]; }
  bool hasAny() const { return count_ > 0; }

  // returns "" on success or an error for the user
  std::string add(const PrinterEntry& e);
  std::string update(int i, const PrinterEntry& e);
  void remove(int i);
  void setActive(int i);
  uint32_t version() const { return version_; }   // bumps when the list or active printer changes

  // LAN discovery
  void onDiscoveryPacket(const std::string& packet, uint32_t now);
  std::vector<SeenPrinter> discovered(uint32_t now) const;   // seen in the last 2 minutes, not yet added
  bool isAdded(const std::string& serial) const;

  void saveActivity(int i);
  void setCameraUrl(int i, const std::string& url);   // saved, no reconnect

 private:
  void save();
  void restartLinks();
  std::array<PrinterSlot, kMaxPrinters> slots_;
  int count_ = 0, active_ = 0;
  uint32_t version_ = 1;
  std::vector<SeenPrinter> seen_;
};

Printers& printers();
inline PrinterLink& activePrinter() { return printers().active().link; }
