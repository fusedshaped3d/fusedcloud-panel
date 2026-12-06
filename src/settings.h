#pragma once
#include <Arduino.h>

struct PanelSettings {
  String printerName = "Printer";
  String host;         // printer IP
  String serial;
  String accessCode;
  String model;        // "P1S", "A1", "H2D" ... (empty = guess from serial)
  String hubUrl;       // e.g. http://192.168.1.10:8000 (Phase 3; gives thumbnails, files)
  uint8_t brightness = 80;
  uint16_t dimAfterSec = 120;   // sleep after this many idle seconds; 0 = never
  uint8_t sleepStyle = 2;       // 0 clock screen, 1 screen off, 2 clock then off after 10 min
  bool stayOnPrinting = true;   // while printing: clock with progress, never fully dark
  int16_t tzOffsetMin = 330;    // UTC+5:30
  String lockPin;               // 4 digits; empty = screen lock off
  bool lockOnDim = true;        // lock when the screen dims (if a PIN is set)
  bool sound = true;            // buzzer beeps for events
  bool popups = true;           // pop-up cards for finished/failed/attention events
  uint8_t theme = 0;            // ui::kThemes index (Midnight, Graphite, OLED black, Ocean, Forest)
  uint8_t accent = 0;           // ui::kAccents index (Blue, Bambu green, Orange, Purple, Teal, Pink)
  bool motion = false;           // animations (off = calmer, less CPU)

  // Independent FusedCloud Relay (outbound TLS MQTT: HiveMQ / EMQX / self-hosted)
  bool relayOn = false;
  String relayHost;
  uint16_t relayPort = 8883;
  String relayUser;
  String relayPass;

  bool complete() const { return host.length() && serial.length() && accessCode.length() == 8; }
};

PanelSettings& settings();
void settingsLoad();
void settingsSave();
void settingsFactoryReset();   // wipes printer + Wi-Fi settings, then restart

// Connect to Wi-Fi. Opens the "BambuPanel-XXXX" captive portal on first boot,
// when forcePortal is true, or if saved Wi-Fi fails. The portal also asks for
// printer IP, serial, access code, model and hub address.
bool wifiSetup(bool forcePortal);
