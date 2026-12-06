// Minimal TLS socket interface so the FTPS client is portable:
//  * ESP32: mbedTLS (tls_mbedtls.cpp)   * PC tests: OpenSSL (test/host)
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

class TlsTransport {
 public:
  virtual ~TlsTransport() = default;
  virtual bool tcpConnect(const std::string& host, uint16_t port, int timeoutMs) = 0;
  // resumeFrom: reuse the TLS session of another (already connected) transport.
  // Bambu printers refuse FTPS data connections that don't resume the control session.
  virtual bool handshake(TlsTransport* resumeFrom, int timeoutMs) = 0;
  virtual int write(const uint8_t* data, size_t len) = 0;                 // bytes written or -1
  virtual int read(uint8_t* buf, size_t len, int timeoutMs) = 0;          // >0 bytes, 0 closed, -1 error/timeout
  virtual void close() = 0;
  virtual std::string lastError() const { return ""; }
};

std::unique_ptr<TlsTransport> makeTlsTransport();
