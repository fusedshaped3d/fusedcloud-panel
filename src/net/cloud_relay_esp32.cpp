// Independent FusedCloud Relay client (outbound TLS MQTT from ESP32-S3 to HiveMQ / EMQX / self-hosted broker).
#include "cloud_relay.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <deque>
#include <mutex>
#include <vector>

#include "../core/commands.h"
#include "../platform.h"
#include "../printers.h"
#include "../settings.h"
#include "fused_net.h"

namespace {
struct RelayCmd {
  int idx = 0;
  std::string action;
  int val = 0;
  std::string text;
};

std::mutex mu;
std::string stateJson;
std::deque<RelayCmd> cmdQueue;
volatile RelayStatus gStatus = RelayStatus::Off;
volatile bool wantReconnect = false;
TaskHandle_t relayTask = nullptr;
uint32_t lastBuildMs = 0;

const char* jobName(JobState j) {
  switch (j) {
    case JobState::Running: return "printing";
    case JobState::Paused: return "paused";
    case JobState::Prepare: return "prepare";
    case JobState::Finished: return "finished";
    case JobState::Failed: return "failed";
    default: return "idle";
  }
}

void buildStateSnapshot() {
  JsonDocument doc;
  doc["panel"] = panelDisplayId();
  doc["fw"] = kPanelFirmwareVersion;
  doc["ip"] = panelIp();
  doc["rssi"] = wifiRssi();
  doc["uptime"] = uptimeSec();
  JsonArray arr = doc["printers"].to<JsonArray>();
  Printers& ps = printers();
  for (int i = 0; i < ps.count(); i++) {
    PrinterSlot& slot = ps.slot(i);
    PrinterState& st = slot.link.state();
    JsonObject o = arr.add<JsonObject>();
    o["idx"] = i;
    o["name"] = slot.cfg.name;
    o["kind"] = slot.cfg.isKlipper() ? (st.klipper.fused ? "fusedos" : "klipper") : "bambu";
    o["model"] = slot.cfg.model;
    o["serial"] = slot.cfg.serial;
    o["online"] = slot.link.status() == LinkStatus::Online;
    o["job"] = jobName(st.job());
    o["progress"] = st.progress;
    o["layer"] = st.layer;
    o["total_layers"] = st.totalLayers;
    o["rem_min"] = st.remainingMin;
    if (!isnan(st.nozzle)) o["nozzle"] = (int)lroundf(st.nozzle);
    if (!isnan(st.nozzleTarget)) o["nozzle_target"] = (int)lroundf(st.nozzleTarget);
    if (!isnan(st.bed)) o["bed"] = (int)lroundf(st.bed);
    if (!isnan(st.bedTarget)) o["bed_target"] = (int)lroundf(st.bedTarget);
    if (!isnan(st.chamber)) o["chamber"] = (int)lroundf(st.chamber);
    o["fan_part"] = st.fanPartPct;
    o["speed_lvl"] = st.speedLevel;
    if (!st.file.empty()) o["file"] = st.file;
    if (st.hasError()) o["error"] = true;
  }
  std::string out;
  serializeJson(doc, out);
  std::lock_guard<std::mutex> l(mu);
  stateJson.swap(out);
}

void onRelayMessage(uint8_t* payload, unsigned int len) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;
  RelayCmd c;
  c.idx = doc["idx"] | 0;
  c.action = doc["action"] | "";
  c.val = doc["val"] | 0;
  c.text = doc["text"] | "";
  if (c.action.empty()) return;
  std::lock_guard<std::mutex> l(mu);
  if (cmdQueue.size() < 16) cmdQueue.push_back(std::move(c));
}

void cloudRelayTask(void*) {
  WiFiClientSecure tls;
  tls.setInsecure();
  tls.setHandshakeTimeout(8);
  PubSubClient mqtt(tls);
  mqtt.setBufferSize(8192);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(5);
  mqtt.setCallback([](char*, uint8_t* p, unsigned int n) { onRelayMessage(p, n); });

  uint32_t lastAttempt = 0, retryMs = 3000, lastPub = 0;
  std::string lastSent;
  std::string panelId = panelDisplayId();
  std::string stateTopic = "fusedcloud/" + panelId + "/state";
  std::string cmdTopic = "fusedcloud/" + panelId + "/cmd";

  for (;;) {
    PanelSettings s = settings();
    if (!s.relayOn || s.relayHost.isEmpty()) {
      if (mqtt.connected()) mqtt.disconnect();
      gStatus = RelayStatus::Off;
      wantReconnect = false;
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    if (WiFi.status() != WL_CONNECTED) {
      if (mqtt.connected()) mqtt.disconnect();
      gStatus = RelayStatus::NoWifi;
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    if (wantReconnect) {
      wantReconnect = false;
      if (mqtt.connected()) mqtt.disconnect();
      lastAttempt = 0;
      retryMs = 2000;
    }
    if (!mqtt.connected()) {
      gStatus = RelayStatus::Connecting;
      if (!lastAttempt || millis() - lastAttempt >= retryMs) {
        lastAttempt = millis();
        mqtt.setServer(s.relayHost.c_str(), s.relayPort ? s.relayPort : 8883);
        String cid = "fc-panel-" + String((uint32_t)ESP.getEfuseMac(), HEX);
        const char* u = s.relayUser.isEmpty() ? nullptr : s.relayUser.c_str();
        const char* p = s.relayPass.isEmpty() ? nullptr : s.relayPass.c_str();
        if (mqtt.connect(cid.c_str(), u, p)) {
          gStatus = RelayStatus::Online;
          retryMs = 3000;
          lastSent.clear();
          mqtt.subscribe(cmdTopic.c_str());
        } else {
          int rc = mqtt.state();
          gStatus = (rc == 4 || rc == 5) ? RelayStatus::AuthFailed : RelayStatus::Connecting;
          retryMs = retryMs < 60000 ? retryMs * 2 : 60000;
        }
      }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    mqtt.loop();
    std::string snap;
    {
      std::lock_guard<std::mutex> l(mu);
      snap = stateJson;
    }
    if (!snap.empty() && (snap != lastSent || millis() - lastPub >= 15000)) {
      if (mqtt.publish(stateTopic.c_str(), (const uint8_t*)snap.data(), snap.size(), true)) {
        lastSent = snap;
        lastPub = millis();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void dispatchCmd(const RelayCmd& c) {
  Printers& ps = printers();
  if (c.idx < 0 || c.idx >= ps.count()) return;
  PrinterLink& link = ps.slot(c.idx).link;
  Commands cmd;
  if (c.action == "pause") link.send(cmd.pause());
  else if (c.action == "resume") link.send(cmd.resume());
  else if (c.action == "stop") link.send(cmd.stop());
  else if (c.action == "nozzle") link.send(cmd.nozzleTemp(c.val));
  else if (c.action == "bed") link.send(cmd.bedTemp(c.val));
  else if (c.action == "speed") link.send(cmd.speed(c.val));
  else if (c.action == "fan") link.send(cmd.fan(Fan::Part, c.val));
  else if (c.action == "light") link.send(cmd.light(c.val != 0));
  else if (c.action == "gcode" && !c.text.empty()) link.send(cmd.gcode(c.text));
}
}  // namespace

void cloudRelayBegin() {
  if (!relayTask) {
    xTaskCreatePinnedToCore(cloudRelayTask, "cloud_relay", 12 * 1024, nullptr, 1, &relayTask, 0);
  }
}

void cloudRelayLoop() {
  if (!settings().relayOn) return;
  if (millis() - lastBuildMs >= 3000) {
    lastBuildMs = millis();
    buildStateSnapshot();
  }
  std::deque<RelayCmd> todo;
  {
    std::lock_guard<std::mutex> l(mu);
    todo.swap(cmdQueue);
  }
  for (const auto& c : todo) dispatchCmd(c);
}

void cloudRelayReconnect() { wantReconnect = true; }
RelayStatus cloudRelayStatus() { return gStatus; }

std::string cloudRelayStatusText() {
  switch (gStatus) {
    case RelayStatus::Off: return "Off";
    case RelayStatus::NoWifi: return "Waiting for Wi-Fi";
    case RelayStatus::Connecting: return "Connecting...";
    case RelayStatus::Online: return "Connected";
    case RelayStatus::AuthFailed: return "Auth failed";
  }
  return "Off";
}
