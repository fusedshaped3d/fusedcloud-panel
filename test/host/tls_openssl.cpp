// PC test transport on OpenSSL (mirrors tls_mbedtls.cpp).
#include <arpa/inet.h>
#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "tls_transport.h"

namespace {
SSL_CTX* sharedCtx() {
  static SSL_CTX* ctx = [] {
    SSL_CTX* c = SSL_CTX_new(TLS_client_method());
    SSL_CTX_set_verify(c, SSL_VERIFY_NONE, nullptr);
    SSL_CTX_set_session_cache_mode(c, SSL_SESS_CACHE_CLIENT);
    return c;
  }();
  return ctx;
}

class OsslTls : public TlsTransport {
 public:
  ~OsslTls() override { close(); if (session_) SSL_SESSION_free(session_); }
  bool tcpConnect(const std::string& host, uint16_t port, int) override {
    fd_ = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    inet_pton(AF_INET, host.c_str(), &a.sin_addr);
    if (::connect(fd_, (sockaddr*)&a, sizeof a) != 0) return false;
    return true;
  }
  bool handshake(TlsTransport* from, int) override {
    ssl_ = SSL_new(sharedCtx());
    SSL_set_fd(ssl_, fd_);
    if (from) {
      OsslTls* f = static_cast<OsslTls*>(from);
      if (f->session_) SSL_set_session(ssl_, f->session_);
    }
    if (SSL_connect(ssl_) != 1) return false;
    if (!from) session_ = SSL_get1_session(ssl_);
    reused_ = SSL_session_reused(ssl_);
    return true;
  }
  int write(const uint8_t* d, size_t n) override { return SSL_write(ssl_, d, (int)n); }
  int read(uint8_t* b, size_t n, int timeoutMs) override {
    if (SSL_pending(ssl_) == 0) {
      pollfd p{fd_, POLLIN, 0};
      if (poll(&p, 1, timeoutMs) <= 0) return -1;
    }
    int r = SSL_read(ssl_, b, (int)n);
    return r > 0 ? r : 0;
  }
  void close() override {
    if (ssl_) { SSL_shutdown(ssl_); SSL_free(ssl_); ssl_ = nullptr; }
    if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
  }
  bool reused_ = false;
 private:
  int fd_ = -1;
  SSL* ssl_ = nullptr;
  SSL_SESSION* session_ = nullptr;
};
}  // namespace

std::unique_ptr<TlsTransport> makeTlsTransport() { return std::unique_ptr<TlsTransport>(new OsslTls()); }
