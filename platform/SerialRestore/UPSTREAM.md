# platform/SerialRestore — vendored ExpressLRS source

This directory is **ExpressLRS source, copied rather than written**, for the restore to ExpressLRS:
the esptool slave and its inflater that a standard ExpressLRS flashing tool talks to after the trigger
in `lib/Maintenance/ElrsRestore` has been accepted and `src/appElrsRestore.cpp` has announced the
hardware name.

It is the only verbatim borrow of source in the tree. Everything else taken from ExpressLRS is a
*shape* — a state machine's structure, a timing rule, a framing decision — and is written here from
scratch. This one cannot be: the whole value of the path is that a tool nobody
here controls talks to it **unmodified**, and a re-derived implementation of a wire protocol is not
the wire protocol. What esptool expects is not "the esptool protocol"; it is what this code does.

## Where it came from

Upstream is ExpressLRS `4.1.0`, directory `src/lib/SerialUpdate`. Read any of it with

    git show 4.1.0:src/lib/SerialUpdate/<file>

against an ExpressLRS checkout (ELRS is cited by tag, never by a working-tree path). The copies here were taken from that tag with `git show`, and these are the
digests of what was taken:

| file | sha256 of the 4.1.0 blob |
| --- | --- |
| `slip.h` | `00f8efd7fceeb877900babf51a58c1cceda8d11d30c48aa923db5eb2ceac2f5b` |
| `slip.cpp` | `cd52a43725be21a69317ba6305a120e3a7638fca5ac7eed95b4ed4351c77e697` |
| `soc_support.h` | `e5e9a7b15228e314828371c38bf62c2239203235bf80a438ec24fc38ee94f095` |
| `stub_commands.h` | `0d855023c6a98a97baafb0c55034b0f5973a23613085ac03b7644b65191390ca` |
| `stub_commands.cpp` | `4bfbee2c84da2a29b2ccf38e76762f685b2557a44bfecd88b2df556bc7647e75` |
| `stub_flasher.h` | `69a03b4471b710503cef10c8aa904aad9881f92f60d22ddf206060876dc860d9` |
| `stub_flasher.cpp` | `4ac78547109305766eb636e777e7fe895b22a613a460d1cd47f3ddb95c822be5` |
| `stub_write_flash.h` | `8dfac223ae7420d56efeb2ae03f835a83ec3cde9f15c45285d4bdc763d525950` |
| `stub_write_flash.cpp` | `7680fffd9023515a6128a845eada62a1e153bdd06fd9839f254b48040802a401` |

`stub_commands.h` and `stub_write_flash.h` are byte-for-byte those blobs. The other seven differ
only by the five changes below.

Upstream's own copy is itself a borrow: the SPDX headers name **Cesanta Software Limited** (2016)
and **Espressif Systems (Shanghai) CO LTD** (2016–2022), and the licence is **GPL-2.0-or-later**.
Those headers are part of the files and are not to be edited, shortened or replaced.

**Not copied:** `devSerialUpdate.cpp` / `.h`, which are upstream's glue to *its* device framework.
The equivalent here is `src/appElrsRestore.cpp` and `elrsSlave.cpp`, and those are ours — a
shape borrow, like everything else taken from ExpressLRS. `elrsSlave.h`/`.cpp` and this file are the only things in
this directory that are not upstream's.

## The five changes, and why each one exists

**1 — the build guard and includes.** `#if defined(PLATFORM_ESP32) && defined(TARGET_RX)` becomes
`#if CB_ELRS_RESTORE`, and `#include "targets.h"` becomes `#include "generated/target.h"` plus
`#include <Arduino.h>` where the file used `targets.h` to reach the Arduino API.
`stub_write_flash.cpp`'s `#include "rom/miniz.h"` becomes `#include "miniz.h"`, the header's place
in IDF 5 (`esp_rom/include`). `slip.cpp` gains a
guard it did not have, because PlatformIO's `deep` LDF does not evaluate conditionals and so
compiles this directory into a dedicated target's build as well, where there is no receiver.

**2 — the UART.** Upstream writes to `Serial`, because on an ExpressLRS ESP32 receiver `Serial`
*is* the flight controller UART. The bridge reaches the FC on the UART its generated target names
(`CB_MSP_RX`/`CB_MSP_TX`), so `slip.cpp` holds a port pointer bound by `SLIP_set_port()` at entry,
`slip.h` declares that and `SLIP_flush()`, and `stub_flasher.cpp`'s two `Serial.flush(true)` calls
become `SLIP_flush()`. No framing, escaping or command logic is touched.

**3 — the chip branch.** Upstream selects the ROM `GetSecurityInfo` entry points, the response
size and the flash addressing ceiling with `#if defined(PLATFORM_ESP32_C3)` / `_S3`. This tree
allows no handwritten branch on an identity macro anywhere in `lib/` or `platform/`. Those are MCU facts, so they move to where every other MCU
fact in this tree lives: `scripts/target_model.py`'s `SLAVE_CHIP` emits `CB_ELRS_FLASH_MAX_SIZE`,
`CB_ELRS_SECURITY_INFO_BYTES`, `CB_ELRS_SECURITY_INFO_ROM` and `CB_ELRS_SECURITY_INFO_ROM_ECO7`
into the generated target header, and the borrowed code reads a value instead of asking which chip
it is on. The **values** are upstream's, unchanged.

**4 — the stub's buffers are checked.** Upstream takes three 32 KB buffers with `malloc` and writes
through each without testing it, so a restore started while the camera link holds the heap could
store through a null pointer. The integrated product's copy (`src/lib/SerialUpdate` in its
ExpressLRS fork) carries the same change, and the two copies are identical apart from changes 1–3:

- `start_esp_upload()` takes one frame, `MAX_WRITE_BLOCK + 64` bytes (`MAX_FRAME`), and returns
  whether it got it; `elrsSlaveBegin()` restarts when it did not.
- The held copy of the last block, which existed only to trim the final MD5 to the length esptool
  asks for, is gone: each block is summed as it is written, and esptool asks for the begin's size.
- The deflated path's 32 KB output window and its 11 KB inflator state are taken from the heap at a
  deflated begin, before `Update`'s own buffers, and a begin that cannot have both answers
  `ESP_NO_MEMORY` (`0xCA`, added to `stub_flasher.h`'s error list) with nothing written.
- `handle_flash_begin()` gives up an `Update` still open from an attempt the host abandoned, which
  upstream leaves open so that every retry before a power cycle appends to it, and answers a
  `Update.begin()` that fails: `ESP_NO_MEMORY` with no error code, `ESP_TOO_MUCH_DATA` for an
  image larger than the slot, `ESP_FAILED_SPI_OP` otherwise. Upstream ignores the result and
  answers success.
- A reply of `ESP_NO_MEMORY` restarts through the same path as a finished session, so the bridge
  comes back on its running image.

**5 — nothing else.** No reformatting, no renaming, no tidying of what a reviewer will notice and
want to fix: `ESP_SET_BAUD` is acknowledged without changing the rate, exactly as upstream has it. It
is never exercised, because `upload_esp32_bf` passes esptool a `--baud` equal to its initial baud and
esptool only sends `ESP_SET_BAUD` when asked to change.

## What it does not do, by construction

`handle_flash_begin()` **ignores the offset esptool sends** (`0x10000`) and writes through Arduino
`Update`, which resolves the inactive OTA slot from the running partition. There is no path from
this protocol to the bootloader or to the partition table; that is upstream's property rather than
a check added here. Because `targets/*_partitions.csv` carries ExpressLRS 4.1.0's own boundaries,
what lands in that slot boots.

## Updating it

Re-take the files from a new tag with `git show`, re-apply changes 1–4, and replace the digest
table above in the same commit. Never patch a file here to fix a bug seen on the bench: the bug
belongs upstream, and a local fix silently ends the property this directory exists for. Change 4 is
the one exception, and it is the integrated product's change too: a change to either copy is made
to both.

## Licence

These files are GPL-2.0-or-later and carry their own SPDX headers, which are left untouched. The
project declares **GPL-3.0-or-later** in the tree's `LICENSE`, which is the
version ExpressLRS itself publishes under and is the version this borrow's own "or later" resolves
to when it is combined with the rest of the image.

What is still unsettled is the other ExpressLRS borrow: `targets/` is compiled from the
`ExpressLRS/targets` repository, which carries no licence of its own. Declaring one here grants
nothing over that data.
