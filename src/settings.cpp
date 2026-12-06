#include "settings.h"

#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "profiles.h"

namespace {
PanelSettings gSettings;
Preferences prefs;
bool shouldSave = false;
}  // namespace

PanelSettings& settings() { return gSettings; }

void settingsLoad() {
  prefs.begin("panel", false);
  gSettings.printerName = prefs.getString("name", "Printer");
  gSettings.host = prefs.getString("host", "");
  gSettings.serial = prefs.getString("serial", "");
  gSettings.accessCode = prefs.getString("code", "");
  gSettings.model = prefs.getString("model", "");
  gSettings.hubUrl = prefs.getString("hub", "");
  gSettings.tzOffsetMin = prefs.getShort("tz", 330);
  gSettings.lockPin = prefs.getString("pin", "");
  gSettings.lockOnDim = prefs.getBool("lockdim", true);
  gSettings.sound = prefs.getBool("sound", true);
  gSettings.popups = prefs.getBool("popups", true);
  gSettings.brightness = prefs.getUChar("bright", 80);
  gSettings.dimAfterSec = prefs.getUShort("dim", 120);
  gSettings.sleepStyle = prefs.getUChar("slst", 2);
  gSettings.stayOnPrinting = prefs.getBool("slpr", true);
  gSettings.theme = prefs.getUChar("theme", 0);
  gSettings.accent = prefs.getUChar("accent", 0);
  gSettings.motion = prefs.getBool("mot2", false);   // off by default: fades / moving art cost frame time
  gSettings.relayOn = prefs.getBool("relay_on", false);
  gSettings.relayHost = prefs.getString("relay_h", "");
  gSettings.relayPort = prefs.getUShort("relay_p", 8883);
  gSettings.relayUser = prefs.getString("relay_u", "");
  gSettings.relayPass = prefs.getString("relay_pw", "");
  prefs.end();
}

void settingsSave() {
  prefs.begin("panel", false);
  prefs.putString("name", gSettings.printerName);
  prefs.putString("host", gSettings.host);
  prefs.putString("serial", gSettings.serial);
  prefs.putString("code", gSettings.accessCode);
  prefs.putString("model", gSettings.model);
  prefs.putString("hub", gSettings.hubUrl);
  prefs.putShort("tz", gSettings.tzOffsetMin);
  prefs.putString("pin", gSettings.lockPin);
  prefs.putBool("lockdim", gSettings.lockOnDim);
  prefs.putBool("sound", gSettings.sound);
  prefs.putBool("popups", gSettings.popups);
  prefs.putUChar("bright", gSettings.brightness);
  prefs.putUShort("dim", gSettings.dimAfterSec);
  prefs.putUChar("slst", gSettings.sleepStyle);
  prefs.putBool("slpr", gSettings.stayOnPrinting);
  prefs.putUChar("theme", gSettings.theme);
  prefs.putUChar("accent", gSettings.accent);
  prefs.putBool("mot2", gSettings.motion);
  prefs.putBool("relay_on", gSettings.relayOn);
  prefs.putString("relay_h", gSettings.relayHost);
  prefs.putUShort("relay_p", gSettings.relayPort);
  prefs.putString("relay_u", gSettings.relayUser);
  prefs.putString("relay_pw", gSettings.relayPass);
  prefs.end();
}

void settingsFactoryReset() {
  prefs.begin("panel", false);
  prefs.clear();
  prefs.end();
  prefs.begin("store", false);
  prefs.clear();
  prefs.end();
  WiFiManager wm;
  wm.resetSettings();
  delay(300);
  ESP.restart();
}

bool wifiSetup(bool forcePortal) {
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setConnectTimeout(20);
  wm.setConfigPortalTimeout(600);
  wm.setTitle("Bambu Touch Panel");
  wm.setSaveConfigCallback([] { shouldSave = true; });

  WiFiManagerParameter pName("name", "First printer name (optional, more can be added on the panel)", gSettings.printerName.c_str(), 24);
  WiFiManagerParameter pHost("host", "Printer IP (printer screen: WLAN)", gSettings.host.c_str(), 40);
  WiFiManagerParameter pSerial("serial", "Printer serial number", gSettings.serial.c_str(), 24);
  WiFiManagerParameter pCode("code", "Access code (8 characters)", gSettings.accessCode.c_str(), 9);
  WiFiManagerParameter pModel("model", "Model: A1 mini, A1, P1P, P1S, P2S, X1C, X1E, X2D, H2D, H2S, H2C (blank = auto)",
                              gSettings.model.c_str(), 12);
  wm.addParameter(&pName);
  wm.addParameter(&pHost);
  wm.addParameter(&pSerial);
  wm.addParameter(&pCode);
  WiFiManagerParameter pHub("hub", "Hub address, optional (e.g. http://192.168.1.10:8000)", gSettings.hubUrl.c_str(), 64);
  wm.addParameter(&pModel);
  wm.addParameter(&pHub);

  char apName[24];
  snprintf(apName, sizeof(apName), "BambuPanel-%04X", (uint16_t)(ESP.getEfuseMac() & 0xFFFF));

  bool ok;
  if (forcePortal)
    ok = wm.startConfigPortal(apName);
  else
    ok = wm.autoConnect(apName);

  if (shouldSave) {
    gSettings.printerName = pName.getValue();
    gSettings.host = pHost.getValue();
    gSettings.serial = pSerial.getValue();
    gSettings.accessCode = pCode.getValue();
    gSettings.model = pModel.getValue();
    gSettings.hubUrl = pHub.getValue();
    gSettings.hubUrl.trim();
    while (gSettings.hubUrl.endsWith("/")) gSettings.hubUrl.remove(gSettings.hubUrl.length() - 1);
    gSettings.host.trim();
    gSettings.serial.trim();
    gSettings.accessCode.trim();
    gSettings.model.trim();
    if (gSettings.model.isEmpty()) {
      const char* guess = guessModelFromSerial(gSettings.serial.c_str());
      if (guess) gSettings.model = guess;
    }
    settingsSave();
    shouldSave = false;
  }
  WiFi.setAutoReconnect(true);
  return ok && WiFi.status() == WL_CONNECTED;
}
