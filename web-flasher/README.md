# The installation page (web flasher)

The installation page. It installs triklet on an ExpressLRS receiver, or updates a running triklet bridge,
through the flight controller's serial passthrough, from desktop Chrome or Edge.

A board that never ran ExpressLRS, such as the ESP32-C3 or ESP32-S3 Super Mini, has no serial-update stub to write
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

# triklet in an ExpressLRS receiver: the families of a release, built on the VM, then published
# as integrated/integrated.json (targetgen/README.md)
python targetgen/targetgen.py --workspace C:/cbweb families
python targetgen/targetgen.py --workspace C:/cbweb integrated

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

### triklet in an ExpressLRS receiver

Step-path chooses what to install first: the bridge, or triklet in an ExpressLRS receiver (the
triklet-elrs fork), where the receiver keeps its link and carries triklet beside it. The second takes the
passthrough, UART and Wi-Fi, ExpressLRS's own methods for a receiver; Direct USB is the bridge's alone. Its
list is `integrated/integrated.json`, which
`targetgen integrated` publishes per ExpressLRS release: each release's family binaries (one per receiver
family and regulatory variant) and its products, each with its layout block and the size and SHA-256 of its
assembly with the release's default options. The flow differs from the bridge's in these steps (ruled
2026-12-01):

- **Connect** wants the receiver's own UART as it is for flying: **Serial RX on**, CRSF. The UART rule is the
  bridge's inverted: only a UART with Serial RX is ready. Its echo says the port was already open, and the FC
  keeps the port's own rate; the page takes that echo when it names the port, and the receiver answering CRSF
  at 420000 proves the rate. INAV older than 9.0.0 is warned of, and allowed.
- **Choose:** the UART, the ExpressLRS version (newest first; a release assembled in a format this page does
  not know is listed and cannot be chosen), the manufacturer, the receiver, and the region where the receiver
  is published in two variants (FCC or LBT, with no default). The family binary and the layout block are
  fetched and checked against their SHA-256 as soon as they are chosen; the binary's chip id must be its
  family's. The page then assembles the product with the release's default options and check discriminator,
  and stops if that image's size and SHA-256 are not the ones the list records: the page writes only what it
  assembles as `targetgen/assemble.py` does. Next opens the options.
- **Options:** the binding phrase (made into the UID as upstream's `generateUID` does), the regulatory domain
  for a family with a sub-GHz band (required: with none, ExpressLRS 4.1.0 runs AU915), the Wi-Fi interval and
  lock on first connection, starting from the release's defaults. The page remembers them in the browser,
  except the binding phrase. The UART baud stays the release's 420000, which the next passthrough needs.
- **Flash** assembles the product with the user's options and a random flash discriminator, as upstream's configurator does, checks the image fits the family's app slot,
  and opens the passthrough. The receiver must report the product's device name; a mismatch offers Write
  anyway.
- **The update stub's target** must be the family's target name, or the product's earlier one, as upstream's
  `reset_to_bootloader` checks it. A mismatch stops in the stub with Write anyway and Cancel.
- **Verify:** the receiver must answer DEVICE_INFO with the product's device name and triklet's mark: the fork
  sends `'T'` and triklet's major, minor and patch in `hardwareVer`, where ExpressLRS sends 0. Stock ExpressLRS
  configured as the product fails it.

**UART and Wi-Fi** take the same receiver chooser and options step as the passthrough, on their own step
(ruled 2026-12-01):

- **Which receivers:** each path lists the products upstream flashes that way. targetgen publishes each
  product's `upload_methods` from the release's `targets.json`: `betaflight` for the passthrough, `uart`,
  `wifi`. Every ESP32 receiver of 4.1.0 lists `uart` and `wifi`; the PWM receivers (ER6, ER8) and the TTGO
  boards do not list `betaflight`, so the passthrough leaves them out.
- **UART** fetches and checks the family's other three parts beside its binary when the receiver is chosen,
  and writes all four where upstream's `upload_esp32_uart` does: the bootloader at 0x1000 on an ESP32 and 0x0
  on a C3 or S3 (the page refuses a list that says otherwise), the partition table at 0x8000, `boot_app0` at
  the table's otadata, and the receiver's image, assembled with the user's options and a fresh
  discriminator, in place of the family binary at the app slot. A receiver with its own USB port is written
  through it the same way. Nothing is erased unless the user ticks **Full chip erase before flashing**,
  upstream's `--erase`: without it the receiver keeps its bind, its model settings and triklet's pairings,
  its stored options give way to the new image's (their discriminator differs), and a `hardware.json` saved
  on its own page still stands in for the layout, as upstream's.
- **Wi-Fi** saves the assembled image as `triklet-elrs-<release>-<receiver>-<region>.bin` for the receiver's
  own update page, which takes it with no prompt when it finds its running target name in it. The fork's
  `/update` is upstream's (`devWIFI.cpp`). The file carries the options, the binding UID among them: the step
  says to keep it as the phrase.
- **What is verified:** on UART, each part's MD5 in flash and the chip; on Wi-Fi, nothing past the save. The
  assembly behind both is the one checked against the list. Neither path asks the receiver anything, so
  neither claims that triklet started: the device-info check is the passthrough's.

### The paths

The page opens on how to install, each path named by how the bytes reach the board, as the ExpressLRS
Configurator's flashing methods are (`binary_flash.py`):

- **Betaflight / INAV passthrough**, everything above: the app only, through the FC's passthrough, as
  ExpressLRS's `bf` method. It updates every board, the Super Mini included, which sits under Generic as
  ExpressLRS's own generic targets do.
- **Direct USB** (the ESP32-C3 and ESP32-S3 Super Mini and the ESP32-S3-Zero), below: every part, over the board's own USB port, as ExpressLRS's `uart` method
  writes them.
- **UART** (a flash dongle): ExpressLRS's `uart` method itself. The user wires a USB-UART adapter to the board's
  pads and holds its boot button while plugging the adapter in (a receiver's pads carry no reset lines, so the
  reset esptool sends does nothing); the page writes every part as Direct USB does, at 460800 after the stub
  is up, the Configurator's rate. Any board, chosen by manufacturer. **Full chip erase before flashing**, off
  by default, erases the whole chip first, as upstream's `--erase`.
- **Wi-Fi**: the app alone, as ExpressLRS's `wifi` method sends. A page cannot post to the device's address
  as the Configurator does, so it saves the app, SHA-256 checked, named by the board
  (`triklet-<board>.bin`), for the device's own update page: an ExpressLRS receiver's, which finds its own
  target name in the image and installs it with no prompt, warning only for other hardware
  (`[ELRS] src/lib/WIFI/devWIFI.cpp`), or Setup's Upload firmware. It needs no Web Serial, so it works in any browser.

The three paths off the flight controller share one flow (`PATHS` in `app.js`; what each product offers on
them is its flow's `path`): the board's parts are fetched and checked when it is chosen, and kept for a retry
or another path; `flash.installParts` writes them for Direct USB and UART.

### Direct USB, the first install

**Direct USB** is for the boards the image list marks `first_install: usb` (targetgen marks every image
with no ExpressLRS hardware name so), listed by name: on this path the manufacturer says nothing. The user
chooses the board, as on the other path; the page fetches every part the list names (`parts`: bootloader, partition
table, `boot_app0`, app), checks each SHA-256 and that they are laid out without overlap, and reads the chip
from the app. The user holds BOOT while plugging the board in (an erased Super Mini's port is not listed otherwise),
and Install asks for its own USB port; esptool-js resets it into the ROM, uploads its own stub, refuses a chip
other than the image's, writes each part at its offset and checks each MD5. On this path the page then restarts a C3 or
an S3 through its RTC watchdog, as esptool's `--after watchdog-reset` does: the RTS reset over USB keeps the boot mode the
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
browser, for an issue. It never holds a hash of a receiver's assembled image, its MD5 lines from esptool-js
included, nor its flash discriminator: that image carries the binding phrase, which a hash would let anyone with
the log guess offline. The look is the website's: its tokens, type, logo and buttons, dark by default with the
same theme switch.

## Tested on

triklet in an ExpressLRS receiver has run only in Chromium: the passthrough against a fake FC (the choice,
the options, the assembly check and the stub mismatch), UART and Wi-Fi against a port that answers nothing
(the lists by method, the four parts at their addresses, the saved file). Owed on hardware: the
already-open echo of a Serial RX UART on Betaflight 4.5.3 / 2025.12.5 and INAV 8.0.1 / 9.0.1 (the strings
`passthroughEcho` reads are INAV's from `cli.c` and not captured), a write and boot on the SuperD and on an
LR1121 receiver, and the receiver answering at 420000 after it; over UART, a C3 receiver from stock
ExpressLRS (four MD5s, it boots triklet, its bind and options as written) and an ESP32 one (the bootloader at
0x1000), each with and without the erase; over Wi-Fi, the file from stock ExpressLRS 4.1.0 and from
triklet-elrs, each taken with no prompt.

The bridge:

- **Betaflight / INAV passthrough:** not yet run on hardware.
- **Direct USB:** an erased ESP32-C3 Super Mini, and one already running triklet.
- **UART:** a BETAFPV SuperD on a CP210x adapter.
- **Wi-Fi:** not yet run on hardware.

## Files

| File | What |
| --- | --- |
| `index.html`, `flasher.css`, `js/app.js` | the page and its steps |
| `js/protocol.js` | no I/O: the wire formats (MSP, CLI, CRSF, maintenance), image facts, and the verdicts the page shows: port default, image match, write verdict, and the receiver's (port rule, INAV warning, device and stub match, write verdict) |
| `js/integrated.js` | no I/O: the receiver list (`integrated.json`), the receivers each path serves, a product's variants and family, the options a form gives, the assembly check against the list, a complete install's parts, the Wi-Fi file's name |
| `js/fc.js` | the flight controller: identity, CLI through the allowlist, verified passthrough |
| `js/device.js` | identifying the device and entering its serial update |
| `js/flash.js` | the write, with esptool-js: through the device's stub behind the FC, or every part through the ROM (Direct USB, UART) |
| `vendor/esptool-js-0.6.0/` | esptool-js's `bundle.js` and `LICENSE`, unmodified; `SOURCE.md` has its origin and hash |
| `js/link.js`, `js/md5.js` | one open Web Serial port; MD5 for the flash check |
| `js/assemble.js` | the integrated product's image: a family binary with one product's names, options and layout appended, as ExpressLRS's `appendToFirmware` writes them. Ported from ExpressLRS 4.1.0's `UnifiedConfiguration.py` and `binary_configurator.py` (GPL-3.0) by way of `targetgen/assemble.py` |
| `js/errors.js` | `StepError`: what a step saw, and what the user does next |
| `serve.py` | static localhost server: the page, plus a targetgen workspace's `manifest.json`, `images/` and `integrated/` |
| `test/test_flasher.mjs` | `node --test web-flasher/test/test_flasher.mjs` |
| `test/test_assemble.mjs`, `test/assemble_vectors.json` | `node --test web-flasher/test/test_assemble.mjs`: `assemble.js` against the vectors `targetgen/assemble_vectors.py` writes (GENERATED, do not edit) |
| `test/test_integrated.mjs` | `node --test web-flasher/test/test_integrated.mjs`: `integrated.js`, its assembly check on the same vectors |
| `test/test_page.mjs`, `test/page_harness.mjs` | `node --test web-flasher/test/test_page.mjs`: `index.html` with `app.js`, driven through a small DOM and a fake port that plays the FC and the device |
