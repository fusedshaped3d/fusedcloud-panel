#include "remote_3mf.h"

bool remote3mfOpen(FtpsClient& ftp, const std::string& path, uint64_t size, Remote3mf& out, const InflateFn& inflateRaw) {
  out = Remote3mf();
  out.path = path;
  out.fileSize = size;
  if (size < 22) return false;
  size_t tail = size < 65536 ? (size_t)size : 65536;
  std::vector<uint8_t> t;
  if (!ftp.readRange(path, size - tail, tail, t)) return false;
  ZipDirInfo info;
  if (!zipFindEocd(t.data(), t.size(), info)) return false;
  std::vector<uint8_t> cd;
  uint64_t tailStart = size - tail;
  if (info.cdOffset >= tailStart && info.cdOffset + info.cdSize <= size) {
    cd.assign(t.begin() + (info.cdOffset - tailStart), t.begin() + (info.cdOffset - tailStart + info.cdSize));
  } else if (!ftp.readRange(path, info.cdOffset, info.cdSize, cd)) {
    return false;
  }
  if (!zipParseCentralDir(cd.data(), cd.size(), out.entries)) return false;
  out.plates = plateNumbers(out.entries);
  if (const ZipEntry* si = zipFind(out.entries, "Metadata/slice_info.config")) {
    std::vector<uint8_t> xml;
    if (si->size < 256 * 1024 && remote3mfRead(ftp, out, *si, xml, inflateRaw))
      out.slice = parseSliceInfo(std::string(xml.begin(), xml.end()));
  }
  return true;
}

bool remote3mfRead(FtpsClient& ftp, const Remote3mf& f, const ZipEntry& e, std::vector<uint8_t>& out, const InflateFn& inflateRaw) {
  // local header (30 bytes + name + extra) followed by the data, in one read
  size_t guess = 30 + e.name.size() + 64 + e.compSize;
  if (e.localOffset + guess > f.fileSize) guess = (size_t)(f.fileSize - e.localOffset);
  std::vector<uint8_t> raw;
  if (!ftp.readRange(f.path, e.localOffset, guess, raw)) return false;
  uint32_t off = zipLocalDataOffset(raw.data(), raw.size());
  if (!off) return false;
  if (off + e.compSize > raw.size()) {  // extra field longer than guessed
    if (!ftp.readRange(f.path, e.localOffset + off, e.compSize, raw)) return false;
    off = 0;
  }
  return zipDecode(e, raw.data() + off, e.compSize, out, inflateRaw);
}
