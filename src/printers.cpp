#include "printers.h"

#include "platform.h"
#include "settings.h"
#include "profiles.h"

Printers& printers() {
  static Printers p;
  return p;
}

namespace {
std::string actKey(const std::string& serial) {
  std::string tail = serial.size() > 10 ? serial.substr(serial.size() - 10) : serial;
  return "a" + tail;  // NVS keys are max 15 chars
}
}  // namespace

void Printers::begin() {
  std::vector<PrinterEntry> list;
  int act = 0;
  printersFromJson(storeLoad("printers"), list, act);
#if defined(BAMBU_ONLY) && BAMBU_ONLY
  // Bambu-only panel: Klipper / Fused OS entries from older versions are dropped
  for (size_t i = list.size(); i-- > 0;)
    if (list[i].isKlipper()) list.erase(list.begin() + i);
  if (act >= (int)list.size()) act = 0;
#endif
  // first boot after the setup portal: take the printer entered there
  if (list.empty() && settings().complete()) {
    list.push_back({settings().printerName.c_str(), settings().host.c_str(), settings().serial.c_str(),
                    settings().accessCode.c_str(), settings().model.c_str()});
    storeSave("printers", printersToJson(list, 0));
  }
  count_ = (int)list.size();
  active_ = act < count_ ? act : 0;
  for (int i = 0; i < count_; i++) {
    slots_[i].cfg = list[i];
    slots_[i].activity = Activity();
    slots_[i].activity.load(storeLoad(actKey(list[i].serial).c_str()));
  }
  restartLinks();
}

void Printers::restartLinks() {
  for (int i = 0; i < (int)kMaxPrinters; i++) {
    PrinterSlot& s = slots_[i];
    if (i < count_)
      s.link.begin(s.cfg.host.c_str(), s.cfg.serial.c_str(), s.cfg.code.c_str(), i, s.cfg.kind, s.cfg.port);
    else
      s.link.end();
    s.link.setLogging(i == active_);
  }
}

void Printers::loop() {
  for (int i = 0; i < count_; i++) {
    PrinterSlot& s = slots_[i];
    s.link.loop();
    std::string moved = s.link.takeMovedHost();
    if (!moved.empty()) {   // printer found again at a new IP (Fused ID or mDNS name): remember it
      size_t c = moved.rfind(':');
      s.cfg.host = moved.substr(0, c);
      s.cfg.port = atoi(moved.c_str() + c + 1);
      save();
    }
    PrinterState& st = s.link.state();
    if (!st.reports) continue;
    std::string model = s.cfg.model;
    if (model.empty()) {
      const char* g = guessModelFromSerial(s.cfg.serial.c_str());
      model = g ? g : "";
    }
    detectAmsKinds(st, model);
  }
}

void Printers::save() {
  std::vector<PrinterEntry> list;
  for (int i = 0; i < count_; i++) list.push_back(slots_[i].cfg);
  storeSave("printers", printersToJson(list, active_));
  version_++;
}

void Printers::saveActivity(int i) {
  if (i < count_) storeSave(actKey(slots_[i].cfg.serial).c_str(), slots_[i].activity.save());
}

std::string Printers::add(const PrinterEntry& e) {
  if (count_ >= (int)kMaxPrinters) return "Up to 6 printers";
  std::string err = validatePrinter(e);
  if (!err.empty()) return err;
  if (!e.isKlipper() && isAdded(e.serial)) return "This printer is already added";
  if (e.isKlipper())
    for (int i = 0; i < count_; i++)
      if (slots_[i].cfg.isKlipper() && slots_[i].cfg.host == e.host && slots_[i].cfg.port == e.port)
        return "This printer is already added";
  PrinterSlot& s = slots_[count_];
  s.cfg = e;
  s.activity = Activity();
  s.activity.load(storeLoad(actKey(e.serial).c_str()));
  s.dryer = DryerSession();
  s.soak = HeatSoakSession();
  s.link.begin(e.host.c_str(), e.serial.c_str(), e.code.c_str(), count_, e.kind, e.port);
  s.link.setLogging(false);
  count_++;
  save();
  return "";
}

std::string Printers::update(int i, const PrinterEntry& e) {
  if (i < 0 || i >= count_) return "No such printer";
  std::string err = validatePrinter(e);
  if (!err.empty()) return err;
  slots_[i].cfg = e;
  slots_[i].link.begin(e.host.c_str(), e.serial.c_str(), e.code.c_str(), i, e.kind, e.port);
  slots_[i].link.setLogging(i == active_);
  save();
  return "";
}

void Printers::remove(int i) {
  if (i < 0 || i >= count_) return;
  for (int j = i; j < count_ - 1; j++) {
    slots_[j].cfg = slots_[j + 1].cfg;
    slots_[j].activity = slots_[j + 1].activity;
    slots_[j].dryer = slots_[j + 1].dryer;
    slots_[j].soak = slots_[j + 1].soak;
  }
  count_--;
  slots_[count_].cfg = PrinterEntry();
  slots_[count_].activity = Activity();
  if (active_ >= count_) active_ = count_ > 0 ? count_ - 1 : 0;
  restartLinks();
  save();
}

void Printers::setActive(int i) {
  if (i < 0 || i >= count_ || i == active_) return;
  active_ = i;
  for (int j = 0; j < count_; j++) slots_[j].link.setLogging(j == active_);
  save();
}

bool Printers::isAdded(const std::string& serial) const {
  for (int i = 0; i < count_; i++)
    if (!serial.empty() && slots_[i].cfg.serial == serial) return true;
  return false;
}

void Printers::onDiscoveryPacket(const std::string& packet, uint32_t now) {
  DiscoveredPrinter d;
  if (!parseBambuNotify(packet, d)) return;
  for (int i = 0; i < count_; i++) {
    if (!slots_[i].cfg.isKlipper() && slots_[i].cfg.serial == d.serial &&
        !d.ip.empty() && slots_[i].cfg.host != d.ip && slots_[i].link.status() != LinkStatus::Online) {
      slots_[i].cfg.host = d.ip;
      slots_[i].link.begin(slots_[i].cfg.host.c_str(), slots_[i].cfg.serial.c_str(),
                           slots_[i].cfg.code.c_str(), i, slots_[i].cfg.kind, slots_[i].cfg.port);
      slots_[i].link.setLogging(i == active_);
      save();
      break;
    }
  }
  for (SeenPrinter& s : seen_)
    if (s.info.serial == d.serial) {
      s.info = d;
      s.lastSeen = now;
      return;
    }
  if (seen_.size() < 16) seen_.push_back({d, now});
}

std::vector<SeenPrinter> Printers::discovered(uint32_t now) const {
  std::vector<SeenPrinter> v;
  for (const SeenPrinter& s : seen_)
    if (now - s.lastSeen < 120 && !isAdded(s.info.serial)) v.push_back(s);
  return v;
}

void Printers::setCameraUrl(int i, const std::string& url) {
  if (i < 0 || i >= count_) return;
  slots_[i].cfg.camUrl = url;
  save();
}
