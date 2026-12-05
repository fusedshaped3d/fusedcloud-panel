#include "zip3mf.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {
uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

std::string attr(const std::string& tag, const char* name) {
  std::string key = std::string(name) + "=\"";
  size_t a = tag.find(key);
  if (a == std::string::npos) return "";
  a += key.size();
  size_t b = tag.find('"', a);
  return b == std::string::npos ? "" : tag.substr(a, b - a);
}
}  // namespace

bool zipFindEocd(const uint8_t* t, size_t n, ZipDirInfo& out) {
  if (n < 22) return false;
  for (size_t i = n - 22 + 1; i-- > 0;) {
    if (le32(t + i) == 0x06054b50) {
      out.count = le16(t + i + 10);
      out.cdSize = le32(t + i + 12);
      out.cdOffset = le32(t + i + 16);
      return true;
    }
  }
  return false;
}

bool zipParseCentralDir(const uint8_t* p, size_t len, std::vector<ZipEntry>& out) {
  out.clear();
  size_t i = 0;
  while (i + 46 <= len && le32(p + i) == 0x02014b50) {
    ZipEntry e;
    e.method = le16(p + i + 10);
    e.compSize = le32(p + i + 20);
    e.size = le32(p + i + 24);
    uint16_t nl = le16(p + i + 28), xl = le16(p + i + 30), cl = le16(p + i + 32);
    e.localOffset = le32(p + i + 42);
    if (i + 46 + nl > len) return false;
    e.name.assign((const char*)p + i + 46, nl);
    out.push_back(e);
    i += 46 + nl + xl + cl;
  }
  return !out.empty();
}

uint32_t zipLocalDataOffset(const uint8_t* h, size_t len) {
  if (len < 30 || le32(h) != 0x04034b50) return 0;
  return 30u + le16(h + 26) + le16(h + 28);
}

bool zipDecode(const ZipEntry& e, const uint8_t* data, size_t len, std::vector<uint8_t>& out, const InflateFn& inflateRaw) {
  if (len < e.compSize) return false;
  out.assign(e.size, 0);
  if (e.method == 0) {
    if (e.compSize != e.size) return false;
    memcpy(out.data(), data, e.size);
    return true;
  }
  if (e.method == 8 && inflateRaw) return inflateRaw(data, e.compSize, out.data(), e.size);
  return false;
}

const ZipEntry* zipFind(const std::vector<ZipEntry>& v, const std::string& name) {
  for (const ZipEntry& e : v)
    if (e.name == name) return &e;
  return nullptr;
}

std::vector<int> plateNumbers(const std::vector<ZipEntry>& entries) {
  std::vector<int> plates;
  for (const ZipEntry& e : entries) {
    const char* pre = "Metadata/plate_";
    if (e.name.rfind(pre, 0) != 0) continue;
    const char* s = e.name.c_str() + strlen(pre);
    char* end = nullptr;
    long n = strtol(s, &end, 10);
    if (end == s || n <= 0) continue;
    if (strcmp(end, ".gcode") != 0 && strcmp(end, ".png") != 0) continue;
    if (std::find(plates.begin(), plates.end(), (int)n) == plates.end()) plates.push_back((int)n);
  }
  std::sort(plates.begin(), plates.end());
  return plates;
}

const ZipEntry* plateThumbnail(const std::vector<ZipEntry>& entries, int plate) {
  std::string p = "Metadata/plate_" + std::to_string(plate);
  if (const ZipEntry* e = zipFind(entries, p + ".png")) return e;
  if (const ZipEntry* e = zipFind(entries, p + "_small.png")) return e;
  return zipFind(entries, "Metadata/thumbnail.png");
}

std::vector<SlicePlate> parseSliceInfo(const std::string& xml) {
  std::vector<SlicePlate> plates;
  size_t pos = 0;
  while (true) {
    size_t a = xml.find("<plate>", pos);
    if (a == std::string::npos) break;
    size_t b = xml.find("</plate>", a);
    if (b == std::string::npos) break;
    std::string block = xml.substr(a, b - a);
    SlicePlate p;
    size_t t = 0;
    while ((t = block.find('<', t)) != std::string::npos) {
      size_t e = block.find('>', t);
      if (e == std::string::npos) break;
      std::string tag = block.substr(t, e - t + 1);
      if (tag.rfind("<metadata", 0) == 0) {
        std::string k = attr(tag, "key"), v = attr(tag, "value");
        if (k == "index") p.index = atoi(v.c_str());
        else if (k == "prediction") p.predictionSec = atoi(v.c_str());
        else if (k == "weight") p.weightG = (float)atof(v.c_str());
        else if (k == "printer_model_id") p.printerModelId = v;
        else if (k == "nozzle_diameters") p.nozzle = v;
      } else if (tag.rfind("<filament", 0) == 0) {
        SliceFilament f;
        f.id = atoi(attr(tag, "id").c_str());
        f.type = attr(tag, "type");
        f.color = attr(tag, "color");
        f.usedG = (float)atof(attr(tag, "used_g").c_str());
        p.filaments.push_back(f);
      } else if (tag.rfind("<object", 0) == 0) {
        SliceObject o;
        o.id = atoi(attr(tag, "identify_id").c_str());
        o.name = attr(tag, "name");
        if (attr(tag, "skipped") != "true") p.objects.push_back(o);
      }
      t = e + 1;
    }
    plates.push_back(p);
    pos = b + 8;
  }
  return plates;
}

const ZipEntry* plateTopImage(const std::vector<ZipEntry>& entries, int plate) {
  std::string n = std::to_string(plate);
  if (const ZipEntry* e = zipFind(entries, "Metadata/top_" + n + ".png")) return e;
  return zipFind(entries, "Metadata/top_plate_" + n + ".png");
}

const ZipEntry* platePickImage(const std::vector<ZipEntry>& entries, int plate) {
  return zipFind(entries, "Metadata/pick_" + std::to_string(plate) + ".png");
}
