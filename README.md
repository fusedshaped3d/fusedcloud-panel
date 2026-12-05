# Bambu Touch Panel firmware — v0.4 (Panda Touch-style, direct mode)

ESP32-S3 touch panel that connects straight to one Bambu Lab printer over
Wi-Fi (LAN Only + Developer Mode). Five sections in a left navigation rail:
**Home, Prepare, Tools, Machine, Settings**.

![All screens](docs/all-screens.png)

Animations: `docs/anim-fans.gif` (fans spin at their real speed),
`docs/anim-prepare.gif` (heat gauges pulsing while heating),
`docs/anim-home.gif` (preparing spinner, heating chips, status pill).

## v0.6.2: Skip parts (Bambu Handy style)

- **Skip parts** button on the model picture while printing or paused.
- Reads the running job's 3MF from the printer storage: `top_N.png` (top view) and `pick_N.png` (each part filled with a colour encoding its identify_id), plus the part names from slice_info.
- Shows the plate with a numbered badge on every part; tap parts on the picture or in the list (selected = red), then Skip. Parts the printer reports as skipped (`s_obj`) are greyed with a cross.
- Safety: at least one part must keep printing (use Stop for everything); plates with more than 64 parts cannot be skipped; the confirmation says travel moves and multicolour purging / wipe tower still happen.
- Older files without the pictures: choose from the list.
- Note: LVGL's bundled lodepng returns an `lv_draw_buf_t*` from `lodepng_decode32`, not raw pixels.
- Audit: 45 checks (skip opens, Close, select, Skip really skips).

## v0.6.1: numpad, custom colour, Studio-style filament route

- **Numpad** for exact temperatures: tap any temperature on Home (idle or printing) or a target on Prepare › Temperature. Presets, range check against the model's limits (out-of-range values turn red and cannot be set), 0 = off.
- **Step size** for − / + on Prepare › Temperature: 1, 5, 10 or 25 °C.
- **Custom colour** in the slot pop-up: rainbow hue, saturation and brightness sliders with live preview, a hex keypad, and recent colours. Exact hex codes are kept (no rounding through HSV).
- **Filament route diagram** (Bambu Studio device-page style): all slots of every AMS + external, a feed line from each, the active route in the filament colour with moving flow, the toolhead heating; dual-nozzle drawing on H2D/X2D. Used on the load/unload screen (with a Studio-style step checklist) and, compact, under the model picture while printing.
- Audit now 39 checks (numpad set/cancel, colour picker, hex pad).

## v0.6.0: H2S-style filament, slot pop-up with K profiles, AMS dryer

- **Home filament strip (H2S style):** one compact group per AMS unit (AMS, AMS lite, AMS 2 Pro, AMS HT) with a header (model, humidity, a pulsing sun while drying) and its slots, then the external spool. Scrolls sideways when many units are connected.
- **Slot pop-up** (tap any slot): Material, Colour and Flow dynamics (K) tabs; the K tab lists the printer's saved profiles (`extrusion_cali_get`) and selects one for the slot (`extrusion_cali_sel`), with manual K for older firmware (`extrusion_cali_set`, deprecated). Footer: Sync (RFID), Load, Unload, Save.
- **AMS unit pop-up** (tap a group header): humidity, inside temperature, slots; for AMS 2 Pro (65°C) / AMS HT (85°C): drying presets per material, temperature and time steppers, rotate spools, Start / Update / Stop (`ams_filament_drying`; reported as ignored by P1-series firmware).
- `ams_filament_setting` now sends ams_id, slot_id and the global tray_id.
- Fixed: the load animation showed "Feeding" while the nozzle was still heating when nothing was loaded.

## v0.5.1: fan & light shortcuts, filament edit/sync, in-use spool

- **Home shortcuts:** Fans tile (live spinning fan, highest fan %) and Light tile (lamp that glows and breathes when on; tap toggles, long-press opens the panel). The printing screen's fan and light chips use the same animations.
- **Fans & lights panel:** slides up from the bottom; one card per fan this model has (part / aux / chamber) with a spinning fan and Off / 50% / 100%, and one per light (chamber / work) with the lamp and a switch. Tap outside or the arrow to slide it away.
- **Filament tab:** Edit (material + colour for any AMS slot or the external spool, sends `ams_filament_setting`), Sync (re-read the spool's RFID tag, `ams_get_rfid`), Load (animated), Unload. An **Ext** tab for the external spool is always there.
- **Filament in use:** the slot feeding the toolhead shows a spinning spool and a breathing ring (Home strip and Filament tab); while printing, a badge on the model picture shows the slot, material and % left (tap it to open Filament).
- `ams_filament_setting`, `ams_get_rfid` and the generic `tray_info_idx` ids are community-documented: verify with the bench tool.

## v0.5.0: errors, AMS detection, load animation, file grid, history, logs, live demo

- **Error screen:** when a printer pauses or reports HMS codes, a full screen explains the problem in plain words ("Filament ran out", "AMS A slot 1: filament ran out", "Nozzle clog"), says what to do, lists every HMS code with module + severity, and shows a QR code to Bambu's fix guide for that code. Buttons depend on the problem: Resume / Load filament / Cold pull / Stop (with confirmation) / Later. Closes by itself when the printer recovers. Tap the alert badge or the orange banner on Home to reopen it.
- **AMS auto-detection:** AMS, AMS lite, AMS 2 Pro and AMS HT are identified per unit (module name / product name from get_version, the unit's info bits, id ≥ 128 for HT, drying data, A-series fallback). Units are named like Bambu does (A–D, HT1–HT8). A notice + log entry appears when a unit is plugged in or removed. Filament tab shows humidity % and temperature for AMS 2 Pro / HT, dryer limits, and a single big slot for AMS HT.
- **Load / unload animation:** draws the detected AMS model, the PTFE path and this machine's toolhead (open-frame A1/P1P, enclosed P1S/X1, dual-nozzle H2D), and follows the printer live: heating glow on the nozzle, old filament pulled back, new colour fed in with flowing dots and spinning spool/gear, purge blobs, then Done. Loading is allowed while paused (runout).
- **File grid:** model thumbnails (plate_1_small.png fetched in the background over FTPS, cached), print time, weight, plate count and filament colours per file. List view still available.
- **History per printer:** thumbnail, Finished/Failed (with % reached), duration, plate, layers, date, and **Reprint** (opens the file with its plates and AMS mapping).
- **Logs:** Machine › Logs with filters (All / Problems / Prints / AMS & tools) and Clear.
- **Fixed:** a replaced pop-up could leave the new one impossible to close (pointer cleared by the old pop-up's async delete); same pattern fixed on the lock screen. "Bed is cool" reminder no longer fires for prints whose bed never got hot.
- **Live demo:** `web-demo/` builds the real firmware to WebAssembly (wasi-sdk) with simulated printers; `node node_audit.js` runs 30 pop-up/dialog checks through the touch input.

## v0.4.2: AMS option

- Prepare > Files > file detail shows one chip per filament: file colour, material, grams, and the AMS slot that will feed it (A1–D4, HT1, Ext).
- Slots are matched automatically, like Bambu Studio: same material first, then the closest colour, each slot used once. Heaviest filament is matched first.
- Tap a chip to open the slot picker (all AMS units + external spool, remaining %, green tick = match, red warning = different material or empty).
- Red chip border = wrong material, amber = different colour. Empty or unmapped slots block the print and open the picker.
- The Print confirmation lists the mapping and warns about mismatches.
- "Use AMS" off: everything prints from the external spool.
- Sends `ams_mapping` (index = filament id − 1, value ams×4+slot, 254 external, −1 unused) and the newer `ams_mapping2` list. Verify on your firmware with the bench tool before relying on it.
- External spool (`vt_tray`) is now read from the printer report.

## v0.4.1

- Fix: confirmation dialogs (Stop, Print, Delete, ...) freed their action while
  it was running - could start a print with a garbage file path or crash.
  Dialogs and pop-ups now close after the tap has finished.
- `docs/demo.mp4`: 77 s walkthrough recorded from the real UI code with a
  scripted finger and simulated printers (`test/preview/demo.cpp`).

## New in v0.4

- **Up to 4 printers** (like Panda Touch). Tap the printer name in the status
  bar → switcher with live cards (state, progress, temps); every printer keeps
  its own connection, notifications, history, maintenance, dryer and heat soak,
  and alerts from all printers pop up (named) whichever one is on screen.
- **Add / edit printer on the panel**: printers announcing on the LAN are
  listed — tap one, type the access code, Save. Or type IP / serial / code.
  The Wi-Fi portal now only needs Wi-Fi.
- **Files on the printer**: Prepare › Files browses the SD card / USB over
  FTPS (no hub). Folders, .3mf / .gcode, size and date. Opening a 3MF reads only
  its index + images (ranged reads): plate thumbnails, print time, weight,
  filament colours/types/grams, object count; options Use AMS, Bed leveling,
  Flow calibration, Timelapse; Print (confirm) and Delete.
- **Model image of the running job without a hub**: the panel finds the job's
  3MF on the printer storage and shows the right plate preview.
- **Panda-style idle Home**: big *Print a file* button, Preheat, Tools, live
  temp chips, model/nozzle/Wi-Fi/firmware line, last print + print statistics,
  AMS strip with humidity and a light button.
- **Tools grid**: Move, Extruder, **Calibration** (bed leveling, vibration
  compensation, motor noise, micro lidar on X1), **Filament dryer** (heated bed:
  PLA/PETG/ABS-ASA/TPU/PA-PC presets, temperature + time, countdown ring,
  keep-alive, auto-off, stops if a print starts), **Heat soak** (bed heats the
  chamber to a target, alert when ready, timeout), Change filament, Cold pull,
  Swap nozzle, Automations, Macros, Terminal.

Verify on your printers with the bench tool before relying on them:
`calibrate` (option bitmask), `start` with plates/AMS, `discover`.
AMS 2 Pro / AMS HT built-in drying is not included yet — its command still has
to be confirmed on a real unit.

## v0.3

- **Terminal** (Tools › Terminal): monospace log of every command sent and the
  printer's reply (ok / failed + reason), state and stage changes; quick
  buttons (G28, M400, M84, fan, heat off), recall last command, keyboard on demand.
- **Animated fans**: three-blade fans spin at the reported speed (Machine ›
  Fans, Home fan chip).
- **Heating graphics everywhere**: arc gauges with target tick, colour by
  temperature (blue cold → teal → amber → orange hot), breathing glow while
  heating, Heating / At temp / Cooling labels (Prepare, Extruder, Home chips),
  flashing heat icon in the status bar.
- **Motion**: page fade, toast slide-in, animated progress bar, pulsing status
  pill while printing, spinner while preparing.
- **Notifications**: bell with unread count, notification center, pop-up cards
  for finished / failed / needs-attention / new HMS / bed cool / layer pause,
  optional buzzer (`PIN_BUZZER` in `board_pins.h`).
- **Job history + statistics**, **print hours** and **maintenance reminders**
  (Machine › History, Care), saved across reboots.
- **Automations** (Tools › Auto): pause at layer N, after print: fans off,
  light off after 10 min, beep, alert when the bed is cool enough to remove the part.
- **Wizards** (Tools › Wizards): change filament, cold pull, nozzle swap —
  step by step, waits for temperatures, locked while printing.
- **Temperature graph** (Machine › Graph, last 10 minutes).
- **Screen lock with PIN** (Settings › Alerts & lock), lock on dim; the lock
  screen still shows print progress.

## Status of this code

| Part | State |
| --- | --- |
| `src/core/` (state, commands, profiles, activity, terminal, FTP/3MF parsing, discovery, printer list, dryer/heat soak) | Unit-tested on PC: 137/137 checks pass |
| `src/net/` FTPS client, 3MF reader, file service | Tested on PC against a fake printer storage server (implicit FTPS, TLS 1.2, session reuse required like vsftpd): 20/20 checks |
| `src/printers.cpp` multi-printer manager | Exercised by the screenshot harness (`test/preview/shots.cpp`) |
| `src/ui/` (all pages, LVGL 9) | Built and rendered on PC with real LVGL 9.2 — screenshots in `docs/screens/` |
| `src/fonts/font_mono_15.c` | DejaVu Sans Mono 15 px (free licence), generated with lv_font_conv |
| ESP32-only: `display_touch.cpp`, `printer_link.cpp`, `settings.cpp`, `platform_esp32.cpp`, `thumbnail_fetch.cpp`, `discovery_esp32.cpp`, `net/tls_mbedtls.cpp`, `net/file_service_esp32.cpp`, `net/inflate_esp32.cpp`, `main.cpp` | Written, **not yet compiled for ESP32** — first compile happens on your PC |

## Pages and logic

**Status bar (always):** printer name, state pill (Printing / Paused /
Preparing / Finished / Failed / Idle / Offline), red alert badge when the
printer reports HMS or error codes (tap → Machine › Health), model, clock,
Wi-Fi strength colour.

**Home** picks one of three views automatically:
- *Offline* — says why (no Wi-Fi, wrong access code / Developer Mode off,
  printer unreachable) and what to do.
- *Idle* — "Ready to print", live temperatures, nozzle size/type, last print
  result, quick tiles (Preheat PLA, Filament & files, Move axes, Light) and the
  AMS strip with the loaded slot marked.
- *Job* — model image, progress bar, %, layer x/y, time left and "done at"
  clock time, temperatures, speed (tap to cycle) and light chips.
  - Preparing: shows the current step (heating nozzle, bed leveling, ...).
  - Paused: Resume turns green; if the printer paused for a reason (filament
    ran out, nozzle clog, front cover, ...) an amber banner explains what to do.
  - Finished / Failed: stays on screen with **Done** until you acknowledge it;
    Failed shows the error and a **Details** button.
  - Stop always asks for confirmation.

**Prepare** — Temperature (nozzle, bed, chamber on X1E/H2 with − / + and long-
press repeat; PLA/PETG/ABS/TPU presets; cool down) · Filament (AMS slots,
select → Load at the right temperature for that material, Unload; locked while
printing) · Files (needs the hub, Phase 3).

**Tools** — (also Terminal, Wizards, Auto — see above) Move (XY pad, Z, 1/10/50 mm steps, Z capped at 10 mm per tap,
home with confirmation, motors off; whole page locked while printing; A1 labels
"Y moves the bed") · Extruder (cold-extrusion guard: unlocks at 170 °C, one-tap
heat 220/250 °C) · Macros (home, bed down, motors off, preheats, cool down,
fans off/100 %, light; motion macros locked while printing) · Console (G-code
with on-screen keyboard and history; asks first if a print is running) — now the Terminal.

**Machine** — Fans, Speed, Graph, History, Care, Info, Health. Fans & lights (only the fans/lights your model has) · Speed
(4 modes with %, active one outlined) · Info (model, serial, IP, nozzle,
firmware versions) · Health (error code + HMS list).

**Settings** — Display (brightness, dim timer, time zone) · Connection
(printer/panel/hub info, reopen setup portal) · System (version, uptime,
memory, restart, factory reset).

## Model image (thumbnail)

The printer doesn't send a preview over MQTT. The preview lives inside the
.3mf file on the printer (`Metadata/plate_1.png`):
- Today: `python bench.py --printer p1s thumbnail` saves it on your PC — proves it works.
- Phase 3: the hub extracts it and serves `<hub>/api/printers/<serial>/thumbnail.png`;
  the panel downloads and shows it automatically. Without a hub, Home shows a placeholder.

## Hardware

- Sunton **ESP32-8048S043C** (4.3", 800×480, capacitive) — default
- Sunton **ESP32-8048S070C** (7") — `pio run -e sunton_7in`

Other ESP32-S3 RGB boards work by editing `include/board_pins.h`.

## Build and flash

1. Install VS Code + the **PlatformIO** extension.
2. Open this folder, wait for libraries to download.
3. Plug in the board, click **Upload** (or `pio run -t upload`).
4. Serial monitor at 115200 shows logs.

If the first compile shows errors, send me the full output.

## First setup

On first boot join Wi-Fi **BambuPanel-XXXX** from your phone; enter Wi-Fi,
printer name, IP, serial, access code, model (blank = auto for A1/P1/X1) and
optional hub address. Settings › Connection reopens this page.

## Tests on a PC

FTPS + file service (needs OpenSSL dev headers, zlib, Python 3):

```bash
cd test/host
python3 make_fixture.py
python3 fake_ftps_server.py /tmp/fakesd 29990 cert.pem key.pem &   # self-signed cert
g++ -std=c++17 -I<ArduinoJson dir> -I../../src/core -I../../src/net ftps_test.cpp tls_openssl.cpp \
    ../../src/net/ftps_client.cpp ../../src/net/remote_3mf.cpp ../../src/core/ftp_proto.cpp \
    ../../src/core/zip3mf.cpp -lssl -lcrypto -lz -o ftps_test && ./ftps_test 29990
```

Core logic:

```bash
cd test/host
g++ -std=c++17 -I<ArduinoJson single-header dir> -I../../src/core \
    test_core.cpp ../../src/core/*.cpp -o test_core && ./test_core
```

Command payloads and stage codes are community-documented (OpenBambuAPI,
ha-bambulab, Bambu Studio's own jog G-code) — confirm with the bench tool.

### v0.14.0 - Macros, live calibration progress, multi-material, HelixScreen-style tools, SD card, GitHub OTA
- **Macros fixed and upgraded**: descriptions now match lower-case macro names; each macro's parameters are read from the printer's config (`params.BED|default(60)`, `params['TEMP']`, `params.get('SPEED', 300)`) and shown as fields with the defaults filled in; search; favourites (first in the list and on Home); ▶ runs straight away; confirm while printing; macros re-read after a Klipper restart.
- **Live progress for calibrations and macros**: a card with an animation per type (probe grid for bed mesh / probe / screws, moving wave for input shaper and belts, temperature curve for PID, tilting gantry for QGL / Z tilt, X-Y-Z for homing, spinner for Fused self-test, setup, heating and any macro), a progress bar from the printer's own messages (probe points vs mesh size, test frequency per axis, QGL retries, PID samples), elapsed time and the latest message. After 5 s it shrinks into a pill in the top bar (tap to open). Done / failed with a beep; Klipper's idle state tells when it really finished.
- **Multi-material, any unit**: Happy Hare (ERCF v2, TradRack, 3MS, Pico MMU, EMU, Angry Beaver, Night Owl and every unit Happy Hare drives), AFC (BoxTurtle, NightOwl, Happy Turtle Lettuce Feeder, QuattroBox, BTT ViViD - several units at once), klipper-toolchanger (StealthChanger, TapChanger, MadMax), plus SMuFF / BMCU / 3DChameleon / Co Print KCM / Panda feeder by their Klipper objects or macros. The unit is recognised from what Klipper and Fused OS report; Home shows it with the lane in use; the Filament screen shows every lane with colour, material, state, mapped tool and grams left, with Use / Load / Unload / Eject and Check / Home for that backend.
- **HelixScreen-style tools** (written from scratch; HelixScreen is GPL and none of its code is used): temperature graph of every heater for the last 5 minutes, Moonraker power devices with switches, recent prints with one-tap reprint, firmware retraction (length / speed, live), favourite macros on Home.
- **SD card** (optional): event history in `/fusedcloud/events.log`, back up / restore the printer list. Gear > SD card shows size and use. Waveshare SD wiring is untested on hardware (see `PIN_SD_CS` in `include/board_pins.h`).
- **OTA from GitHub releases**: `.github/workflows/release.yml` builds every board on `git tag vX.Y.Z && git push --tags`, publishes `firmware-<board>.bin`, a full image and `latest-<board>.json` (with SHA-256), and a **web installer** on GitHub Pages (`docs/install/index.html`, ESP Web Tools): the first install is one click over USB in Chrome / Edge, no Arduino IDE. After that the panel finds updates by itself (gear > Updates). The repository is set in `platformio.ini` (`[fw] repo`).
- Tests: core 316, UI audit 139.

### v0.13.0 - Start-up animation, sleep mode
- **FusedCloud start-up animation** (2.5 to 5 s): the logo grows in inside a spinning orange ring, then "FusedCloud" and the version fade in with a loading bar, while Wi-Fi connects. It fades out once the home screen is ready.
- **Sleep mode** (gear > Sleep & screen): sleep after 1 / 2 / 5 / 10 min or never; when asleep show the **clock** (big time, date, Wi-Fi, running prints with % and time left, dimmed, moves a little every minute to avoid burn-in), **screen off**, or **clock, then off** after 10 minutes. While printing it can stay on the clock instead of going dark. **Touch anywhere to wake**; the waking touch never presses a button. New alerts wake the screen and keep it on for a minute. "Sleep now" button. With a PIN set, the screen locks when it sleeps.
- Logic in `src/core/sleep_logic.h` (tested), screens in `src/ui/ui_sleep.cpp`. Tests: core 297, UI audit 132.

### v0.12.0 - Pair Fused OS printers by access code (no IP)
- Home > Klipper / Fused OS > **Pair Fused OS printer**: type the code from Fused OS (Connect phone > Display > Show access code). The panel finds the printer over mDNS, pairs, and stores the printer's **permanent ID** and **its own key**. When the printer's IP changes, the panel finds it again by ID and saves the new address. Needs Fused OS 0.18.
- Secure: the code never crosses the network (HMAC + X25519), every request is signed (time, nonce, body hash), a wrong-code counter, and a check that the printer really knows the code. A printer added by IP is upgraded in place when you pair it.
- The panel tells Fused OS its **display ID** (`TP-` + MAC), **MAC**, Wi-Fi name, signal, firmware and board; the printer lists them and can remove the display (the card then shows "Removed - pair again"). The pencil on a paired printer shows printer ID, current address, this display's ID / MAC / Wi-Fi, *Pair again* and *Unpair*.
- If mDNS is blocked on your network, type the printer's IP in the optional field once.
- Code keyboard shows only the letters and numbers a code can contain. A display removed on the printer: tap its card and the pair screen opens straight away. Gear > This panel shows display ID, MAC, IP, Wi-Fi and firmware. The camera follows the printer to its new IP.
- **Only what the printer has**: the Klipper screen's calibrations now check the hardware and macros (probe, bed mesh, QGL / Z tilt, accelerometer, TMC drivers, camera, toolchanger 2+ tools, each Fused macro) and hide the rest.
- Tests: core 285 checks (SHA-256, HMAC and X25519 against RFC vectors and against Fused OS), UI audit 129 checks.

### v0.11.0 - One home screen, on-screen Wi-Fi, OTA updates
- **One home screen** (`src/ui/ui_launcher.cpp`): big cards for **Bambu Lab**, **Klipper / Fused OS** and other brands (coming soon). Tap a brand to see its printers (state, progress, time left, temperatures, edit), tap a printer to open it: Bambu printers open the Bambu screens, Klipper / Fused OS printers open the Klipper screen. "Printing now" chips jump straight to a running print. **The house button at the top left of every printer screen comes back to this list**, so switching Bambu <-> Klipper is two taps.
- **Wi-Fi first**: a new panel starts on the on-screen Wi-Fi setup (scan, tap, type the password; "Skip" or "Set up from phone" still available), then goes to the home screen and the printer editor. The panel no longer blocks on the phone portal at boot.
- **Saved networks**: every network you join is remembered (up to 6). At boot the panel joins the strongest saved one in range, and if Wi-Fi drops for 30 s it tries the other saved networks (workshop <-> office). Forget any of them on Panel > Wi-Fi.
- **OTA updates** (Panel > Updates):
  - Online: set the update address to a JSON manifest `{"version":"0.12.0","url":"https://.../firmware.bin","sha256":"<64 hex>","notes":"..."}`. Check shows the new version; Install downloads it, **checks the SHA-256** and only then switches and restarts. Host the manifest somewhere you control.
  - From a computer on the same Wi-Fi: switch on "Allow update from a computer" (open for 10 minutes), then open `http://<panel-ip>/update` and upload `firmware.bin`, or upload from PlatformIO with `upload_protocol = espota` and `upload_port = <panel-ip>`. Outside that window the panel refuses uploads.
  - `http://<panel-ip>/` shows the panel's version, Wi-Fi and uptime.
- Klipper screen: the printer chip and "All printers" now open the home screen list.
- Tests: core 272 checks, UI audit 122 checks.

### v0.10.0 - Klipper screen (KlipperScreen / HelixScreen style)
- A Klipper or Fused OS printer now gets its **own full-screen UI**. Picking it (printer chip, Farm, or the switcher) opens the Klipper screen; picking a Bambu printer goes back to the Bambu screens. Tap the printer name at the top left to switch any time.
- Top bar: printer switcher, state, FUSED OS / KLIPPER tag, temperatures, **emergency STOP**, clock. Left rail with 9 pages:
  - **Home**: model picture or printer art, progress ring, layer / time left, temps, fan, light, speed, flow, Z offset (babystep), pause / resume / cancel, skip objects, alert banner.
  - **Move**: jog X/Y/Z with 0.1 / 1 / 10 / 50 mm steps, home all / X / Y / Z, QGL or Z tilt when present, motors off, live position; extrude / retract with step, load / unload filament, tool select (T0..Tn with spool colour).
  - **Temp**: every heater (tools, bed, chamber) with - / + / keypad, presets PLA / PETG / ABS / TPU, cooldown.
  - **Files**: folders and G-codes with slicer thumbnails, time and weight; details, print, delete.
  - **Macros**: every gcode_macro with its description (from Klipper's help); tap to run, add parameters with the keyboard.
  - **Console**: full terminal - type any G-code, quick commands, replies and errors from the printer in real time.
  - **Tune**: Fused calibrations (self-test, setup wizard, resonance lab, belts, motor noise, mesh, PA scan, tool offsets, step check) or the standard ones on plain Klipper (QGL, Z tilt, mesh, shaper, screws, PID); **bed-mesh height map** with range, and the latest output.
  - **Fused** (Fused OS only): **AI Guard** on/off, sensitivity, each check pause / tell only / off, plate reference, preflight, camera, false alarm; health score and alerts; **power-loss resume**; maintenance tasks with Done; filament dryer; lights and brightness; **FusedCloud phone pairing QR**.
  - **System**: Klipper / Moonraker / firmware restart, reboot / shut down host, e-stop, **software updates** (check / update all), and panel shortcuts (switch printer, farm, settings).
- Fixes: the job picture could be drawn from freed memory after a print ended (crash); sim help JSON.
- Tests: core 272 checks, UI audit 106 checks.

### v0.9.0 - Klipper, Fused OS and the Waveshare 7" board
- **Klipper printers** (any Klipper + Moonraker machine: Fused OS, Voron, Sovol, Qidi ...) next to Bambu printers, up to 6 printers in total. Add one in the printer editor: "Klipper / Fused OS", IP, port (7125), optional Moonraker API key.
- Same screens for every printer: Home, Farm, Camera, temperatures, fans, light, speed, pause / resume / stop, Prepare > Files (G-code list with slicer thumbnails, print time, weight), start print. Bambu-only features (AMS, AI options) say so instead of failing silently.
- How: the panel polls Moonraker's HTTP API once a second (printer.objects.query) in a background task; the screens' commands are translated to Moonraker calls (`src/core/moonraker.*`, unit tested).
- **Fused OS** is detected from its `_FUSED_*` macros and gets its own centre (Tools > Fused OS): AI Guard state, score and checks; health score and alerts; maintenance due; filament dryer; power-loss resume; Fused calibrations (self-test, setup wizard, resonance lab, belts, motor noise, mesh, PA scan, tool offsets); the printer's macros; skip objects by name. A Guard alert or a Klipper shutdown opens it automatically with the fix (resume, false alarm, firmware restart).
- Plain Klipper gets the standard calibrations the printer actually has (QGL / Z tilt / mesh / shaper / screws / PID).
- Camera for Klipper printers from Moonraker's webcam (Crowsnest MJPEG).
- **Waveshare ESP32-S3-Touch-LCD-7** support: `pio run -e waveshare_7in` (now the default env). CH422G expander for backlight / resets; backlight is on/off only on that board.
- Tests: core 272 checks, UI audit 97 checks.

### v0.8.0
- Farm page (left rail): every printer on one screen with its drawing, state, job, progress, finish time, temperatures, filament in use and alerts; tap to switch.
- Themes: Midnight, Graphite, OLED black, Ocean, Forest + 6 accent colours (Settings > Theme), applied everywhere instantly; animations switch.
- UI/UX: page transitions (fade + slide), press feedback on buttons, cards and tiles; 6-item rail.
- Wi-Fi setup on the panel (Settings > Wi-Fi): scan, signal bars, password keyboard with show/hide, connect status; saved for next boot.
- Maintenance (Machine > Care): cutter, AMS desiccant and carbon filter added; items that don't apply are hidden; How-to steps per model with a wiki QR; Done resets the timer.
- Tests: core 235 checks, UI audit 78 checks.

### v0.7.2
- Camera screen (Home > camera): P1 / A1 printer camera live on the panel (JPEG over TLS port 6000, ~1 fps, decoded and scaled on the ESP32). X1 / H2 / P2S send H.264 the chip can't decode: add an external MJPEG camera (e.g. ESP32-CAM) per printer; any printer can use one. Light toggle, live / fps / last-picture age, tap the picture for full view.
- Machine > Info: model, serial, nozzle, temperature limits, build volume, camera type, features, AMS units; connection status and age of the last update; every firmware module.
- Machine > Health: each alert as a card with module, severity, code, what to do, and a QR code to its Bambu wiki page; print error codes shown as XXXX-XXXX.
- Tests: core 235 checks, UI audit 71 checks.

### v0.7.1
- Realistic AMS view on Prepare > Filament: drawn AMS / AMS 2 Pro / AMS lite / AMS HT bodies with spools (filament ring shrinks with what is left, hub turns while feeding, feeder LED), plus a toolhead tile showing the filament in the extruder now; "Empty" after unload / cut.
- New load / unload scene: the filament travels from the exact slot through the AMS hub / buffer to the toolhead in its own colour; cutter, retract back to the spool, purge blobs into the chute.
- Printer drawings per model (A1 mini, A1, A2L, P1P, P1S, P2S, X1C, X1E, H2S, H2D dual nozzle, H2C tool rack, X2D).
- Step-by-step drying: AMS 2 Pro / HT (check unit is free, unload first, pull ends out for rotation, heat, dry, reload); heated bed (home with nozzle heat on X1/H2, park toolhead + lower bed on CoreXY or raise gantry on A1, place + cover spool, heat, turn-over reminder, cool down).
- Up to 16 AMS units: every unit gets a tab (two rows when needed); Home shows every slot.
- UI audit: 67 checks pass.

### v0.7.0
- New idle Home: drawn printer for each model family, status message, last print card, status strip (temps, AMS units, Wi-Fi, HMS).
- Step-by-step monitors with animations for Home all and Calibration. X1C/X1E/H2-series heat the nozzle to 140 °C before homing; X/Y and Z are ticked off from the printer's home flags.
- Calibration steps follow the model (micro lidar only on X1C/X1E).
- Pop-ups from other printers wait until your open dialog is closed (a short notice shows meanwhile).
- Audit: 57 UI checks pass; core 227 checks pass.

