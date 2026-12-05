// Minimal ZIP reader for Bambu .3mf files: read the central directory from the
// end of the file, then fetch single entries (plate images, slice_info) by
// byte range. Works with ranged FTP reads, so the whole 3MF never has to be
// downloaded. Portable; inflate is provided by the platform (miniz/zlib).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct ZipEntry {
  std::string name;
  uint16_t method = 0;     // 0 stored, 8 deflate
  uint32_t compSize = 0, size = 0, localOffset = 0;
};

struct ZipDirInfo { uint32_t cdOffset = 0, cdSize = 0; uint16_t count = 0; };

// Finds the End Of Central Directory record in the last bytes of the file.
bool zipFindEocd(const uint8_t* tail, size_t tailLen, ZipDirInfo& out);
bool zipParseCentralDir(const uint8_t* cd, size_t len, std::vector<ZipEntry>& out);
// Given the first 30+ bytes of a local header, returns the offset of the data
// relative to the local header start (0 if invalid).
uint32_t zipLocalDataOffset(const uint8_t* localHeader, size_t len);

using InflateFn = std::function<bool(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen)>;
bool zipDecode(const ZipEntry& e, const uint8_t* data, size_t len, std::vector<uint8_t>& out, const InflateFn& inflateRaw);
const ZipEntry* zipFind(const std::vector<ZipEntry>& entries, const std::string& name);

// ---- Bambu 3MF helpers
std::vector<int> plateNumbers(const std::vector<ZipEntry>& entries);   // from Metadata/plate_N.gcode or .png
const ZipEntry* plateThumbnail(const std::vector<ZipEntry>& entries, int plate);
// Skip-objects images: top view and the colour-coded pick image of a plate (nullptr if absent).
const ZipEntry* plateTopImage(const std::vector<ZipEntry>& entries, int plate);
const ZipEntry* platePickImage(const std::vector<ZipEntry>& entries, int plate);

struct SliceFilament { int id = 0; std::string type, color; float usedG = 0; };
struct SliceObject { int id = 0; std::string name; };
struct SlicePlate {
  int index = 0;
  int predictionSec = 0;
  float weightG = 0;
  std::string printerModelId, nozzle;
  std::vector<SliceFilament> filaments;
  std::vector<SliceObject> objects;
};
std::vector<SlicePlate> parseSliceInfo(const std::string& xml);
