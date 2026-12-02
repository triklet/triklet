# Building triklet into another firmware

The standalone images are one way to run triklet. The other is to build its modules into a host
firmware that already owns the board, as the ExpressLRS receiver build does. This page says what such a
host takes from this repository and what it must provide. The `core2_esp32` and `core2_c3` envs in
`platformio.ini` build the receiver's set of modules on its toolchain in CI; read them beside this page.

## Pinning

Take the repository at a release tag, as a git submodule or a copy, and move the pin deliberately.
`include/releaseVersion.h` holds the version; the build appends the commit. Nothing below is a stable
API across releases: a host follows the library's changes when it moves its pin.

## The modules

| Directory | What it is | How a host takes it |
| --- | --- | --- |
| `lib/` | the pure modules: protocols, the camera drivers, configuration, the OSD | `lib_extra_dirs` |
| `app/` | the core modules: the stages and the one pass | `lib_extra_dirs` |
| `platform/Ble`, `Store`, `WifiPage`, `Identity` | the platform modules a host usually keeps | one `symlink://` `lib_deps` entry each |

Do not put `platform/` itself on the library path. A host takes only the platform modules it uses, and
on a case-insensitive file system triklet's `Ota.h` would shadow a host's `OTA.h`.

The host also links `h2zero/NimBLE-Arduino @ 2.5.1`, and AsyncTCP and ESPAsyncWebServer at the versions
in `platformio.ini`'s `[web_stack]` if it serves the Setup page.

## Toolchain and flags

The modules build on Arduino core 3 (ESP-IDF 5.5) for the standalone images and on Arduino core 2.0.17
(ESP-IDF 4.4.7) for the receiver. Each manifest adds `-std=gnu++2a` for frameworks that default to an
older standard. A host also sets:

- `-D CB_CAMERA=1`, which compiles the camera function in;
- `-fno-exceptions`; nothing in the modules throws or catches;
- `-D CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2`, one connection per camera client;
- `-D MYNEWT_VAL_BLE_ATT_SVR_MAX_PREP_ENTRIES=0`; the bridge is a central and serves no GATT writes;
- `-D CONFIG_ASYNC_TCP_STACK_SIZE=6144` if it serves the Setup page.

## The binding

A standalone image gets its per-board constants from its generated target header. A host gives the
ones the modules read in a `BleBinding.h` on its include path, as `test/core2/BleBinding.h` does:

- `CB_BLE_SLEEP_AT_INIT`, 0 or 1: whether the BLE controller may sleep from start (`platform/Ble`);
- the radio's transmit levels for RUN and for Setup, as `esp_power_level_t` names, which the host
  passes to `cameraStackRadioBegin()`. Name the level, not a number: the same dBm is a different value
  on each chip.

## What the host provides

Each module declares what it needs from its host, and the host links one definition of each (see
*Seams* in `CONTRIBUTING.md`). The platform modules above define some of them: `platform/Store` the
record store, `platform/Ble` the bond store and the camera radio. The host defines the rest:

- the FC's UART, `lib/Msp/MspPort.h`;
- saving a pairing, `lib/Camera/PairPersist.h`;
- writing a firmware update, `lib/Update/Updater.h`, if it takes updates through the Setup page;
- its three steps inside the pass, `app/BridgePass/BridgePass.h`: `bridgeHostAfterControls()`,
  `bridgeHostBeforeOsd()` and `bridgeHostServe()`;
- the Setup page's routes, `platform/WifiPage/WifiPageRoutes.h`, if it serves the page.

The host begins each stage, then calls `bridgePass(now, host)` once per loop pass from one task. The
stages are not thread-safe; the only state that crosses tasks is the Setup page's, which
`app/SetupStage` hands between the web server's task and the loop through its own locks.

## The Setup page

`python scripts/gen_web.py --product receiver --langs en --licence <text> --out <header>` writes the
receiver's cut of the page, with the licence text of the image it is built into. Regions marked
`@only receiver` in `web/` are the receiver's alone. A host regenerates the header when it moves its
pin and commits it.
