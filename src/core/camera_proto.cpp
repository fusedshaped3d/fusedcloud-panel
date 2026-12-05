#include "camera_proto.h"

#include <cstdlib>
#include <cstring>

namespace {
void put32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; i++) v.push_back((uint8_t)(x >> (8 * i)));
}
void putStr32(std::vector<uint8_t>& v, const std::string& s) {
  for (size_t i = 0; i < 32; i++) v.push_back(i < s.size() ? (uint8_t)s[i] : 0);
}
}  // namespace

std::vector<uint8_t> bambuCameraLogin(const std::string& accessCode, const std::string& user) {
  std::vector<uint8_t> v;
  put32(v, 0x40);
  put32(v, 0x3000);
  put32(v, 0);
  put32(v, 0);
  putStr32(v, user);
  putStr32(v, accessCode);
  return v;   // 80 bytes
}

bool looksLikeJpeg(const std::vector<uint8_t>& f) {
  return f.size() > 4 && f[0] == 0xFF && f[1] == 0xD8 && f[f.size() - 2] == 0xFF && f[f.size() - 1] == 0xD9;
}

bool BambuFrameReader::feed(const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
  buf_.insert(buf_.end(), data, data + len);
  bool got = false;
  for (;;) {
    if (need_ == 0) {
      if (buf_.size() < 16) break;
      size_t n = (size_t)buf_[0] | ((size_t)buf_[1] << 8) | ((size_t)buf_[2] << 16);
      buf_.erase(buf_.begin(), buf_.begin() + 16);
      if (n == 0 || n > kMaxFrame) {   // out of sync: drop everything, wait for the next header
        bad_++;
        buf_.clear();
        break;
      }
      need_ = n;
    }
    if (buf_.size() < need_) break;
    std::vector<uint8_t> f(buf_.begin(), buf_.begin() + need_);
    buf_.erase(buf_.begin(), buf_.begin() + need_);
    need_ = 0;
    if (looksLikeJpeg(f)) {
      out.swap(f);
      got = true;
    } else {
      bad_++;
    }
  }
  return got;
}

bool JpegSplitter::feed(const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
  bool got = false;
  for (size_t i = 0; i < len; i++) {
    uint8_t b = data[i];
    if (!inFrame_) {
      if (prev_ == 0xFF && b == 0xD8) {
        inFrame_ = true;
        cur_.assign({0xFF, 0xD8});
      }
    } else {
      cur_.push_back(b);
      if (prev_ == 0xFF && b == 0xD9) {
        out.swap(cur_);
        cur_.clear();
        inFrame_ = false;
        got = true;
      } else if (cur_.size() > kMaxFrame) {
        cur_.clear();
        inFrame_ = false;
      }
    }
    prev_ = b;
  }
  return got;
}

bool jpegSize(const uint8_t* d, size_t n, int& w, int& h) {
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return false;
  size_t i = 2;
  while (i + 9 < n) {
    if (d[i] != 0xFF) { i++; continue; }
    uint8_t m = d[i + 1];
    if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
    size_t segLen = ((size_t)d[i + 2] << 8) | d[i + 3];
    if ((m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) || (m >= 0xC9 && m <= 0xCB) || (m >= 0xCD && m <= 0xCF)) {
      h = (d[i + 5] << 8) | d[i + 6];
      w = (d[i + 7] << 8) | d[i + 8];
      return w > 0 && h > 0;
    }
    i += 2 + segLen;
  }
  return false;
}

CamUrl parseCamUrl(const std::string& url) {
  CamUrl c;
  std::string u = url;
  if (u.rfind("http://", 0) == 0) u = u.substr(7);
  else if (u.find("://") != std::string::npos) return c;   // https / rtsp not supported
  size_t slash = u.find('/');
  std::string hp = slash == std::string::npos ? u : u.substr(0, slash);
  c.path = slash == std::string::npos ? "/" : u.substr(slash);
  size_t colon = hp.find(':');
  c.host = colon == std::string::npos ? hp : hp.substr(0, colon);
  if (colon != std::string::npos) {
    int p = atoi(hp.c_str() + colon + 1);
    if (p <= 0 || p > 65535) return c;
    c.port = (uint16_t)p;
  }
  c.ok = !c.host.empty();
  return c;
}
