#pragma once
#include "Arduino.h"
struct IPAddress { String toString() const { return String("0.0.0.0"); } };
enum { WL_CONNECTED = 3, WIFI_STA = 1 };
struct WiFiClass { int status() { return 0; } int RSSI() { return -50; } IPAddress localIP() { return {}; } void mode(int) {} void setAutoReconnect(bool) {} };
extern WiFiClass WiFi;
