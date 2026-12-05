// Fused Display pairing (panel side). Protocol: Fused OS docs/fused_display_protocol.md
//
// The printer shows an access code. The panel never sends the code: it sends
// HMAC(code, "pair|<display id>|<panel X25519 key>"), the printer answers with its own
// X25519 key, a confirmation HMAC (so a fake printer can't pretend) and the display key
// encrypted with HMAC(X25519 shared secret, "fused-display-v1|<code>").
// After that every Moonraker request goes to http://<printer>:<d>/mr/<path> signed with
// HMAC(key, "<display>|<time>|<nonce>|<METHOD>|<path?query>|<b64url sha256(body)>").
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fpair {

void sha256(const uint8_t* data, size_t len, uint8_t out[32]);
void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t len, uint8_t out[32]);
void x25519(uint8_t out[32], const uint8_t sk[32], const uint8_t pk[32]);
void x25519Base(uint8_t out[32], const uint8_t sk[32]);
std::string b64e(const uint8_t* d, size_t n);   // base64url, no padding
bool b64d(const std::string& s, std::vector<uint8_t>& out);

std::string normCode(const std::string& code);          // "k7q2 m9pd" -> "K7Q2M9PD"
std::string displayIdFromMac(const uint8_t mac[6]);     // "TP-3F9A-12C0"

struct PairStart {
  std::string json;     // POST /display/pair body
  std::string code;     // normalised
  std::string pub;      // b64 panel key
  uint8_t sk[32];
};
PairStart pairRequest(const std::string& displayId, const std::string& name, const std::string& fw,
                      const std::string& model, const std::string& code, const uint8_t random32[32]);

struct PairResult {
  bool ok = false;
  std::string err, msg;          // err: expired | bad_code | locked | limit | fake_printer | bad_reply | network
  int triesLeft = -1;
  std::string printerId, name;
  uint8_t token[32] = {0};
  long serverTime = 0;
};
PairResult pairFinish(const PairStart& s, const std::string& displayId, int httpStatus, const std::string& body);

std::string requestSig(const uint8_t token[32], const std::string& display, const std::string& ts, const std::string& nonce,
                       const std::string& method, const std::string& path, const std::string& body);

// "/printer/info" -> headers to add (X-Fused-Display/Time/Nonce/Sig)
struct SignedHeaders {
  std::string display, time, nonce, sig;
};
SignedHeaders sign(const uint8_t token[32], const std::string& display, long unixTime, uint32_t nonceRand,
                   const std::string& method, const std::string& path, const std::string& body);

}  // namespace fpair
