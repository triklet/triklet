# triklet

Firmware for an ESP32 that sits on a flight controller's UART, holds a BLE link to an action camera,
and lets the pilot drive the camera from RC channels, with the camera's own confirmed state on the OSD.
It runs on its own on repurposed ExpressLRS receiver hardware, or built into an ExpressLRS receiver, and talks
to Betaflight and INAV over MSP.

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
| Board | on its own: BETAFPV SuperD 2.4, BAYCKRC RR2, ESP32-C3 Super Mini, ESP32-S3 Super Mini, ESP32-S3-Zero; built into ExpressLRS: BETAFPV SuperD 2.4, BETAFPV SuperX Nano, GEPRC Gemini Xrossband (GemX) | the ESP32, ESP32-C3 and ESP32-S3 ExpressLRS receivers (see *Hardware*) |

The [compatibility page](https://triklet.org/compatibility/) lists every camera and receiver with its
status.

To report a bug or propose a change, see [`CONTRIBUTING.md`](CONTRIBUTING.md).

## Hardware

triklet runs on an ESP32, ESP32-C3 or ESP32-S3, in two ways:

- **On its own**, as the only firmware on the board: an ExpressLRS receiver repurposed for the camera, or a
  plain development board. The [target generator](targetgen/) builds an image for every ExpressLRS
  receiver it can map from the pinned release; the ESP32-C3 Super Mini, the ESP32-S3 Super Mini and the
  ESP32-S3-Zero are boards of their own, with their BOOT button as the Setup input.
- **Built into ExpressLRS**, on a receiver that keeps its radio link: the
  [ExpressLRS fork](https://github.com/triklet/triklet-elrs) builds triklet into every ESP32, ESP32-C3 and
  ESP32-S3 receiver family of its ExpressLRS release.

Each board is a file under `targets/`, compiled against the pinned ExpressLRS hardware model into a
generated target header. That header is the whole of per-board knowledge: the code has no `#ifdef` on
a board or target name.

## Layout

```
platformio.ini      every env (listed in CONTRIBUTING.md)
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

PlatformIO builds everything; [`CONTRIBUTING.md`](CONTRIBUTING.md) lists the envs, the suites and every
check CI runs.

## Licence

**GPL-3.0-or-later.** The full text is in [`LICENSE`](LICENSE). `platform/SerialRestore/` is ExpressLRS
4.1.0's esptool stub, GPL-2.0-or-later, taken verbatim (see its
[`UPSTREAM.md`](platform/SerialRestore/UPSTREAM.md)). The other components the image, the web flasher and
the build use are listed in [`THIRD_PARTY.md`](THIRD_PARTY.md).

The licence grants no trademark rights in the triklet name and logo; see [`BRANDING.md`](BRANDING.md).
