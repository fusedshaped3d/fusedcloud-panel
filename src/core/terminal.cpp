#include "terminal.h"

#include <ArduinoJson.h>

#include <cstring>

#include "printer_state.h"

namespace {
// "G28\nM400\n" -> "G28 | M400"
std::string oneLine(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
  std::string out;
  for (char c : s) {
    if (c == '\n') out += " | ";
    else out += c;
  }
  return out.size() > 70 ? out.substr(0, 67) + "..." : out;
}

std::string label(JsonObjectConst body) {
  std::string cmd = body["command"] | "";
  if (cmd == "gcode_line") return oneLine(body["param"] | "");
  if (cmd == "print_speed") return std::string("speed level ") + (body["param"] | "?");
  if (cmd == "ledctrl") return std::string("light ") + (body["led_node"] | "") + " " + (body["led_mode"] | "");
  if (cmd == "ams_change_filament") {
    int t = body["target"] | -1;
    return t == 255 ? "unload filament" : "load filament slot " + std::to_string(t);
  }
  if (cmd == "skip_objects") return "skip objects";
  if (cmd == "project_file") return std::string("start ") + (body["subtask_name"] | "file");
  return cmd;
}
}  // namespace

TerminalLog& terminal() {
  static TerminalLog t;
  return t;
}

void TerminalLog::add(TermKind k, const std::string& text, uint32_t up) {
  lines_.push_back({k, up, text});
  while (lines_.size() > kMaxLines) lines_.pop_front();
  version_++;
}

void TerminalLog::clear() {
  lines_.clear();
  version_++;
}

void TerminalLog::info(const std::string& text, uint32_t up) { add(TermKind::Info, text, up); }

void TerminalLog::sent(const std::string& json, uint32_t up) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  for (JsonPairConst kv : doc.as<JsonObjectConst>()) {
    JsonObjectConst body = kv.value();
    std::string cmd = body["command"] | "";
    if (cmd == "pushall" || cmd == "get_version") return;  // background polling, not interesting
    std::string l = label(body);
    std::string seq = body["sequence_id"] | "";
    if (!seq.empty()) {
      pending_[seq] = l;
      while (pending_.size() > 30) pending_.erase(pending_.begin());
    }
    add(TermKind::Sent, l, up);
    return;
  }
}

void TerminalLog::onMessage(const char* json, size_t len, uint32_t up) {
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return;
  for (JsonPairConst kv : doc.as<JsonObjectConst>()) {
    JsonObjectConst body = kv.value();
    if (body.isNull()) continue;
    std::string cmd = body["command"] | "";
    if (cmd == "push_status") {
      const char* st = body["gcode_state"] | "";
      if (*st && lastState_ != st) {
        if (!lastState_.empty()) add(TermKind::State, std::string("state ") + lastState_ + " -> " + st, up);
        lastState_ = st;
      }
      int stage = body["stg_cur"] | -2;
      if (stage != -2 && stage != lastStage_) {
        const char* t = stageText(stage);
        if (t && lastStage_ != -1) add(TermKind::State, std::string("stage: ") + t, up);
        lastStage_ = stage;
      }
      continue;
    }
    if (body["result"].isNull()) continue;  // not a reply
    std::string seq = body["sequence_id"] | "";
    std::string what = label(body);
    auto it = pending_.find(seq);
    if (it != pending_.end()) {
      what = it->second;
      pending_.erase(it);
    }
    std::string result = body["result"] | "";
    for (char& c : result) c = (char)tolower(c);
    if (result == "success" || result == "ok") {
      add(TermKind::Ok, "ok  " + what, up);
    } else {
      std::string reason = body["reason"] | "";
      add(TermKind::Fail, "failed  " + what + (reason.empty() ? "" : "  (" + reason + ")"), up);
    }
  }
}
