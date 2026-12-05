// ESP32: FileService on a FreeRTOS task (core 0), one request at a time.
#ifdef ARDUINO
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <HTTPClient.h>

#include "fused_net.h"
#include <WiFi.h>

#include "file_service.h"
#include "ftps_client.h"
#include "moonraker.h"

namespace {
FusedAuth* gAuth = nullptr;   // set while serving a paired Fused OS printer (file task only)
// Moonraker over plain HTTP. Binary-safe (thumbnails are PNG).
bool mrGet(const std::string& base, const std::string& key, const std::string& path, std::vector<uint8_t>& out,
           size_t maxBytes = 256 * 1024) {
  if (gAuth) {
    std::string s;
    int code = fusedHttp(*gAuth, base, "GET", path, "", s, 6000);
    out.assign(s.begin(), s.end());
    return code == 200 && out.size() <= maxBytes;
  }
  HTTPClient h;
  h.setTimeout(5000);
  if (!h.begin((base + path).c_str())) return false;
  if (!key.empty()) h.addHeader("X-Api-Key", key.c_str());
  int code = h.GET();
  bool ok = code == 200;
  out.clear();
  if (ok) {
    int len = h.getSize();
    WiFiClient* st = h.getStreamPtr();
    uint32_t t0 = millis();
    uint8_t buf[1024];
    while (h.connected() && (len < 0 || (int)out.size() < len) && millis() - t0 < 8000) {
      size_t n = st->available();
      if (!n) { delay(2); continue; }
      int r = st->readBytes(buf, n > sizeof buf ? sizeof buf : n);
      if (r <= 0) break;
      out.insert(out.end(), buf, buf + r);
      if (out.size() > maxBytes) { ok = false; break; }
    }
  }
  h.end();
  return ok;
}
bool mrDelete(const std::string& base, const std::string& key, const std::string& path) {
  if (gAuth) {
    std::string s;
    int code = fusedHttp(*gAuth, base, "DELETE", path, "", s);
    return code >= 200 && code < 300;
  }
  HTTPClient h;
  h.setTimeout(5000);
  if (!h.begin((base + path).c_str())) return false;
  if (!key.empty()) h.addHeader("X-Api-Key", key.c_str());
  int code = h.sendRequest("DELETE");
  h.end();
  return code >= 200 && code < 300;
}
}  // namespace

namespace {
enum class Job { None, List, Details, Delete };

class Esp32FileService : public FileService {
 public:
  Esp32FileService() {
    mutex_ = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(task, "files", 12 * 1024, this, 1, nullptr, 0);
  }
  void setMoonraker(int port) override {
    lock();
    if (port != mrPort_) {
      mrPort_ = port;
      host_.clear();   // force the reset in setPrinter
    }
    unlock();
  }
  void setFused(const std::string& id, const std::string& key) override {
    lock();
    if (id != fusedId_ || key != fusedKey_) {
      fusedId_ = id;
      fusedKey_ = key;
      host_.clear();
    }
    unlock();
  }
  void setPrinter(const std::string& host, const std::string& code) override {
    lock();
    if (host != host_ || code != code_) {
      host_ = host;
      code_ = code;
      reconnect_ = true;
      listing_ = FileListing();
      details_ = FileDetails();
      thumbs_.clear();
      thumbQueue_.clear();
    }
    unlock();
  }
  void requestList(const std::string& dir) override { submit(Job::List, dir, 0, true); }
  void requestDetails(const std::string& path, uint64_t size) override { submit(Job::Details, path, size, false); }
  void requestDelete(const std::string& path) override { submit(Job::Delete, path, 0, true); }
  void requestJobPreview(const std::string& subtask, const std::string& gcodeFile) override {
    lock();
    jobSub_ = subtask;
    jobGcode_ = gcodeFile;
    jobPending_ = true;
    unlock();
  }
  FileDetails jobPreview() override { lock(); FileDetails d = job_preview_; unlock(); return d; }
  void requestThumbs(const std::vector<std::pair<std::string, uint64_t>>& files) override {
    lock();
    thumbQueue_ = files;
    unlock();
  }
  void requestSkipData(const std::string& subtask, const std::string& gcodeFile) override {
    lock();
    skipSub_ = subtask;
    skipGcode_ = gcodeFile;
    skipPending_ = true;
    skip_.busy = true;
    unlock();
  }
  SkipData skipData() override { lock(); SkipData d = skip_; unlock(); return d; }
  bool thumb(const std::string& path, FileThumb& out) override { lock(); bool ok = thumbs_.get(path, out); unlock(); return ok; }
  uint32_t thumbsVersion() override { lock(); uint32_t v = thumbs_.version(); unlock(); return v; }
  FileListing listing() override { lock(); FileListing l = listing_; unlock(); return l; }
  FileDetails details() override { lock(); FileDetails d = details_; unlock(); return d; }

 private:
  void lock() { xSemaphoreTake(mutex_, portMAX_DELAY); }
  void unlock() { xSemaphoreGive(mutex_); }
  void submit(Job j, const std::string& arg, uint64_t size, bool isList) {
    lock();
    job_ = j;
    arg_ = arg;
    size_ = size;
    if (isList) listing_.busy = true;
    else details_.busy = true;
    unlock();
  }

  static void task(void* self) { static_cast<Esp32FileService*>(self)->run(); }

  // Klipper: same jobs, answered from Moonraker's HTTP API
  void runMoonraker(Job j, const std::string& arg, const std::string& host, const std::string& key, int port) {
    std::string base = "http://" + host + ":" + std::to_string(port);
    static FusedAuth auth;
    lock();
    std::string fid = fusedId_, fkey = fusedKey_;
    unlock();
    gAuth = nullptr;
    if (!fid.empty()) {
      static std::string lastKey;
      if (auth.printerId != fid || lastKey != fkey) {
        fusedAuthFrom(auth, fid, fkey);
        lastKey = fkey;
      }
      if (auth.on) {
        gAuth = &auth;
        base += "/mr";
      }
    }
    std::vector<uint8_t> body;
    auto thumbFor = [&](const std::string& path, int minW, FileThumb& t, FileDetails* d) {
      std::string rel = moonrakerRel(path), tp, slicer;
      int pred = 0, layers = 0;
      float w = 0;
      if (!mrGet(base, key, moonrakerMetaPath(rel), body, 64 * 1024)) return false;
      if (!moonrakerParseMeta((const char*)body.data(), body.size(), minW, tp, pred, w, layers, slicer)) return false;
      t.predictionSec = pred;
      t.weightG = w;
      t.plates = 1;
      t.ok = true;
      if (!tp.empty() && mrGet(base, key, tp, body)) t.png = body;
      if (d) {
        d->ok = true;
        d->path = path;
        d->plates = {1};
        SlicePlate sp;
        sp.index = 1;
        sp.predictionSec = pred;
        sp.weightG = w;
        d->slice = {sp};
        d->thumbs = {t.png};
      }
      return true;
    };
    if (j == Job::List || j == Job::Delete) {
      std::string dir = arg;
      if (j == Job::Delete) {
        mrDelete(base, key, "/server/files/gcodes/" + urlEncode(moonrakerRel(arg)));
        dir = arg.substr(0, arg.find_last_of('/'));
        if (dir.empty()) dir = "/";
      }
      FileListing l;
      if (!mrGet(base, key, moonrakerDirPath(dir), body, 128 * 1024) ||
          !moonrakerParseDir((const char*)body.data(), body.size(), dir, l)) {
        l.ok = false;
        if (l.error.empty()) l.error = "Moonraker not reachable";
      }
      lock();
      l.version = listing_.version + 1;
      listing_ = l;
      unlock();
      return;
    }
    if (j == Job::Details) {
      FileDetails d;
      FileThumb t;
      if (!thumbFor(arg, 200, t, &d)) d.error = "Could not read the file details";
      lock();
      d.version = details_.version + 1;
      details_ = d;
      unlock();
      return;
    }
    // idle work: job preview, then grid thumbnails
    lock();
    bool pend = jobPending_;
    std::string sub = jobSub_;
    jobPending_ = false;
    skipPending_ = false;   // Klipper skips objects by name (Klipper centre), no picture needed
    std::pair<std::string, uint64_t> next;
    bool have = false;
    while (!pend && !thumbQueue_.empty() && !have) {
      next = thumbQueue_.front();
      thumbQueue_.erase(thumbQueue_.begin());
      have = !thumbs_.has(next.first);
    }
    unlock();
    if (pend && !sub.empty()) {
      FileDetails d;
      FileThumb t;
      thumbFor("/" + sub, 200, t, &d);
      lock();
      d.version = job_preview_.version + 1;
      job_preview_ = d;
      unlock();
      return;
    }
    if (have) {
      FileThumb t;
      thumbFor(next.first, 100, t, nullptr);
      lock();
      thumbs_.put(next.first, t);
      unlock();
      return;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }

  void run() {
    for (;;) {
      lock();
      Job j = job_;
      std::string arg = arg_, host = host_, code = code_;
      uint64_t size = size_;
      bool reconnect = reconnect_;
      int mrPort = mrPort_;
      job_ = Job::None;
      reconnect_ = false;
      unlock();
      if (mrPort > 0) {
        if (reconnect) ftp_.quit();
        if (host.empty() || WiFi.status() != WL_CONNECTED) {
          vTaskDelay(pdMS_TO_TICKS(100));
          continue;
        }
        runMoonraker(j, arg, host, code, mrPort);
        continue;
      }
      if (reconnect) ftp_.quit();
      if (j == Job::None && !host.empty()) {  // idle: serve a pending job preview
        lock();
        bool pend = jobPending_;
        std::string sub = jobSub_, gf = jobGcode_;
        jobPending_ = false;
        unlock();
        if (pend && (ftp_.connected() || ftp_.connect(host, code))) {
          FileDetails d;
          if (!fileServiceDoJobPreview(ftp_, sub, gf, d) && !ftp_.connected()) ftp_.quit();
          lock();
          d.version = job_preview_.version + 1;
          job_preview_ = d;
          unlock();
          continue;
        }
      }
      if (j == Job::None && !host.empty()) {  // idle: skip-objects data for the running job
        lock();
        bool pend = skipPending_;
        std::string sub = skipSub_, gf = skipGcode_;
        skipPending_ = false;
        unlock();
        if (pend && (ftp_.connected() || ftp_.connect(host, code))) {
          SkipData d;
          if (!fileServiceDoSkipData(ftp_, sub, gf, d) && !ftp_.connected()) ftp_.quit();
          lock();
          d.version = skip_.version + 1;
          skip_ = d;
          unlock();
          continue;
        }
      }
      if (j == Job::None && !host.empty()) {  // idle: next missing grid thumbnail
        lock();
        std::pair<std::string, uint64_t> next;
        bool have = false;
        while (!thumbQueue_.empty() && !have) {
          next = thumbQueue_.front();
          thumbQueue_.erase(thumbQueue_.begin());
          have = !thumbs_.has(next.first);
        }
        unlock();
        if (have && (ftp_.connected() || ftp_.connect(host, code))) {
          FileThumb t;
          if (!fileServiceDoThumb(ftp_, next.first, next.second, t)) ftp_.quit();
          lock();
          thumbs_.put(next.first, t);   // also caches failures, so a bad file is not retried in a loop
          unlock();
          continue;
        }
      }
      if (j == Job::None || host.empty()) {
        vTaskDelay(pdMS_TO_TICKS(50));
        continue;
      }
      if (!ftp_.connected() && !ftp_.connect(host, code)) {
        lock();
        if (j == Job::Details) { details_.busy = false; details_.ok = false; details_.error = ftp_.lastError(); details_.version++; }
        else { listing_.busy = false; listing_.ok = false; listing_.error = ftp_.lastError(); listing_.version++; }
        unlock();
        continue;
      }
      if (j == Job::List || j == Job::Delete) {
        std::string dir = arg;
        if (j == Job::Delete) {
          ftp_.remove(arg);
          dir = arg.substr(0, arg.find_last_of('/'));
          if (dir.empty()) dir = "/";
        }
        FileListing l;
        if (!fileServiceDoList(ftp_, dir, l)) ftp_.quit();  // reconnect next time
        lock();
        l.version = listing_.version + 1;
        listing_ = l;
        unlock();
      } else {
        FileDetails d;
        if (!fileServiceDoDetails(ftp_, arg, size, d)) ftp_.quit();
        lock();
        d.version = details_.version + 1;
        details_ = d;
        unlock();
      }
    }
  }

  SemaphoreHandle_t mutex_;
  int mrPort_ = 0;
  std::string fusedId_, fusedKey_;
  FtpsClient ftp_;
  Job job_ = Job::None;
  std::string arg_, host_, code_;
  uint64_t size_ = 0;
  bool reconnect_ = false;
  FileListing listing_;
  FileDetails details_;
  FileDetails job_preview_;
  std::string jobSub_, jobGcode_;
  bool jobPending_ = false;
  std::vector<std::pair<std::string, uint64_t>> thumbQueue_;
  ThumbCache thumbs_;
  SkipData skip_;
  std::string skipSub_, skipGcode_;
  bool skipPending_ = false;
};
}  // namespace

FileService& files() {
  static Esp32FileService s;
  return s;
}
#endif
