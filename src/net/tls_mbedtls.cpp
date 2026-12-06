// ESP32 TLS transport on mbedTLS with session resumption (for FTPS data channels).
#ifdef ARDUINO
#include <Arduino.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>

#include "tls_transport.h"

namespace {
class MbedTls : public TlsTransport {
 public:
  MbedTls() {
    mbedtls_net_init(&net_);
    mbedtls_ssl_init(&ssl_);
    mbedtls_ssl_config_init(&conf_);
    mbedtls_ctr_drbg_init(&drbg_);
    mbedtls_entropy_init(&entropy_);
    mbedtls_ssl_session_init(&session_);
  }
  ~MbedTls() override {
    close();
    mbedtls_ssl_session_free(&session_);
    mbedtls_ssl_free(&ssl_);
    mbedtls_ssl_config_free(&conf_);
    mbedtls_ctr_drbg_free(&drbg_);
    mbedtls_entropy_free(&entropy_);
  }

  bool tcpConnect(const std::string& host, uint16_t port, int timeoutMs) override {
    err_.clear();
    host_ = host;
    int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
      err_ = "socket err";
      return false;
    }
    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (lwip_inet_pton(AF_INET, host.c_str(), &sa.sin_addr) != 1) {
      lwip_close(fd);
      err_ = "bad ip";
      return false;
    }
    int fl = lwip_fcntl(fd, F_GETFL, 0);
    lwip_fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    int rc = lwip_connect(fd, (sockaddr*)&sa, sizeof(sa));
    if (rc < 0 && errno != EINPROGRESS) {
      char b[32];
      snprintf(b, sizeof b, "tcp errno %d", errno);
      err_ = b;
      lwip_close(fd);
      return false;
    }
    if (rc != 0) {
      fd_set wfds;
      FD_ZERO(&wfds);
      FD_SET(fd, &wfds);
      timeval tv = {timeoutMs / 1000, (timeoutMs % 1000) * 1000};
      int sel = lwip_select(fd + 1, nullptr, &wfds, nullptr, &tv);
      int soerr = 0;
      socklen_t sl = sizeof(soerr);
      if (sel <= 0 || lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) != 0 || soerr != 0) {
        char b[32];
        snprintf(b, sizeof b, sel <= 0 ? "tcp timeout" : "tcp err %d", soerr);
        err_ = b;
        lwip_close(fd);
        return false;
      }
    }
    lwip_fcntl(fd, F_SETFL, fl);   // restore blocking for mbedtls_net_recv_timeout
    net_.fd = fd;
    open_ = true;
    return true;
  }

  bool handshake(TlsTransport* resumeFrom, int timeoutMs) override {
    err_.clear();
    int r = mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_, (const unsigned char*)"ftps", 4);
    if (r != 0) { char b[24]; snprintf(b, sizeof b, "drbg -0x%04x", -r); err_ = b; return false; }
    if ((r = mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT)) != 0) {
      char b[24]; snprintf(b, sizeof b, "cfg -0x%04x", -r); err_ = b; return false;
    }
#if defined(MBEDTLS_SSL_PROTO_TLS1_2) && defined(MBEDTLS_SSL_VERSION_TLS1_2)
    mbedtls_ssl_conf_max_tls_version(&conf_, MBEDTLS_SSL_VERSION_TLS1_2);
#endif
    mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_NONE);  // printer uses a self-signed cert
    mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
    mbedtls_ssl_conf_read_timeout(&conf_, timeoutMs);
    if (!host_.empty()) mbedtls_ssl_set_hostname(&ssl_, host_.c_str());
    if ((r = mbedtls_ssl_setup(&ssl_, &conf_)) != 0) {
      char b[24]; snprintf(b, sizeof b, "setup -0x%04x", -r); err_ = b; return false;
    }
    mbedtls_ssl_set_bio(&ssl_, &net_, mbedtls_net_send, nullptr, mbedtls_net_recv_timeout);
    if (resumeFrom) {
      MbedTls* from = static_cast<MbedTls*>(resumeFrom);
      if (from->haveSession_) mbedtls_ssl_set_session(&ssl_, &from->session_);
    }
    uint32_t start = millis();
    while ((r = mbedtls_ssl_handshake(&ssl_)) != 0) {
      if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
        char b[28];
        snprintf(b, sizeof b, "tls -0x%04x", -r);
        err_ = b;
        Serial.printf("[tls] handshake failed -0x%04x\n", -r);
        return false;
      }
      if (millis() - start > (uint32_t)timeoutMs) { err_ = "tls timeout"; return false; }
      vTaskDelay(1);
    }
    if (!resumeFrom && mbedtls_ssl_get_session(&ssl_, &session_) == 0) haveSession_ = true;
    tls_ = true;
    return true;
  }

  int write(const uint8_t* d, size_t len) override {
    size_t done = 0;
    while (done < len) {
      int r = mbedtls_ssl_write(&ssl_, d + done, len - done);
      if (r == MBEDTLS_ERR_SSL_WANT_WRITE || r == MBEDTLS_ERR_SSL_WANT_READ) continue;
      if (r <= 0) return -1;
      done += r;
    }
    return (int)done;
  }

  int read(uint8_t* buf, size_t len, int timeoutMs) override {
    mbedtls_ssl_conf_read_timeout(&conf_, timeoutMs);
    for (;;) {
      int r = mbedtls_ssl_read(&ssl_, buf, len);
#if defined(MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
      if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
#endif
      if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == 0) return 0;
      if (r < 0) return -1;
      return r;
    }
  }

  void close() override {
    if (tls_) mbedtls_ssl_close_notify(&ssl_);
    if (open_) mbedtls_net_free(&net_);
    tls_ = open_ = false;
  }

  std::string lastError() const override { return err_; }

 private:
  mbedtls_net_context net_;
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config conf_;
  mbedtls_ctr_drbg_context drbg_;
  mbedtls_entropy_context entropy_;
  mbedtls_ssl_session session_;
  std::string host_, err_;
  bool haveSession_ = false, open_ = false, tls_ = false;
};
}  // namespace

std::unique_ptr<TlsTransport> makeTlsTransport() { return std::unique_ptr<TlsTransport>(new MbedTls()); }
#endif
