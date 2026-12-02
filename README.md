# triklet

Firmware for an ESP32 that sits on a flight controller's UART, holds a BLE link to an action camera,
and lets the pilot drive the camera from RC channels, with the camera's own confirmed state on the OSD.
It runs on repurposed ExpressLRS receiver hardware and talks to Betaflight and INAV over MSP.

The tree carries drivers for the GoPro, the DJI Osmo Nano and the DJI Osmo Action 6. Setup is a web page
the bridge serves from its own Wi-Fi access point.

## Using triklet

**[triklet.org](https://triklet.org)** covers installing and using triklet:
[Install](https://triklet.org/install/) for wiring, flight controller setup, flashing and the first
Setup, and the [Manual](https://triklet.org/manual/) for the status light, the OSD, pairing cameras,
assigning the controls and troubleshooting. Each [release](../../releases) carries an image for every
receiver the target generator can build; only the boards under *Tested* have been run on hardware.

| | Tested | Expected to work |
| --- | --- | --- |
| Flight controller firmware | INAV 8.0.1, Betaflight 2025.12.5 | INAV 8.0.0 and later, Betaflight 2025.12.5 and later |
| Camera | GoPro HERO12 Black, HERO11 Black, HERO11 Black Mini, MISSION 1 Pro; DJI Osmo Nano, Osmo Action 6 | the other GoPro models on the [Open GoPro](https://gopro.github.io/OpenGoPro/) list: HERO13 Black, HERO10 Black, HERO9 Black, MAX 2, LIT HERO, MISSION 1 |
| Board | BETAFPV SuperD 2.4, BAYCKRC RR2, ESP32-C3 Super Mini with its BOOT button as the Setup input | the ExpressLRS receivers the target generator builds for |

The [compatibility page](https://triklet.org/compatibility/) lists every camera and receiver with its
status.

To report a bug or propose a change, see [`CONTRIBUTING.md`](CONTRIBUTING.md).

## Targets

| env | board |
| --- | --- |
| `superd` | BETAFPV SuperD 2.4 (ESP32-PICO-D4); released images are built by `targetgen/` |
| `rr2` | BAYCKRC RR2 |
| `c3_supermini` | ESP32-C3 Super Mini, an unsupported development configuration (no local Setup input) |
| `c3_supermini_boot` | the same Super Mini with its BOOT button as the local Setup input |
| `superd_bringup`, `rr2_bringup`, `c3_supermini_bench` | bench images: the same boards with the bench maintenance verbs |
| `native`, `native_bench` | the native test suites |
| `host_fclink`, `host_fcsitl` | the FC link on a PC, against an FC's USB port or a SITL build |
| `core2_esp32`, `core2_c3` | the modules the ExpressLRS receiver builds, on its Arduino core 2 toolchain |

Each board is a file under `targets/`, compiled against the pinned ExpressLRS hardware model into a
generated target header. That header is the whole of per-board knowledge: the code has no `#ifdef` on
a board or target name.

## Layout

```
platformio.ini      every env above
src/                the composition: main.cpp, the host's side of the pass, and the services it runs
lib/                the pure modules, tested under the native env, and Rtos
  Msp/ FcLink/      MSP v2 framing and transactions; FC identification, polling and OSD writes
  Controls/         RC channels to control events, and the routing gate
  Camera/           the camera seam every driver implements, and the camera-confirmed truth
  GoPro/ OsmoNano/  the camera drivers and their protocol byte layers
  Dji/ Rsdk/        what DJI cameras share on the air; the Osmo Action 6's R-SDK protocol
  Osd/ Diag/        the OSD texts and writer; the condition set the page and the OSD report
  Setup/ Config/    Setup entry, the page's snapshot and requests; the configuration document
  Maintenance/      the bench maintenance protocol and the ExpressLRS restore trigger
  Update/ Led/      the update's rules; the indicator patterns
  Rtos/ WireBurst/  the queue and task services; the UART burst gate
platform/           the platform modules
  Ble/ Wifi/ Ota/ Store/ Board/ Serial/   the radio, the Setup server, flash and the pins
  WifiPage/         the Setup page's assets, requests and status stream, on any server
  Identity/         the bridge's own address, applied before any radio starts
  SerialRestore/    ExpressLRS's esptool slave, vendored verbatim (see its UPSTREAM.md)
app/                the core modules that compose lib/ and platform/, tested under the native env
  BridgePass/       the order of one pass over the stages, and the host's three steps in it
  CameraStack/      the camera objects and their pass, over the radio seam Ble implements
  ControlsStage/    the controls' pass: the set, the route to the camera and the Setup monitor
  FcStage/          the flight controller's pass and the OSD, over the link its host builds
  SetupStage/       the Setup session and its page's document, over the camera stack
include/generated/  target.h and web_assets.h, committed and checked against their sources
targets/            one JSON file per board, its partition table, and the pinned upstream model
targetgen/          generates target files for every receiver in an ExpressLRS release
scripts/            the build's own scripts: target and web-asset generation, version stamping
web/                the Setup page
web-flasher/        the browser flasher
host/               the FC link built for a PC (host_fclink), and against a SITL flight controller
                    you build and start yourself (host_fcsitl)
test/               one native suite per module, and the test doubles under test/support/
assets/             the triklet logo
```

The core modules compile under the `native` env, which cannot see an Arduino header, so transport
detail leaking into the core stops the build.

## Building

PlatformIO builds everything.

```bash
pio test -e native                      # every pure and core module's suite
pio test -e native_bench                # the maintenance suite with the bench verbs
pio run  -e superd                      # a development image; releases come from targetgen/
python scripts/gen_target.py            # regenerate the targets after editing targets/*.json
python scripts/gen_target.py --check    # fails if a generated target is stale
python scripts/gen_web.py --check       # fails if web_assets.h does not match web/
python -m unittest discover -s scripts -p "test_*.py"
```

[`CONTRIBUTING.md`](CONTRIBUTING.md) lists every check CI runs.

To build triklet's modules into another firmware, as the ExpressLRS receiver does, see
[`INTEGRATING.md`](INTEGRATING.md).

## Departures from ExpressLRS

ExpressLRS 4.1.0 is the reference for architecture; borrowed patterns are cited by tag, file and line
where they are used.

**The loop is one pass, not a device table.** ExpressLRS schedules its devices by deadline and event;
here `bridgePass(now, host)` in `app/BridgePass` runs each stage in a fixed order, and a step reads
what the steps before it produced in the same pass.

**The code style is ours, not upstream's.** `kConstant`, `trailing_`, `enum class` throughout, and tests
named as sentences; upstream runs `UPPER_CASE`, `_member`, plain enums and GIVEN/WHEN/THEN.

## Licence

**GPL-3.0-or-later.** The full text is in [`LICENSE`](LICENSE).

The version is not arbitrary. `platform/SerialRestore/` is verbatim ExpressLRS 4.1.0 source — Espressif's and
Cesanta's esptool stub, GPL-2.0-or-later, with its SPDX headers intact — and ExpressLRS itself publishes
under GPL-3.0, so that is what the combined image resolves to. See
[`platform/SerialRestore/UPSTREAM.md`](platform/SerialRestore/UPSTREAM.md) for what was taken and what was changed.

The third-party components the image, the web flasher and the build use, with their licences, are listed in
[`THIRD_PARTY.md`](THIRD_PARTY.md).

One thing this does not cover: `targets/` is compiled from the `ExpressLRS/targets` repository, which
carries no licence of its own. Declaring a licence here grants nothing over that data.

The triklet name and logo are a separate matter from the code: the logo files are under the same licence,
but the licence grants no trademark rights. See [`BRANDING.md`](BRANDING.md).
