// Terminal log: what the panel sent and what the printer answered.
// Portable C++; fed by PrinterLink (sent requests + every MQTT message).
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>

enum class TermKind : uint8_t { Sent, Ok, Fail, State, Info };

struct TermLine {
  TermKind kind;
  uint32_t uptime;
  std::string text;
};

class TerminalLog {
 public:
  static constexpr size_t kMaxLines = 80;

  void sent(const std::string& requestJson, uint32_t uptime);
  void onMessage(const char* json, size_t len, uint32_t uptime);
  void info(const std::string& text, uint32_t uptime);
  void clear();

  const std::deque<TermLine>& lines() const { return lines_; }
  uint32_t version() const { return version_; }  // bumps on every new line

 private:
  void add(TermKind k, const std::string& text, uint32_t up);
  std::deque<TermLine> lines_;
  std::map<std::string, std::string> pending_;  // sequence_id -> short label
  std::string lastState_;
  int lastStage_ = -1;
  uint32_t version_ = 0;
};

TerminalLog& terminal();
