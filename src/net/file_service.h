// Printer storage browser. The work (FTPS) is blocking, so on the ESP32 it
// runs in a background task; the UI submits requests and polls results.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ftp_proto.h"
#include "zip3mf.h"

struct FileListing {
  uint32_t version = 0;
  bool ok = false, busy = false;
  std::string dir, error;
  std::vector<RemoteFile> files;   // printable files + folders, sorted
};

struct FileDetails {
  uint32_t version = 0;
  bool ok = false, busy = false;
  std::string path, error;
  uint64_t size = 0;
  std::vector<int> plates;
  std::vector<SlicePlate> slice;
  std::vector<std::vector<uint8_t>> thumbs;   // PNG per entry of 'plates' (may be empty)
};

// Small preview for the file grid / history: plate 1 picture + summary.
struct FileThumb {
  bool ok = false;
  std::vector<uint8_t> png;
  int predictionSec = 0;
  float weightG = 0;
  int plates = 0;
  std::vector<std::string> colors;   // filament colours "#RRGGBB"
};

// Bounded cache shared by every implementation (newest kept).
class ThumbCache {
 public:
  bool get(const std::string& path, FileThumb& out) const;
  bool has(const std::string& path) const;
  void put(const std::string& path, const FileThumb& t);
  uint32_t version() const { return version_; }
  void clear() { items_.clear(); version_++; }
 private:
  std::vector<std::pair<std::string, FileThumb>> items_;
  uint32_t version_ = 0;
};

// What the skip-objects screen needs for the running job.
struct SkipData {
  uint32_t version = 0;
  bool ok = false, busy = false;
  std::string path, error;
  int plate = 1;
  std::vector<SliceObject> objects;      // from slice_info (identify_id + name)
  std::vector<uint8_t> topPng, pickPng;  // may be empty (older files)
};

class FileService {
 public:
  virtual ~FileService() = default;
  virtual void setPrinter(const std::string& host, const std::string& accessCode) = 0;
  // Klipper printers: files come from Moonraker (HTTP, gcodes root) instead of FTPS.
  // Call before setPrinter; 0 = Bambu (FTPS).
  virtual void setMoonraker(int port) { (void)port; }
  // Fused OS printer paired by access code: Moonraker through Fused OS, signed (printerId FX-..., key).
  virtual void setFused(const std::string& printerId, const std::string& key) { (void)printerId; (void)key; }
  virtual void requestList(const std::string& dir) = 0;
  virtual void requestDetails(const std::string& path, uint64_t size) = 0;
  virtual void requestDelete(const std::string& path) = 0;
  // Preview for the running job: finds the job's .3mf on the printer storage.
  virtual void requestJobPreview(const std::string& subtask, const std::string& gcodeFile) = 0;
  virtual FileDetails jobPreview() = 0;
  // Thumbnails for many files: replaces the previous queue; fetched in the background.
  virtual void requestThumbs(const std::vector<std::pair<std::string, uint64_t>>& files) = 0;
  virtual bool thumb(const std::string& path, FileThumb& out) = 0;
  virtual uint32_t thumbsVersion() = 0;
  // Skip objects: find the running job's 3MF and read its objects + top/pick images.
  virtual void requestSkipData(const std::string& subtask, const std::string& gcodeFile) = 0;
  virtual SkipData skipData() = 0;
  // Copies of the latest results (thread-safe).
  virtual FileListing listing() = 0;
  virtual FileDetails details() = 0;
};

FileService& files();

// Shared blocking implementation used by both the ESP32 task and PC tests.
class FtpsClient;
bool fileServiceDoList(FtpsClient& ftp, const std::string& dir, FileListing& out);
bool fileServiceDoDetails(FtpsClient& ftp, const std::string& path, uint64_t size, FileDetails& out);
// Candidate paths for a job's 3MF, most likely first.
std::vector<std::string> jobFileCandidates(const std::string& subtask, const std::string& gcodeFile);
bool fileServiceDoJobPreview(FtpsClient& ftp, const std::string& subtask, const std::string& gcodeFile, FileDetails& out);
bool fileServiceDoSkipData(FtpsClient& ftp, const std::string& subtask, const std::string& gcodeFile, SkipData& out);
// Fills SkipData from a parsed 3MF (shared with the in-memory demo storage).
void skipDataFrom(const std::vector<ZipEntry>& entries, const std::vector<SlicePlate>& slice, int plate, SkipData& out,
                  const ZipEntry*& top, const ZipEntry*& pick);
bool fileServiceDoThumb(FtpsClient& ftp, const std::string& path, uint64_t size, FileThumb& out);
// Picks the grid picture from a parsed 3MF (small plate 1 image first) and fills the summary.
void fileThumbFrom(const std::vector<ZipEntry>& entries, const std::vector<SlicePlate>& slice, FileThumb& out,
                   const ZipEntry*& picture);
// Plate number from gcode_file like "Metadata/plate_2.gcode" (1 if unknown).
int plateFromGcodeFile(const std::string& gcodeFile);
