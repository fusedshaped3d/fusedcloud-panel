#pragma once
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <algorithm>
using std::min; using std::max;
class String {
 public:
  std::string s;
  String() {}
  String(const char* c) : s(c ? c : "") {}
  String(const std::string& x) : s(x) {}
  String(int v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {}
  String(uint32_t v, int) : s(std::to_string(v)) {}
  bool operator==(const String& o) const { return s == o.s; }
  const char* c_str() const { return s.c_str(); }
  unsigned length() const { return s.size(); }
  bool isEmpty() const { return s.empty(); }
  void trim() {}
  bool endsWith(const char* x) const { return false; }
  void remove(unsigned) {}
  String operator+(const String& o) const { return String(s + o.s); }
  friend String operator+(const char* a, const String& b) { return String(std::string(a) + b.s); }
};
#define HEX 16
inline unsigned long millis() { return 0; }
inline void delay(unsigned long) {}
struct EspClass { uint64_t getEfuseMac() { return 0; } void restart() {} };
extern EspClass ESP;
struct SerialT { void begin(int) {} void println(const char*) {} };
extern SerialT Serial;
inline long map(long x, long a, long b, long c, long d) { return (x - a) * (d - c) / (b - a) + c; }
