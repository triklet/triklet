# The installation page (web flasher)

The installation page. It installs triklet on an ExpressLRS receiver, or updates a running triklet bridge,
through the flight controller's serial passthrough, from desktop Chrome or Edge.

A board that never ran ExpressLRS, such as the ESP32-C3 Super Mini, has no serial-update stub to write
through, so its first install is over its own USB port; every update after that goes through the flight
controller like any other.

## Run it

```bash
# the images: built by the target generator, as every product image is
python targetgen/targetgen.py --workspace C:/cbweb fetch
python targetgen/targetgen.py --workspace C:/cbweb generate
python targetgen/targetgen.py --workspace C:/cbweb build betafpv.rx_2400.superd bayckrc.rx_2400.rr2

# build writes manifest.json beside images/; for images built before, write it alone
python targetgen/targetgen.py --workspace C:/cbweb manifest

# the page, on http://localhost:8414/, with those images and their SHA-256s
python web-flasher/serve.py --workspace C:/cbweb
```

Web Serial needs a secure context, and `localhost` is one. Without `--workspace` there is no image list and
nothing to flash: the page writes only an image the list names, never a file from disk. Everything is static: the page, `vendor/`, and the workspace's `manifest.json` and
`images/`; `serve.py` only puts them under one origin. esptool-js 0.6.0 (Apache-2.0) is vendored unmodified in
`vendor/esptool-js-0.6.0/` with its licence and SHA-256, so the page fetches nothing from the internet.

## What it does, and what it never does

1. **Connect.** MSP_FC_VARIANT, _VERSION and _BOARD_INFO, then the CLI's `serial`. If MSP is silent, one device ping and
   one `GET_INFO` find a passthrough an earlier attempt left open (the ExpressLRS Configurator detects the
   same from a missing CLI prompt); the page says so and asks for a power cycle. Unlike the Configurator it
   never flashes through that passthrough: only the FC's echo proves which UART it forwards to.
2. **Choose, on one panel:** the UART, the manufacturer and the board, then Flash, as the
   Betaflight Configurator's flasher does.
   - The UART list holds the FC's UARTs; the first usable one is the default. Choosing a UART with any
     function, or an MSP rate other than 115200, shows what is wrong and how to put it right (Cancel, the
     Configurator's Ports tab, Save and Reboot, Connect again), and Flash stays off.
     `FlightController.passthrough` refuses it again: it opens only a port the map it read shows as ready. On
     INAV a port with a function is already open and is forwarded at its own rate, not the 420000 asked for;
     Serial RX is usually the aircraft's receiver.
   - The boards are the image list's products, with the manufacturer from the vendored `targets.json`. The
     board's image is fetched and its SHA-256 checked as soon as it is chosen, once per list (boards that
     share an image reuse it), so a bad image stops before passthrough. Its chip and target marker are
     read from its bytes.
3. **Flash: passthrough, once, at 420000.** The FC's echo must name the port asked for and the rate;
   otherwise nothing is sent on. Numeric port first, the name only if the firmware refuses the number.
4. **Identify by protocol.** A CRSF device ping (ExpressLRS answers with its device name and version, which
   must be 3.1.0 or newer), then `GET_INFO` after the ROM training burst (a triklet bridge answers with its
   image's name, cut to 14 bytes). Silence identifies nothing, and nothing is written.
5. **Check the device against the choice.** Only the user chooses the board: the device names none (a
   receiver reports only its 16-byte device name, which several boards may share, and its product name is in
   flash the update path cannot read; a bridge reports only its image). For ExpressLRS the chosen board's
   device name must be the one the receiver reported; for a bridge, the board's image name must begin with
   what `GET_INFO` carried. A match writes at once. A mismatch stops with what the device is and what was
   chosen, "Write anyway" and Cancel; nothing is written yet, but on INAV the FC is forwarding and needs a power cycle after Cancel.
6. **Write.** The trigger, repeated until the stub names a target (no blind flash). esptool-js syncs with the
   stub already running, checks the chip against the image's, writes compressed in 2 KB blocks, and checks
   the MD5 of what landed.
7. **Verify, in the same session.** The stub is told to run the new image (esptool's `RUN_USER_CODE`), and
   through the passthrough still open `GET_INFO` must name the written image within 15 s. If it does not, the
   fallback: power-cycle and press Verify, which reuses the granted USB port and the same UART.

### The paths

The page opens on how to install, each path named by how the bytes reach the board, as the ExpressLRS
Configurator's flashing methods are (`binary_flash.py`):

- **Betaflight / INAV passthrough**, everything above: the app only, through the FC's passthrough, as
  ExpressLRS's `bf` method. It updates every board, the Super Mini included, which sits under Generic as
  ExpressLRS's own generic targets do.
- **Direct USB** (ESP32-C3 Super Mini only), below: every part, over the board's own USB port, as ExpressLRS's `uart` method
  writes them.
- **UART** (a flash dongle): ExpressLRS's `uart` method itself. The user wires a USB-UART adapter to the board's
  pads and holds its boot button while plugging the adapter in (a receiver's pads carry no reset lines, so the
  reset esptool sends does nothing); the page writes every part as Direct USB does, at 460800 after the stub
  is up, the Configurator's rate. Any board, chosen by manufacturer.
- **Wi-Fi**: the app alone, as ExpressLRS's `wifi` method sends. A page cannot post to the device's address
  as the Configurator does, so it saves the app, SHA-256 checked, named by the board
  (`triklet-<board>.bin`), for the device's own update page: an ExpressLRS receiver's, which finds its own
  target name in the image and installs it with no prompt, warning only for other hardware
  (`[ELRS] src/lib/WIFI/devWIFI.cpp`), or Setup's Upload firmware. It needs no Web Serial, so it works in any browser.

The three paths off the flight controller share one flow (`PATHS` in `app.js`): the board's parts are fetched
and checked when it is chosen, and kept for a retry or another path; `flash.installParts` writes them for Direct USB and UART.

### Direct USB, the first install

**Direct USB** is for the boards the image list marks `first_install: usb` (targetgen marks every image
with no ExpressLRS hardware name so), listed by name: on this path the manufacturer says nothing. The user
chooses the board, as on the other path; the page fetches every part the list names (`parts`: bootloader, partition
table, `boot_app0`, app), checks each SHA-256 and that they are laid out without overlap, and reads the chip
from the app. The user holds BOOT while plugging the board in (an erased Super Mini's port is not listed otherwise),
and Install asks for its own USB port; esptool-js resets it into the ROM, uploads its own stub, refuses a chip
other than the image's, writes each part at its offset and checks each MD5. On this path the page then restarts a C3
through its RTC watchdog, as esptool's `--after watchdog-reset` does: the RTS reset over USB keeps the boot mode the
board powered up in, so a board plugged in with BOOT held would go back to download mode.
Other chips, and the UART path, are reset by EN. Nothing goes through a flight controller and nothing is asked
of the board afterwards: an image may have no USB console (the Super Mini's has none), so the checksums are the
verification, and the first update through the flight controller identifies it by `GET_INFO` as usual.

The page **never changes the flight controller**: it sends three MSP reads and the CLI lines `#`, `serial`,
`serialpassthrough <port> <rate>` and `exit` (only on Cancel, before passthrough). `protocol.cliAllowed()`
refuses everything else, and the suite runs a whole session against a fake FC and checks every byte sent.
Every step that stops says what it saw and what the user does next.

The page shows boards, never an image's name: a bridge is named by the boards its image serves. The log, folded
under the steps, keeps the image names, hashes and bytes; Copy to clipboard copies it, headed by the time and the
browser, for an issue. The look is the website's: its tokens, type, logo and buttons, dark by default with the
same theme switch.

## Tested on

- **Betaflight / INAV passthrough:** not yet run on hardware.
- **Direct USB:** an erased ESP32-C3 Super Mini, and one already running triklet.
- **UART:** a BETAFPV SuperD on a CP210x adapter.
- **Wi-Fi:** not yet run on hardware.

## Files

| File | What |
| --- | --- |
| `index.html`, `flasher.css`, `js/app.js` | the page and its steps |
| `js/protocol.js` | no I/O: the wire formats (MSP, CLI, CRSF, maintenance), image facts, and the verdicts the page shows: port default, image match, write verdict |
| `js/fc.js` | the flight controller: identity, CLI through the allowlist, verified passthrough |
| `js/device.js` | identifying the device and entering its serial update |
| `js/flash.js` | the write, with esptool-js: through the device's stub behind the FC, or every part through the ROM (Direct USB, UART) |
| `vendor/esptool-js-0.6.0/` | esptool-js's `bundle.js` and `LICENSE`, unmodified; `SOURCE.md` has its origin and hash |
| `js/link.js`, `js/md5.js` | one open Web Serial port; MD5 for the flash check |
| `js/errors.js` | `StepError`: what a step saw, and what the user does next |
| `serve.py` | static localhost server: the page, plus a targetgen workspace's `manifest.json` and `images/` |
| `test/test_flasher.mjs` | `node --test web-flasher/test/test_flasher.mjs` |
