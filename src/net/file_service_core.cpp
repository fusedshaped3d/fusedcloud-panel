#include "file_service.h"

#include <algorithm>
#include <cstdlib>

#include "ftps_client.h"
#include "inflate.h"
#include "remote_3mf.h"

bool fileServiceDoList(FtpsClient& ftp, const std::string& dir, FileListing& out) {
  std::vector<RemoteFile> all;
  out.dir = dir;
  if (!ftp.list(dir, all)) {
    out.ok = false;
    out.error = ftp.lastError();
    return false;
  }
  out.files = ftpPrintableFiles(all);
  out.ok = true;
  out.error.clear();
  return true;
}

bool fileServiceDoDetails(FtpsClient& ftp, const std::string& path, uint64_t size, FileDetails& out) {
  out.path = path;
  out.size = size;
  out.plates.clear();
  out.slice.clear();
  out.thumbs.clear();
  bool is3mf = path.size() > 4 && (path.substr(path.size() - 4) == ".3mf" || path.substr(path.size() - 4) == ".3MF");
  if (!is3mf) {  // plain .gcode: one "plate", no preview
    out.plates = {1};
    out.thumbs.resize(1);
    out.ok = true;
    return true;
  }
  Remote3mf f;
  if (!size) ftp.size(path, size);   // opened by path (history "Reprint") without a listing
  out.size = size;
  if (!remote3mfOpen(ftp, path, size, f, inflateRaw)) {
    out.ok = false;
    out.error = ftp.lastError().empty() ? "not a valid 3MF file" : ftp.lastError();
    return false;
  }
  out.plates = f.plates;
  out.slice = f.slice;
  for (int p : f.plates) {
    std::vector<uint8_t> png;
    const ZipEntry* e = plateThumbnail(f.entries, p);
    if (e && e->size < 600 * 1024) remote3mfRead(ftp, f, *e, png, inflateRaw);
    out.thumbs.push_back(png);
  }
  out.ok = true;
  out.error.clear();
  return true;
}

int plateFromGcodeFile(const std::string& g) {
  size_t a = g.find("plate_");
  if (a == std::string::npos) return 1;
  int n = atoi(g.c_str() + a + 6);
  return n > 0 ? n : 1;
}

std::vector<std::string> jobFileCandidates(const std::string& subtask, const std::string& gcodeFile) {
  std::vector<std::string> v;
  auto add = [&v](const std::string& p) {
    if (!p.empty() && std::find(v.begin(), v.end(), p) == v.end()) v.push_back(p);
  };
  if (gcodeFile.size() > 4 && gcodeFile.substr(gcodeFile.size() - 4) == ".3mf")
    add(gcodeFile[0] == '/' ? gcodeFile : "/" + gcodeFile);
  if (!subtask.empty()) {
    std::string base = subtask;
    if (base.size() > 4 && base.substr(base.size() - 4) == ".3mf") base = base.substr(0, base.size() - 4);
    for (const char* dir : {"/cache/", "/", "/model/"}) {
      add(std::string(dir) + base + ".3mf");
      add(std::string(dir) + base + ".gcode.3mf");
    }
  }
  return v;
}

bool fileServiceDoJobPreview(FtpsClient& ftp, const std::string& subtask, const std::string& gcodeFile, FileDetails& out) {
  for (const std::string& p : jobFileCandidates(subtask, gcodeFile)) {
    uint64_t sz = 0;
    if (!ftp.size(p, sz) || sz == 0) continue;
    if (fileServiceDoDetails(ftp, p, sz, out)) return true;
  }
  out.ok = false;
  out.error = "job file not found on the printer storage";
  return false;
}

// ---------------------------------------------------------------- thumbnails
bool ThumbCache::get(const std::string& path, FileThumb& out) const {
  for (const auto& it : items_)
    if (it.first == path) { out = it.second; return true; }
  return false;
}
bool ThumbCache::has(const std::string& path) const {
  for (const auto& it : items_)
    if (it.first == path) return true;
  return false;
}
void ThumbCache::put(const std::string& path, const FileThumb& t) {
  for (auto it = items_.begin(); it != items_.end(); ++it)
    if (it->first == path) { items_.erase(it); break; }
  items_.push_back({path, t});
  size_t bytes = 0;
  for (const auto& it : items_) bytes += it.second.png.size();
  while (items_.size() > 1 && (items_.size() > 40 || bytes > 1500 * 1024)) {
    bytes -= items_.front().second.png.size();
    items_.erase(items_.begin());
  }
  version_++;
}

void fileThumbFrom(const std::vector<ZipEntry>& entries, const std::vector<SlicePlate>& slice, FileThumb& out,
                   const ZipEntry*& picture) {
  picture = zipFind(entries, "Metadata/plate_1_small.png");
  if (!picture) picture = plateThumbnail(entries, 1);
  out.plates = (int)plateNumbers(entries).size();
  out.predictionSec = 0;
  out.weightG = 0;
  out.colors.clear();
  for (const SlicePlate& p : slice) {
    out.predictionSec += p.predictionSec;
    out.weightG += p.weightG;
    for (const SliceFilament& f : p.filaments)
      if (out.colors.size() < 6) out.colors.push_back(f.color);
  }
}

bool fileServiceDoThumb(FtpsClient& ftp, const std::string& path, uint64_t size, FileThumb& out) {
  out = FileThumb();
  bool is3mf = path.size() > 4 && (path.substr(path.size() - 4) == ".3mf" || path.substr(path.size() - 4) == ".3MF");
  if (!is3mf) { out.ok = true; return true; }
  Remote3mf f;
  if (!size && !ftp.size(path, size)) return false;
  if (!remote3mfOpen(ftp, path, size, f, inflateRaw)) return false;
  const ZipEntry* pic = nullptr;
  fileThumbFrom(f.entries, f.slice, out, pic);
  if (pic && pic->size < 300 * 1024) remote3mfRead(ftp, f, *pic, out.png, inflateRaw);
  out.ok = true;
  return true;
}

// ---------------------------------------------------------------- skip objects
void skipDataFrom(const std::vector<ZipEntry>& entries, const std::vector<SlicePlate>& slice, int plate, SkipData& out,
                  const ZipEntry*& top, const ZipEntry*& pick) {
  out.plate = plate;
  out.objects.clear();
  for (const SlicePlate& p : slice)
    if (p.index == plate) out.objects = p.objects;
  top = plateTopImage(entries, plate);
  pick = platePickImage(entries, plate);
}

bool fileServiceDoSkipData(FtpsClient& ftp, const std::string& subtask, const std::string& gcodeFile, SkipData& out) {
  out = SkipData();
  int plate = plateFromGcodeFile(gcodeFile);
  for (const std::string& path : jobFileCandidates(subtask, gcodeFile)) {
    uint64_t sz = 0;
    if (!ftp.size(path, sz) || sz == 0) continue;
    Remote3mf f;
    if (!remote3mfOpen(ftp, path, sz, f, inflateRaw)) continue;
    const ZipEntry *top = nullptr, *pick = nullptr;
    skipDataFrom(f.entries, f.slice, plate, out, top, pick);
    if (top && top->size < 800 * 1024) remote3mfRead(ftp, f, *top, out.topPng, inflateRaw);
    if (pick && pick->size < 800 * 1024) remote3mfRead(ftp, f, *pick, out.pickPng, inflateRaw);
    out.path = path;
    out.ok = true;
    return true;
  }
  out.error = "job file not found on the printer storage";
  return false;
}
