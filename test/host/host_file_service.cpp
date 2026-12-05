// PC: synchronous FileService (same core code as the ESP32 task).
#include "file_service.h"
#include "ftps_client.h"

namespace {
class SyncFileService : public FileService {
 public:
  uint16_t port = 990;
  void setPrinter(const std::string& h, const std::string& c) override { host_ = h; code_ = c; ftp_.quit(); }
  void requestList(const std::string& dir) override {
    if (!ensure()) return;
    FileListing l;
    fileServiceDoList(ftp_, dir, l);
    l.version = listing_.version + 1;
    listing_ = l;
  }
  void requestDetails(const std::string& path, uint64_t size) override {
    if (!ensure()) return;
    FileDetails d;
    fileServiceDoDetails(ftp_, path, size, d);
    d.version = details_.version + 1;
    details_ = d;
  }
  void requestDelete(const std::string& path) override { ftp_.remove(path); }
  void requestJobPreview(const std::string& sub, const std::string& gf) override {
    if (!ensure()) return;
    FileDetails d;
    fileServiceDoJobPreview(ftp_, sub, gf, d);
    d.version = job_.version + 1;
    job_ = d;
  }
  FileDetails jobPreview() override { return job_; }
  void requestThumbs(const std::vector<std::pair<std::string, uint64_t>>& files) override {
    if (!ensure()) return;
    for (const auto& f : files) {
      if (thumbs_.has(f.first)) continue;
      FileThumb t;
      fileServiceDoThumb(ftp_, f.first, f.second, t);
      thumbs_.put(f.first, t);
    }
  }
  bool thumb(const std::string& path, FileThumb& out) override { return thumbs_.get(path, out); }
  void requestSkipData(const std::string& sub, const std::string& gf) override {
    if (!ensure()) return;
    SkipData d;
    fileServiceDoSkipData(ftp_, sub, gf, d);
    d.version = skip_.version + 1;
    skip_ = d;
  }
  SkipData skipData() override { return skip_; }
  uint32_t thumbsVersion() override { return thumbs_.version(); }
  FileListing listing() override { return listing_; }
  FileDetails details() override { return details_; }

 private:
  bool ensure() {
    if (ftp_.connected()) return true;
    if (ftp_.connect(host_, code_, port)) return true;
    listing_.ok = false;
    listing_.error = ftp_.lastError();
    listing_.version++;
    return false;
  }
  std::string host_, code_;
  FtpsClient ftp_;
  FileListing listing_;
  FileDetails details_;
  FileDetails job_;
  ThumbCache thumbs_;
  SkipData skip_;
};
SyncFileService gSync;
}  // namespace

FileService& files() { return gSync; }
void hostFilesPort(uint16_t p) { gSync.port = p; }
