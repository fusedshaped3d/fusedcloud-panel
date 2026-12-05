// ESP32: listen for Bambu printer announcements (SSDP NOTIFY) on the LAN.
#ifdef ARDUINO
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>

#include "printers.h"

namespace {
WiFiUDP udpBroadcast, udpMulticast;
bool started = false;

void drain(WiFiUDP& u) {
  int n;
  while ((n = u.parsePacket()) > 0) {
    std::string buf(n, '\0');
    u.read((uint8_t*)&buf[0], n);
    printers().onDiscoveryPacket(buf, millis() / 1000);
  }
}
}  // namespace

void discoveryLoop() {
  if (WiFi.status() != WL_CONNECTED) {
    started = false;
    return;
  }
  if (!started) {
    udpBroadcast.begin(2021);
    udpMulticast.beginMulticast(IPAddress(239, 255, 255, 250), 1990);
    started = true;
  }
  drain(udpBroadcast);
  drain(udpMulticast);
}
#endif
