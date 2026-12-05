// Implicit-FTPS client (port 990) for the printer's SD card / USB storage.
// Portable: all TLS goes through TlsTransport.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ftp_proto.h"
#include "tls_transport.h"

class FtpsClient {
 public:
  bool connect(const std::string& host, const std::string& accessCode, uint16_t port = 990);
  bool list(const std::string& dir, std::vector<RemoteFile>& out);
  bool size(const std::string& path, uint64_t& out);
  // Read 'len' bytes starting at 'offset' (uses REST), so a 3MF's index and
  // thumbnail can be fetched without downloading the whole file.
  bool readRange(const std::string& path, uint64_t offset, size_t len, std::vector<uint8_t>& out);
  bool remove(const std::string& path);
  void quit();
  bool connected() const { return ctrl_ != nullptr; }
  const std::string& lastError() const { return err_; }

 private:
  bool readReply(int& code, std::string& text, int timeoutMs = 8000);
  bool command(const std::string& cmd, int& code, std::string& text);
  bool expect(const std::string& cmd, int okLow, int okHigh);
  std::unique_ptr<TlsTransport> openData();
  bool fail(const std::string& e);

  std::unique_ptr<TlsTransport> ctrl_;
  std::string host_, err_, buf_;
};
