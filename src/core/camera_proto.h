// Camera stream parsing, platform independent (unit tested on the PC).
//  * Bambu P1 / A1 series: TLS on port 6000. The panel sends an 80-byte login
//    (user "bblp" + LAN access code); the printer then sends frames, each a
//    16-byte header (payload size, little endian, in the first 4 bytes) followed
//    by one JPEG. About 1 frame per second. (Protocol as used by the open-source
//    Home Assistant Bambu Lab integration.)
//  * X1 / H2 / P2S: RTSPS H.264 video, which the ESP32-S3 cannot decode; those
//    printers can use an external camera instead.
//  * External camera: MJPEG over HTTP (multipart/x-mixed-replace), e.g. an
//    ESP32-CAM; frames are cut out by their JPEG start / end markers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

std::vector<uint8_t> bambuCameraLogin(const std::string& accessCode, const std::string& user = "bblp");

// Feeds bytes from the port-6000 stream, returns complete JPEG frames.
class BambuFrameReader {
 public:
  static constexpr size_t kMaxFrame = 512 * 1024;
  // Appends data; when one or more frames complete, the newest goes to `out` and true is returned.
  bool feed(const uint8_t* data, size_t len, std::vector<uint8_t>& out);
  size_t badFrames() const { return bad_; }

 private:
  std::vector<uint8_t> buf_;
  size_t need_ = 0;    // payload bytes expected for the frame being read (0 = reading a header)
  size_t bad_ = 0;
};

// Cuts JPEG frames (FF D8 ... FF D9) out of any byte stream (MJPEG multipart).
class JpegSplitter {
 public:
  static constexpr size_t kMaxFrame = 512 * 1024;
  bool feed(const uint8_t* data, size_t len, std::vector<uint8_t>& out);

 private:
  std::vector<uint8_t> cur_;
  bool inFrame_ = false;
  uint8_t prev_ = 0;
};

bool looksLikeJpeg(const std::vector<uint8_t>& f);
// Size of a baseline/progressive JPEG from its SOF marker; false if not found.
bool jpegSize(const uint8_t* d, size_t n, int& w, int& h);

struct CamUrl { std::string host, path; uint16_t port = 80; bool ok = false; };
CamUrl parseCamUrl(const std::string& url);   // http://host[:port]/path
