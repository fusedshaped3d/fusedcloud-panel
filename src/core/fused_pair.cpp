#include "fused_pair.h"

#include <ArduinoJson.h>

#include <cstdio>
#include <cstring>

namespace fpair {

// ------------------------------------------------------------------ SHA-256 (FIPS 180-4)
namespace {
const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

struct Sha {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint8_t buf[64];
  size_t n = 0;
  uint64_t total = 0;
  void block(const uint8_t* p) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
      uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
      uint32_t t1 = hh + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
      uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }
  void add(const uint8_t* p, size_t len) {
    total += len;
    while (len) {
      size_t k = std::min(len, 64 - n);
      memcpy(buf + n, p, k);
      n += k; p += k; len -= k;
      if (n == 64) { block(buf); n = 0; }
    }
  }
  void done(uint8_t out[32]) {
    uint64_t bits = total * 8;
    uint8_t pad = 0x80;
    add(&pad, 1);
    uint8_t z = 0;
    while (n != 56) add(&z, 1);
    uint8_t L[8];
    for (int i = 0; i < 8; i++) L[i] = (uint8_t)(bits >> (56 - 8 * i));
    add(L, 8);
    for (int i = 0; i < 8; i++) { out[i * 4] = h[i] >> 24; out[i * 4 + 1] = h[i] >> 16; out[i * 4 + 2] = h[i] >> 8; out[i * 4 + 3] = h[i]; }
  }
};
}  // namespace

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  Sha s;
  s.add(data, len);
  s.done(out);
}

void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t len, uint8_t out[32]) {
  uint8_t k[64] = {0};
  if (keyLen > 64) sha256(key, keyLen, k);
  else memcpy(k, key, keyLen);
  uint8_t ip[64], op[64];
  for (int i = 0; i < 64; i++) { ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
  uint8_t inner[32];
  Sha a; a.add(ip, 64); a.add(msg, len); a.done(inner);
  Sha b; b.add(op, 64); b.add(inner, 32); b.done(out);
}

// ------------------------------------------------------------------ X25519 (after TweetNaCl, public domain)
namespace {
typedef int64_t gf[16];
const gf k121665 = {0xDB41, 1};
void car(gf o) {
  for (int i = 0; i < 16; i++) {
    o[i] += (int64_t)1 << 16;
    int64_t c = o[i] >> 16;
    o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
    o[i] -= c << 16;
  }
}
void sel(gf p, gf q, int b) {
  int64_t c = ~(b - 1);
  for (int i = 0; i < 16; i++) {
    int64_t t = c & (p[i] ^ q[i]);
    p[i] ^= t; q[i] ^= t;
  }
}
void pack(uint8_t* o, const gf n) {
  gf m, t;
  for (int i = 0; i < 16; i++) t[i] = n[i];
  car(t); car(t); car(t);
  for (int j = 0; j < 2; j++) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; i++) {
      m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
      m[i - 1] &= 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
    int b = (m[15] >> 16) & 1;
    m[14] &= 0xffff;
    sel(t, m, 1 - b);
  }
  for (int i = 0; i < 16; i++) { o[2 * i] = t[i] & 0xff; o[2 * i + 1] = t[i] >> 8; }
}
void unpack(gf o, const uint8_t* n) {
  for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
  o[15] &= 0x7fff;
}
void A(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
void Z(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
void M(gf o, const gf a, const gf b) {
  int64_t t[31] = {0};
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
  for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
  for (int i = 0; i < 16; i++) o[i] = t[i];
  car(o); car(o);
}
void S(gf o, const gf a) { M(o, a, a); }
void inv(gf o, const gf i) {
  gf c;
  for (int a = 0; a < 16; a++) c[a] = i[a];
  for (int a = 253; a >= 0; a--) {
    S(c, c);
    if (a != 2 && a != 4) M(c, c, i);
  }
  for (int a = 0; a < 16; a++) o[a] = c[a];
}
}  // namespace

void x25519(uint8_t q[32], const uint8_t n[32], const uint8_t p[32]) {
  uint8_t z[32];
  gf x, a, b, c, d, e, f;
  memcpy(z, n, 32);
  z[31] = (n[31] & 127) | 64;
  z[0] &= 248;
  unpack(x, p);
  for (int i = 0; i < 16; i++) { b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
  a[0] = d[0] = 1;
  for (int i = 254; i >= 0; --i) {
    int r = (z[i >> 3] >> (i & 7)) & 1;
    sel(a, b, r); sel(c, d, r);
    A(e, a, c); Z(a, a, c); A(c, b, d); Z(b, b, d);
    S(d, e); S(f, a); M(a, c, a); M(c, b, e);
    A(e, a, c); Z(a, a, c); S(b, a); Z(c, d, f);
    M(a, c, k121665); A(a, a, d); M(c, c, a); M(a, d, f); M(d, b, x); S(b, e);
    sel(a, b, r); sel(c, d, r);
  }
  inv(c, c);
  M(a, a, c);
  pack(q, a);
}

void x25519Base(uint8_t out[32], const uint8_t sk[32]) {
  uint8_t nine[32] = {9};
  x25519(out, sk, nine);
}

// ------------------------------------------------------------------ helpers
std::string b64e(const uint8_t* d, size_t n) {
  static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string o;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < n ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    o += T[v >> 18 & 63];
    o += T[v >> 12 & 63];
    if (i + 1 < n) o += T[v >> 6 & 63];
    if (i + 2 < n) o += T[v & 63];
  }
  return o;
}

bool b64d(const std::string& s, std::vector<uint8_t>& out) {
  out.clear();
  uint32_t acc = 0;
  int bits = 0;
  for (char ch : s) {
    int v;
    if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
    else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
    else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
    else if (ch == '-' || ch == '+') v = 62;
    else if (ch == '_' || ch == '/') v = 63;
    else if (ch == '=') break;
    else return false;
    acc = acc << 6 | v;
    bits += 6;
    if (bits >= 8) { bits -= 8; out.push_back((uint8_t)(acc >> bits)); }
  }
  return true;
}

std::string normCode(const std::string& code) {
  std::string o;
  for (char c : code) {
    if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) o += c;
  }
  return o;
}

std::string displayIdFromMac(const uint8_t m[6]) {
  char b[16];
  snprintf(b, sizeof b, "TP-%02X%02X-%02X%02X", m[2], m[3], m[4], m[5]);
  return b;
}

static void hmacStr(const std::string& key, const std::string& msg, uint8_t out[32]) {
  hmacSha256((const uint8_t*)key.data(), key.size(), (const uint8_t*)msg.data(), msg.size(), out);
}

PairStart pairRequest(const std::string& did, const std::string& name, const std::string& fw, const std::string& model,
                      const std::string& code, const uint8_t rnd[32]) {
  PairStart s;
  memcpy(s.sk, rnd, 32);
  uint8_t pub[32];
  x25519Base(pub, s.sk);
  s.pub = b64e(pub, 32);
  s.code = normCode(code);
  uint8_t proof[32];
  hmacStr(s.code, "pair|" + did + "|" + s.pub, proof);
  JsonDocument d;
  d["v"] = 1;
  d["display"] = did;
  d["name"] = name;
  d["fw"] = fw;
  d["model"] = model;
  d["pub"] = s.pub;
  d["proof"] = b64e(proof, 32);
  serializeJson(d, s.json);
  return s;
}

PairResult pairFinish(const PairStart& s, const std::string& did, int status, const std::string& body) {
  (void)did;
  PairResult r;
  JsonDocument d;
  if (status <= 0) { r.err = "network"; r.msg = "Could not reach the printer"; return r; }
  if (deserializeJson(d, body)) { r.err = "bad_reply"; r.msg = "The printer sent an unexpected answer"; return r; }
  if (!(d["ok"] | false)) {
    r.err = d["code"] | "bad_reply";
    r.msg = d["msg"] | "";
    r.triesLeft = d["tries_left"] | -1;
    return r;
  }
  std::string id = d["id"] | "", ppub = d["pub"] | "", tok = d["token"] | "", conf = d["confirm"] | "";
  std::vector<uint8_t> pk, tk, cf;
  if (id.empty() || !b64d(ppub, pk) || pk.size() != 32 || !b64d(tok, tk) || tk.size() != 32 || !b64d(conf, cf) || cf.size() != 32) {
    r.err = "bad_reply"; r.msg = "The printer sent an unexpected answer"; return r;
  }
  uint8_t want[32];
  hmacStr(s.code, "ok|" + id + "|" + ppub + "|" + s.pub, want);
  uint8_t diff = 0;
  for (int i = 0; i < 32; i++) diff |= want[i] ^ cf[i];
  if (diff) { r.err = "fake_printer"; r.msg = "This device does not know the code. Not paired."; return r; }
  uint8_t shared[32], k[32];
  x25519(shared, s.sk, pk.data());
  std::string info = "fused-display-v1|" + s.code;
  hmacSha256(shared, 32, (const uint8_t*)info.data(), info.size(), k);
  for (int i = 0; i < 32; i++) r.token[i] = tk[i] ^ k[i];
  r.ok = true;
  r.printerId = id;
  r.name = d["name"] | "";
  r.serverTime = d["time"] | 0L;
  return r;
}

std::string requestSig(const uint8_t token[32], const std::string& display, const std::string& ts, const std::string& nonce,
                       const std::string& method, const std::string& path, const std::string& body) {
  uint8_t h[32], sig[32];
  sha256((const uint8_t*)body.data(), body.size(), h);
  std::string msg = display + "|" + ts + "|" + nonce + "|" + method + "|" + path + "|" + b64e(h, 32);
  hmacSha256(token, 32, (const uint8_t*)msg.data(), msg.size(), sig);
  return b64e(sig, 32);
}

SignedHeaders sign(const uint8_t token[32], const std::string& display, long t, uint32_t rnd, const std::string& method,
                   const std::string& path, const std::string& body) {
  SignedHeaders h;
  h.display = display;
  h.time = std::to_string(t);
  char n[20];
  static uint32_t counter = 0;
  snprintf(n, sizeof n, "%08x%04x", (unsigned)rnd, (unsigned)(++counter & 0xffff));
  h.nonce = n;
  h.sig = requestSig(token, display, h.time, h.nonce, method, path, body);
  return h;
}

}  // namespace fpair
