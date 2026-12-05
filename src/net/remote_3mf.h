// Reads plate info and thumbnails from a .3mf on the printer with ranged reads.
#pragma once
#include <string>
#include <vector>

#include "ftps_client.h"
#include "zip3mf.h"

struct Remote3mf {
  std::string path;
  uint64_t fileSize = 0;
  std::vector<ZipEntry> entries;
  std::vector<int> plates;
  std::vector<SlicePlate> slice;
};

// Loads the zip index (~4-64 KB read from the end) and slice_info.
bool remote3mfOpen(FtpsClient& ftp, const std::string& path, uint64_t size, Remote3mf& out, const InflateFn& inflateRaw);
// Fetches one zip entry (e.g. a plate PNG).
bool remote3mfRead(FtpsClient& ftp, const Remote3mf& f, const ZipEntry& e, std::vector<uint8_t>& out,
                   const InflateFn& inflateRaw);
