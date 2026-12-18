# Contributing to triklet

Thank you for helping. This file covers how to build and test the firmware, the rules the code keeps,
and what a pull request needs. How to install and use triklet is on [triklet.org](https://triklet.org).

## Before you start

For a bug, open an issue with the bug report form; it asks for the hardware and versions a fix needs.
For a feature or a larger change, open an issue first and describe what you want to do. A change
that reshapes a module is easier to agree on before it is written.

## Building and testing

You need Python 3, Node.js for the two page suites, and [PlatformIO](https://platformio.org) at the
version CI uses:

```bash
pip install -c scripts/pio-constraints.txt platformio   # a newer PlatformIO is refused by the platform
```

The first build of an ESP32 env downloads the toolchain and takes a while. The first target build also
downloads the pinned ExpressLRS hardware files into `.cache/` and checks their digests; run
`python scripts/fetch_elrs.py` once before working offline.

```bash
pio test -e native                      # every pure and core module's suite
pio test -e native_bench                # the maintenance suite with the bench verbs
pio run  -e host_fclink -e host_fcsitl  # the PC tools
pio run  -e core2_esp32 -e core2_c3     # the modules the ExpressLRS receiver builds
python -m unittest discover -s scripts -p "test_*.py"
python -m unittest discover -s targetgen -p "test_*.py"
node --test web-flasher/test/test_flasher.mjs
node --test web/test/test_overlap.mjs
python scripts/gen_target.py --check    # generated targets match targets/*.json
python scripts/gen_web.py --check       # include/generated/web_assets.h matches web/
python scripts/check_identity.py        # no branch on board or target identity
python scripts/check_boundaries.py      # the module boundaries hold
python scripts/check_format.py          # C and C++ match .clang-format (clang-format 19.1.7)
python scripts/check_setup_callers.py   # only the three authorities request Setup
```

CI runs all of these on every pull request, and builds every image the target generator produces
from the pinned ExpressLRS release. For a quick image of your own, `pio run -e superd` builds the
SuperD's development env. Run the native suites and the checks before you push; they take about two
minutes.

On Windows, keep the checkout on a short path (`C:/triklet`, say): the ESP32 builds hit the path
length limit under a deep one.

### The envs

| env | board |
| --- | --- |
| `superd`, `rr2` | BETAFPV SuperD 2.4 and BAYCKRC RR2 development images; released images come from `targetgen/` |
| `c3_supermini_boot`, `s3_supermini`, `s3_zero` | ESP32-C3 Super Mini, ESP32-S3 Super Mini and ESP32-S3-Zero, with their BOOT button as the Setup input |
| `c3_supermini` | the C3 Super Mini with no local Setup input, an unsupported development configuration |
| `superd_bringup`, `rr2_bringup`, `c3_supermini_bench`, `s3_supermini_bench`, `s3_zero_bench` | the same boards with the bench maintenance verbs |
| `native`, `native_bench` | the native test suites |
| `host_fclink`, `host_fcsitl` | the FC link on a PC, against an FC's USB port or a SITL build |
| `core2_esp32`, `core2_c3` | the modules the ExpressLRS receiver builds, on its Arduino core 2 toolchain |

### Generated files

After you edit `targets/<name>.json`, run `python scripts/gen_target.py` and commit
`targets/provenance/<name>.json`, and `include/generated/target.h` if you added or removed a target.
The per-target headers it also writes are build output. After you edit anything under `web/`, run
`python scripts/gen_web.py` and commit `include/generated/web_assets.h`. Commit the regenerated files
with the change that caused them. CI fails a pull request whose generated files are stale.

## The rules the code keeps

CI enforces the first six.

- **The logic is native.** The modules the `native` env compiles (`Msp`, `FcLink`, `Osd`, `Controls`,
  `Camera`, the camera protocol layers, the rest that `scripts/check_boundaries.py` lists, and the
  core modules under `app/`) include no platform or transport header. Platform code lives in its own modules and reaches the core through
  its interfaces.
- **Hardware is data, not code.** Everything a board differs by is in its file under `targets/`, which
  is compiled into the generated target header. No `#ifdef` on a target, board or MCU name, no compare
  on an identity value, and no GPIO number in `lib/`, `platform/`, `app/` or `src/`.
- **The FC side does not know the camera.** Nothing on the flight controller side names a camera
  protocol; it sees only the generic camera actions and state.
- **The bridge writes only the OSD to the FC.** It sends two MSP writes, the OSD text, and never an
  arming command, an RC override or a reboot. A change that needs another write is a design
  discussion, not a pull request. The SITL harness under `host/` is the one exception: it drives
  the simulated FC's sticks.
- **Cross-task sharing goes through `lib/Rtos`.** Critical sections, semaphores, queues, task
  notifications, `volatile`, atomics, `std::mutex` and `std::thread` appear only there; every other
  module shares state across tasks through its types.
- **Three ways into Setup.** `requestSetupEntry()` is called from one site per authority: the local
  button, the transmitter gesture (a stick pattern while disarmed) and the host command (a
  maintenance-protocol request over the bridge's serial port). A new way in edits the list in
  `scripts/check_setup_callers.py` in the same change.
- **One pass, in one order.** `bridgePass(now, host)` in `app/BridgePass` runs each stage in a fixed order. State
  belongs to the module that produces it and is published as an event; the steps after it read it.
- **Stored records are versioned.** Each carries a magic and a schema number. A change to a layout
  bumps the schema and says what a record of the older one loads as.

### Tests

Every pure and core module is covered by the native suites under `test/`, and a change to one lands
with its tests in the same pull request. Tests are named as sentences that say what holds
(`a_reply_completes_only_at_its_checksum`). The test doubles are under `test/support/`.

The stages under `app/` keep their state at file scope and have no reset, so their suites
(`test_BridgePass`, `test_CameraStack`, `test_ControlsStage`, `test_SetupStage` and the others named
after a stage) run their cases in `main()`'s order as one bridge's history. A new case goes where that
history reaches the state it needs; a case that needs a fresh bridge goes in a suite of its own.

### Seams

A core module that needs something only a host can give declares it and leaves the definition to
whoever links the module. Two kinds are used:

- **A free function declared in a header and defined at link time**, where an image has one
  implementation: the device's in `platform/` or `src/`, the native suites' in `test/support/` or in
  the suite.
- **A virtual interface**, where one image holds several implementations or picks one at run time:
  `CameraDriver`, `BleSession`, `ControlInput`, `ArmedAuthority`, `MspOutOfFrameSink`.

| Declared in | What | Device definition | Native definition |
| --- | --- | --- | --- |
| `lib/Msp/MspPort.h` | the FC's UART | `platform/Serial/FcSerial.cpp` | `test/support/fakefc/` |
| `lib/Config/BlobStore.h`, `KeyStore.h` | stored records, the BLE bonds | `platform/Store/`, `platform/Ble/BleKeyStore.cpp` | `test/support/stores/` |
| `lib/Update/Updater.h` | writing an update | `platform/Ota/` | `test_update` |
| `lib/Camera/PairPersist.h` | saving a pairing | `src/configService.cpp` | `test/support/persist/` |
| `lib/Setup/SetupApply.h`, `SetupSubstate.h` | what a Setup request starts, who holds the session | `app/SetupStage/` | `test_setupapply` |
| `app/CameraStack/CameraRadio.h` | the camera radio | `platform/Ble/BleCameraRadio.cpp` | `test/support/cameraradio/` |
| `app/BridgePass/BridgePass.h` | the host's steps in the pass | `src/loop.cpp` | `test_BridgePass` |
| `platform/WifiPage/WifiPageRoutes.h` | the Setup page's routes | `src/setupRoutes.cpp` | none |

A suite that links a module links a definition of each of its seams; the native env's `lib_deps` in
`platformio.ini` lists the support libraries that provide them.

### Style

- Format C and C++ with the repository's `.clang-format`, using clang-format 19.1.7:
  `python scripts/check_format.py --fix` formats every file CI checks.
- Constants are `kConstant`, members `trailing_`, globals `gName`, enumerations `enum class`.
- Functions with no state are free functions named for their module (`osdCompose`, `dumlParse`), or a
  namespace where several belong together. Some older modules group them as a class of static
  members; new code does not add more.
- Comments say what the code does and why. A comment does not tell the history of the change; that
  belongs in the commit message.
- Keep comments short. Where the code is clear, it needs none.

### Building triklet into another firmware

The modules also build into a host firmware that owns the board, as the
[ExpressLRS fork](https://github.com/triklet/triklet-elrs) does: it pins this repository at a release tag,
takes `lib/` and `app/` and the platform modules it uses, and defines the seams above that its platform
modules do not. The `core2_esp32` and `core2_c3` envs build that set of modules in CI. Nothing is a stable
API across releases; a host follows the changes when it moves its pin.

## Translations

The Setup page's text is in `web/lang/`: `en.json` is the reference, and every other language holds
exactly its keys, with the same placeholders. To add a language, copy `en.json` to
`web/lang/<code>.json`, translate the values, run `python scripts/gen_web.py`, and commit both.
`gen_web.py --check` names any key that is missing or whose placeholders differ. A correction to an
existing translation is welcome from a native speaker; say in the pull request which language you
read it as.

## Commits and pull requests

- One change per pull request. A fix and an unrelated cleanup are two pull requests.
- Commit subjects are short and imperative: `Drop the OSD write when the FC is not identified`, not
  `Fixed OSD bug`. The body says why, when the subject does not.
- The pull request says what changed, why, and how you tested it. For anything that runs on a board,
  name the hardware: the receiver, the flight controller and its firmware version, and the camera and
  its firmware. Say what you could not test.
- Keep your branch current by rebasing on `main`. Once review has started, add commits instead of
  rewriting the ones already reviewed.

## Licence

triklet is licensed under GPL-3.0-or-later. By opening a pull request you agree that your
contribution is licensed under it too. The triklet name and logo are covered separately; see
[`BRANDING.md`](BRANDING.md).
