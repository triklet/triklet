# Changelog

Every release is listed here, newest first. The version is kept in `include/releaseVersion.h`, and a
release is the tag `v<version>` on `main`. Each release on GitHub carries an image for every receiver
the target generator can build; the README lists the boards that have been run on hardware.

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
