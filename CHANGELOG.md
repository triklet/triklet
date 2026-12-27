# Changelog

Every release is listed here, newest first. The version is kept in `include/releaseVersion.h`, and a
release is the tag `v<version>` on `main`. Each release on GitHub carries an image for every receiver
the target generator can build; the README lists the boards that have been run on hardware.

## 0.6.2 (2026-12-27)

- Osmo Nano: a pairing rejected on the camera now fails, where the page showed the camera paired and the
  camera asked again. An answer from the Nano settles only the request it answers.
- Pairings survive a store that fails to read at boot: the store is read again, a new pairing that would
  replace pairings that could not be read is refused before it starts, and the camera bonds are kept.
- A Selector or push button counts a new press only after two samples away from the last one, so a
  single noisy sample no longer re-triggers it.
- Restoring ExpressLRS from Setup works again after an attempt that was abandoned part-way.
- Web flasher: Flash stays off until a board and a port are chosen, a UART is picked for you only when it
  is the only one ready, a retried or cancelled Connect leaves the flight controller's CLI, and the page
  asks before you leave it mid-write. It warns of a flight controller older than triklet supports, says
  when USB is unavailable because the page is not on https, and lists the ESP32 boards first.
- On a receiver that hosts triklet: the page shows the flight controller, offers only the AUX channels
  the receiver's link carries, and lazy start can be set with the camera function off.

## 0.6.1 (2026-12-15)

- Runs on the ESP32-S3: the ESP32-S3 Super Mini and the ESP32-S3-Zero, installed over USB from the
  web flasher.
- Fixes the firmware update through the flight controller's passthrough, which failed on 0.6.0.
- Adds the hooks a host that shares the chip needs; the ExpressLRS fork shows them in use.
- Names the C3 board "ESP32-C3 Super Mini" in the web flasher.
- Asks INAV for its OSD again when the first request goes unanswered, so the OSD comes up on every boot.
- Reconnects a camera that dropped the link without a refused first try, and keeps looking for cameras
  after the Bluetooth stack restarts.
- Setup page: a load cut off mid-way loads again at once instead of after a minute, the page reloads
  cleanly while the live view runs, and a page opened in a second tab takes the live view over.
- Keeps the page header in view on the ExpressLRS tab.
- A host can read the flight controller's channel map, so a receiver that hosts the bridge counts the
  Setup gesture on the sticks the flight controller sees. The bridge on its own never asks for it.
- A host's own Setup page can carry the camera control and OSD switches.
- On a receiver that hosts the bridge, the Setup page sets every control's type and channel, not only its
  range. Detect Switch and the live check need the radio link, which is off while the page is open, so
  they stay in the handset's Lua script.
- The web flasher also installs triklet built into ExpressLRS on a receiver: through the flight
  controller's passthrough, over UART, or as a file for the receiver's own Wi-Fi update page.
- The web flasher reads the passthrough port that Betaflight 2025.12 and later name instead of
  numbering, so an install through them no longer stops before it starts.

## 0.6.0 (2026-12-03)

The first public release.

- Drives a GoPro, a DJI Osmo Nano or a DJI Osmo Action 6 over Bluetooth from the RC channels: record, camera mode and switch
  camera, with the camera's own confirmed state drawn on the OSD.
- Talks to Betaflight 2025.12.5 and later, and INAV 8.0.0 and later, over MSP.
- Runs on ExpressLRS receiver hardware and on the ESP32-C3 Super Mini. The target generator builds an
  image for every receiver in the pinned ExpressLRS release that the bridge can run on.
- Setup is a web page the bridge serves from its own Wi-Fi access point, in English, Spanish and
  Simplified Chinese.
- Restores ExpressLRS on the receiver from Setup.
