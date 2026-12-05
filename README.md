# FusedCloud Touch Panel

A Wi-Fi touch screen for 3D printers, built on an ESP32-S3 display board. One panel controls up to six printers:
**Bambu Lab** printers (local network, MQTT), and **Klipper** and **Fused OS** printers (Moonraker). It sits next to
your printers like a Panda Touch, with a KlipperScreen / HelixScreen-style screen for Klipper machines.

Made by [PHEONIXLOGOS 3D](https://pheonixlogos3d.in) for the Fused OS printer platform.

<p>
<img src="docs/screens/readme-home.png" width="49%" alt="Home screen with brand cards">
<img src="docs/screens/readme-klipper-home.png" width="49%" alt="Klipper screen">
<img src="docs/screens/readme-bambu-home.png" width="49%" alt="Bambu printer printing">
<img src="docs/screens/readme-calibration.png" width="49%" alt="Live bed mesh progress">
</p>

**Try it in the browser:** the `web-demo/` folder builds the same firmware to WebAssembly with simulated printers.

---

## Contents

- [Features](#features)
- [Supported hardware](#supported-hardware)
- [Install](#install)
- [First start](#first-start)
- [Adding printers](#adding-printers)
- [Updates (OTA)](#updates-ota)
- [Making a release](#making-a-release)
- [Building from source](#building-from-source)
- [Project layout](#project-layout)
- [Tests](#tests)
- [Security](#security)
- [Troubleshooting](#troubleshooting)
- [Credits and licences](#credits-and-licences)

## Features

**One home screen**
- Start-up animation, then brand cards: Bambu Lab, Klipper / Fused OS. Tap a brand, then a printer.
- "Printing now" shortcuts, a farm view of every printer, and a house button on every printer screen to come back.
- On-screen Wi-Fi setup with saved networks (joins the strongest, moves to another if one drops).
- Sleep mode: clock screen with running prints, screen off, or clock-then-off. Touch to wake; new alerts wake it.
- Themes, accent colours, sounds, screen lock with PIN.

**Bambu Lab** (A1, A1 mini, P1P, P1S, X1, X1C, X1E, H2D and newer)
- Live job view with the model picture, layers, time left, temperatures, speed modes, fans and lights.
- AMS, AMS 2 Pro and AMS HT (up to 4 + 8 units): realistic AMS view, load and unload animation, filament editing, drying.
- Camera (P1 / A1 built-in stream, or an external MJPEG camera), skip objects, calibration steps, HMS errors with help links.
- Files on the printer's SD card with thumbnails, print history, maintenance timers.

**Klipper and Fused OS**
- Its own screen: Home, Move, Temp, Files, Macros, Console, Tune, Fused, System.
- **Macros** with their parameters read from your config (fields pre-filled with the defaults), search and favourites.
- **Live progress** for every calibration and macro, with an animation per type (bed mesh, input shaper, belts, PID,
  QGL / Z tilt, homing, Fused self-test).
- **Only what the printer has**: calibrations and controls appear only when the hardware and macros exist.
- **Multi-material**: Happy Hare (ERCF v2, TradRack, 3MS, Pico MMU, EMU, Angry Beaver, Night Owl), AFC (BoxTurtle,
  NightOwl, HTLF, QuattroBox, ViViD), klipper-toolchanger (StealthChanger, TapChanger, MadMax); SMuFF, BMCU,
  3DChameleon, KCM and Panda feeder are recognised by name.
- Temperature graph, bed mesh height map, power devices, print history, firmware retraction, console, updates and
  restarts.
- **Fused OS**: AI Guard (checks, sensitivity, false alarms), health and maintenance, power-loss resume, dryer, lights,
  FusedCloud phone pairing.

**Pair a Fused OS printer with a code**: no IP address. The panel finds the printer by its permanent ID and follows it
when its IP changes. See [Adding printers](#adding-printers).

**Updates over Wi-Fi** from GitHub releases, or from a computer on the same Wi-Fi.

**SD card (optional)**: event history and a backup of the printer list.

<p>
<img src="docs/screens/readme-temperatures.png" width="32%" alt="Temperature graph">
<img src="docs/screens/readme-system.png" width="32%" alt="System page">
<img src="docs/screens/readme-sleep-clock.png" width="32%" alt="Sleep clock">
</p>

## Supported hardware

| Board | Screen | Build environment |
| --- | --- | --- |
| **Waveshare ESP32-S3-Touch-LCD-7** (N16R8) | 7", 800×480, GT911 | `waveshare_7in` (default) |
| Sunton ESP32-8048S070C | 7", 800×480 | `sunton_7in` |
| Sunton ESP32-8048S043C | 4.3", 800×480 | `sunton_4in3` |

All need an ESP32-S3 with 16 MB flash and 8 MB PSRAM. Other ESP32-S3 RGB boards work by adding their pins to
`include/board_pins.h`.

## Install

### Easiest: in the browser (first time only)

1. Connect the panel to a computer with a USB-C cable.
2. Open **https://fusedshaped3d.github.io/fusedcloud-panel/** in Chrome or Edge.
3. Click **Install** for your board and choose the serial port. It takes about a minute.

After this the panel updates itself over Wi-Fi.

### With PlatformIO

See [Building from source](#building-from-source), then `pio run -e waveshare_7in -t upload`.

## First start

1. The FusedCloud animation plays, then the panel asks for Wi-Fi. Pick your network and type the password.
   (No screen nearby? Tap *Set up from phone* and join the Wi-Fi `BambuPanel-XXXX` from a phone.)
2. The home screen opens and offers to add a printer.

## Adding printers

**Bambu Lab:** Home > Bambu Lab > Add. You need the printer's IP address, serial number and access code (printer
screen: Settings > Device and Settings > WLAN). Turn on **LAN Only** and **Developer Mode** on the printer.
Printers on the same network are also found automatically.

**Fused OS (recommended for Fused printers):**
1. On the printer's dashboard: **Connect phone > Display > Show access code**.
2. On the panel: **Home > Klipper / Fused OS > Pair Fused OS printer**, type the code (for example `K7Q2-M9PD`), tap
   **Pair**.

The panel saves the printer's ID and its own key. The printer lists the panel with its display ID, MAC address, IP
address, Wi-Fi and firmware, and can remove it at any time. Needs Fused OS 0.18 or newer.

<img src="docs/screens/readme-pair-code.png" width="49%" alt="Pair with access code">

**Other Klipper printers:** Home > Klipper / Fused OS > Add by IP address. Moonraker port `7125`, API key only if your
Moonraker asks for one.

## Updates (OTA)

On the panel: **gear > Updates > Check for updates**, then **Install**. The panel reads
`releases/latest/download/latest-<board>.json` from this repository, downloads the firmware, checks its SHA-256 and
only then switches to it. If anything fails, the old firmware keeps running.

From a computer on the same Wi-Fi: switch on **Allow update from a computer** (open for 10 minutes), then either open
`http://<panel-ip>/update` and upload `firmware.bin`, or upload from PlatformIO:

```bash
pio run -e waveshare_7in -t upload --upload-port <panel-ip>
```

## Making a release

On GitHub: **Actions > release > Run workflow**, type the version (for example `0.15.0`) and run it. Or from a
computer:

```bash
git tag v0.15.0
git push --tags
```

GitHub Actions (`.github/workflows/release.yml`) then:
1. builds every board,
2. publishes a release with `firmware-<board>.bin`, a full image `full-<board>.bin` and `latest-<board>.json`,
3. updates the browser installer on GitHub Pages.

Panels see the new version under gear > Updates. The version number comes from the tag.

One-time setup: **Settings > Pages > Source: GitHub Actions**. To publish from another repository, change `[fw] repo`
in `platformio.ini`.

## Building from source

1. Install [VS Code](https://code.visualstudio.com/) with the **PlatformIO** extension (or `pip install platformio`).
2. Open this folder. Libraries download by themselves.
3. Build and upload:

```bash
pio run -e waveshare_7in -t upload
pio device monitor        # logs at 115200 baud
```

Library versions are pinned in `platformio.ini` (Arduino-ESP32 2.x, LVGL 9.2, GFX Library 1.4.9).

## Project layout

```
src/
  main.cpp               start-up, Wi-Fi, loop
  core/                  printer logic, no hardware: Bambu state and commands, Moonraker, pairing crypto,
                         sleep rules, AMS, profiles (tested on a PC)
  ui/                    every screen (LVGL 9): launcher, Bambu pages, Klipper screen, sleep, pairing ...
  net/                   ESP32 networking: FTPS files, OTA, Fused pairing, SD card
  printer_link.cpp       one connection per printer (MQTT for Bambu, HTTP for Moonraker)
include/board_pins.h     pins and timings per board
test/host/               PC tests (g++)
web-demo/                the same firmware in the browser, with simulated printers, and the UI audit
tools/make_manifest.py   release manifests
docs/                    screenshots, browser installer
```

## Tests

Core logic, on a PC (needs `g++`, OpenSSL and zlib headers):

```bash
cd test/host
g++ -std=c++17 -I<ArduinoJson>/src -I../../src/core -I../../src/net -I../../src \
    test_core.cpp inflate_zlib.cpp tls_openssl.cpp ../../src/core/*.cpp ../../src/net/file_service_core.cpp \
    ../../src/net/remote_3mf.cpp ../../src/net/ftps_client.cpp -lz -lssl -lcrypto -o test_core && ./test_core
```

The browser demo in `web-demo/` also runs an automatic UI audit that taps through every screen.

## Security

- Bambu printers: LAN mode with the printer's access code, over TLS.
- Fused OS pairing: the access code never crosses the network (HMAC proof and X25519 key agreement); each panel gets
  its own key; every request is signed with a time and a nonce, so copied requests are refused. Protocol:
  `docs/fused_display_protocol.md` in the Fused OS repository.
- Updates are installed only if their SHA-256 matches the release manifest. Uploads from a computer only work while you
  allow them on the panel.
- Wi-Fi passwords and printer keys stay on the panel (ESP32 NVS).

## Troubleshooting

| Problem | What to do |
| --- | --- |
| Bambu printer shows "Check access code" | Turn on LAN Only and Developer Mode; type the access code again. |
| Fused OS pairing: "No printer is showing this code" | On the printer press *Show access code* again; codes last 10 minutes and work once. |
| Fused OS printer not found | Same Wi-Fi? Some routers block mDNS: type the printer's IP in the optional field once. |
| "Removed - pair again" | The display was removed on the printer. Tap the card and pair with a new code. |
| SD card not found (Waveshare) | Format FAT32. The SD wiring on this board is not yet confirmed: try another free GPIO for `PIN_SD_CS`. |
| Update check fails | Gear > Updates shows the reason. A new repository needs its first release (`git tag v... && git push --tags`). |

## Credits and licences

- [LVGL](https://lvgl.io) (MIT), [GFX Library for Arduino](https://github.com/moononournation/Arduino_GFX) (BSD),
  [ArduinoJson](https://arduinojson.org) (MIT), [PubSubClient](https://github.com/knolleary/pubsubclient) (MIT),
  [WiFiManager](https://github.com/tzapu/WiFiManager) (MIT), TAMC_GT911 (MIT), DejaVu Sans Mono font.
- Bambu Lab MQTT messages follow community documentation (OpenBambuAPI, ha-bambulab).
- The Klipper screen is inspired by KlipperScreen and HelixScreen. No code from either is used; both are GPL.
- Bambu Lab, Klipper, Happy Hare, AFC and other product names belong to their owners.

Changes in every version: [CHANGELOG.md](CHANGELOG.md).
