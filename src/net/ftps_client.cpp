#include "ftps_client.h"

#include <cstdio>
#include <cstdlib>

bool FtpsClient::fail(const std::string& e) {
  err_ = e;
  return false;
}

bool FtpsClient::readReply(int& code, std::string& text, int timeoutMs) {
  text.clear();
  code = 0;
  int first = 0;
  while (true) {
    size_t nl;
    while ((nl = buf_.find('\n')) == std::string::npos) {
      uint8_t tmp[256];
      int n = ctrl_->read(tmp, sizeof tmp, timeoutMs);
      if (n <= 0) return fail("no reply from printer");
      buf_.append((const char*)tmp, n);
    }
    std::string line = buf_.substr(0, nl);
    buf_.erase(0, nl + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    text += line + "\n";
    int c = ftpReplyCode(line);
    if (!first) first = c;
    if (c && c == first && ftpIsFinalLine(line)) {
      code = c;
      return true;
    }
  }
}

bool FtpsClient::command(const std::string& cmd, int& code, std::string& text) {
  std::string line = cmd + "\r\n";
  if (ctrl_->write((const uint8_t*)line.data(), line.size()) != (int)line.size()) return fail("write failed");
  return readReply(code, text);
}

bool FtpsClient::expect(const std::string& cmd, int lo, int hi) {
  int code;
  std::string text;
  if (!command(cmd, code, text)) return false;
  if (code < lo || code > hi) return fail(cmd.substr(0, cmd.find(' ')) + ": " + text.substr(0, text.find('\n')));
  return true;
}

bool FtpsClient::connect(const std::string& host, const std::string& code, uint16_t port) {
  quit();
  host_ = host;
  buf_.clear();
  ctrl_ = makeTlsTransport();
  if (!ctrl_->tcpConnect(host, port, 8000) || !ctrl_->handshake(nullptr, 8000)) {
    std::string why = ctrl_->lastError();
    ctrl_.reset();
    return fail(why.empty() ? "cannot reach the printer storage (port 990)" : "port 990: " + why);
  }
  int c;
  std::string t;
  if (!readReply(c, t) || c != 220) {
    ctrl_.reset();
    return fail("unexpected greeting");
  }
  if (!expect("USER bblp", 200, 399) || !expect("PASS " + code, 200, 299)) {
    ctrl_.reset();
    return fail("login refused - check the access code");
  }
  if (!expect("PBSZ 0", 200, 299) || !expect("PROT P", 200, 299) || !expect("TYPE I", 200, 299)) {
    ctrl_.reset();
    return false;
  }
  return true;
}

std::unique_ptr<TlsTransport> FtpsClient::openData() {
  int code;
  std::string text;
  if (!command("PASV", code, text) || code != 227) {
    fail("PASV refused");
    return nullptr;
  }
  std::string ip;
  uint16_t port;
  if (!ftpParsePasv(text, ip, port)) {
    fail("bad PASV reply");
    return nullptr;
  }
  // Some printers report an internal address; always use the host we dialled.
  auto d = makeTlsTransport();
  if (!d->tcpConnect(host_, port, 8000)) {
    fail("data connection failed");
    return nullptr;
  }
  return d;
}

bool FtpsClient::list(const std::string& dir, std::vector<RemoteFile>& out) {
  if (!ctrl_) return fail("not connected");
  std::string path = dir.empty() ? "/" : dir;
  if (!expect("CWD " + path, 200, 299)) return false;
  int code;
  std::string text;
  // Order: PASV, TCP connect, LIST, "150", then the data TLS handshake.
  auto data = openData();
  if (!data) return false;
  std::string cmd = "LIST\r\n";
  ctrl_->write((const uint8_t*)cmd.data(), cmd.size());
  if (!readReply(code, text) || (code != 150 && code != 125)) return fail("LIST refused");
  if (!data->handshake(ctrl_.get(), 8000)) return fail("data TLS failed (session reuse)");
  std::string listing;
  uint8_t tmp[1024];
  int n;
  while ((n = data->read(tmp, sizeof tmp, 8000)) > 0) listing.append((const char*)tmp, n);
  data->close();
  if (!readReply(code, text) || code != 226) return fail("LIST did not finish: " + text.substr(0, text.find('\n')));
  out = ftpParseListing(listing);
  return true;
}

bool FtpsClient::size(const std::string& path, uint64_t& out) {
  int code;
  std::string text;
  if (!command("SIZE " + path, code, text) || code != 213) return fail("SIZE failed");
  out = strtoull(text.c_str() + 4, nullptr, 10);
  return true;
}

bool FtpsClient::readRange(const std::string& path, uint64_t offset, size_t len, std::vector<uint8_t>& out) {
  if (!ctrl_) return fail("not connected");
  out.clear();
  auto data = openData();
  if (!data) return false;
  int code;
  std::string text;
  if (offset && (!command("REST " + std::to_string(offset), code, text) || code != 350)) return fail("REST refused");
  std::string cmd = "RETR " + path + "\r\n";
  ctrl_->write((const uint8_t*)cmd.data(), cmd.size());
  if (!readReply(code, text) || (code != 150 && code != 125)) return fail("RETR refused: " + text.substr(0, text.find('\n')));
  if (!data->handshake(ctrl_.get(), 8000)) return fail("data TLS failed (session reuse)");
  out.reserve(len);
  uint8_t tmp[2048];
  while (out.size() < len) {
    size_t want = len - out.size() < sizeof tmp ? len - out.size() : sizeof tmp;
    int n = data->read(tmp, want, 8000);
    if (n <= 0) break;
    out.insert(out.end(), tmp, tmp + n);
  }
  data->close();  // closing early aborts the transfer; the server answers 226 or 426
  readReply(code, text);
  return out.size() == len ? true : fail("short read");
}

bool FtpsClient::remove(const std::string& path) { return expect("DELE " + path, 200, 299); }

void FtpsClient::quit() {
  if (ctrl_) {
    std::string q = "QUIT\r\n";
    ctrl_->write((const uint8_t*)q.data(), q.size());
    ctrl_->close();
    ctrl_.reset();
  }
}
