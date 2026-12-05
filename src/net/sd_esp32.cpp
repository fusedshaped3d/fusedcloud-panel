// micro-SD card on SPI (Waveshare: CS through the CH422G expander; Sunton: CS on GPIO10).
#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>

#include <mutex>

#include "../platform.h"
#include "board_pins.h"

#if HAS_CH422G
void expanderSet(int bit, bool on);   // display_touch.cpp
#endif

namespace {
std::mutex mu;
bool tried = false, ok = false;
SPIClass sdSpi(HSPI);

bool mount() {
  if (tried) return ok;
  tried = true;
#if defined(PIN_SD_CS)
#if HAS_CH422G
  expanderSet(CH422G_EXIO_SD_CS, false);   // select the card for good: it is the only device on this bus
#endif
  sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  ok = SD.begin(PIN_SD_CS, sdSpi, 20000000, "/sd", 4) && SD.cardType() != CARD_NONE;
  if (ok) SD.mkdir("/fusedcloud");
#endif
  return ok;
}

void mkdirs(const char* path) {
  std::string p = path;
  for (size_t i = 1; i < p.size(); i++)
    if (p[i] == '/') SD.mkdir(p.substr(0, i).c_str());
}
}  // namespace

SdInfo sdInfo() {
  std::lock_guard<std::mutex> l(mu);
  SdInfo i;
  if (!mount()) return i;
  i.ready = true;
  i.total = SD.totalBytes();
  i.used = SD.usedBytes();
  uint8_t t = SD.cardType();
  i.type = t == CARD_SDHC ? "SDHC" : t == CARD_SD ? "SD" : t == CARD_MMC ? "MMC" : "card";
  return i;
}

bool sdAppend(const char* path, const std::string& line) {
  std::lock_guard<std::mutex> l(mu);
  if (!mount()) return false;
  mkdirs(path);
  File f = SD.open(path, FILE_APPEND);
  if (!f) return false;
  // keep logs small: start over past 2 MB
  if (f.size() > 2 * 1024 * 1024) {
    f.close();
    SD.remove(path);
    f = SD.open(path, FILE_APPEND);
    if (!f) return false;
  }
  size_t n = f.write((const uint8_t*)line.data(), line.size());
  f.write('\n');
  f.close();
  return n == line.size();
}

bool sdWrite(const char* path, const std::string& data) {
  std::lock_guard<std::mutex> l(mu);
  if (!mount()) return false;
  mkdirs(path);
  std::string tmp = std::string(path) + ".tmp";
  File f = SD.open(tmp.c_str(), FILE_WRITE);
  if (!f) return false;
  size_t n = f.write((const uint8_t*)data.data(), data.size());
  f.close();
  if (n != data.size()) return false;
  SD.remove(path);
  return SD.rename(tmp.c_str(), path);
}

bool sdRead(const char* path, std::string& out, size_t maxBytes) {
  std::lock_guard<std::mutex> l(mu);
  out.clear();
  if (!mount()) return false;
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  size_t n = std::min<size_t>(f.size(), maxBytes);
  out.resize(n);
  size_t r = f.read((uint8_t*)&out[0], n);
  f.close();
  out.resize(r);
  return true;
}
