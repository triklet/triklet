# Third-party components

triklet is GPL-3.0-or-later (see `LICENSE`). The standalone image, the web flasher and the build use the components
below, each under its own licence. The Setup page's About sheet lists the same components for the image it is
served from.

| Component | Version | Licence | How it is used |
| --- | --- | --- | --- |
| [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) | 2.5.1 | Apache-2.0 | Linked into the standalone image (`platformio.ini`) |
| [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) | 3.4.8 | LGPL-3.0 | Linked into the standalone image |
| [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) | 3.8.1 | LGPL-3.0 | Linked into the standalone image |
| [Arduino core for ESP32](https://github.com/espressif/arduino-esp32) | 3.3.12 | LGPL-2.1-or-later | The framework, through the pioarduino platform |
| [ESP-IDF](https://github.com/espressif/esp-idf) | 5.5.5 | Apache-2.0 | Under the Arduino core |
| [ExpressLRS](https://github.com/ExpressLRS/ExpressLRS) serial update | 4.1.0 | GPL-2.0-or-later (Cesanta Software Limited, Espressif Systems) | Copied into `platform/SerialRestore/`; origin and digests in its `UPSTREAM.md` |
| [esptool-js](https://github.com/espressif/esptool-js) | 0.6.0 | Apache-2.0 | Vendored unmodified in `web-flasher/vendor/esptool-js-0.6.0/` with its licence |
| [ExpressLRS targets](https://github.com/ExpressLRS/targets) | as pinned in `targets/upstream/` | none stated | Not redistributed: the build fetches the pinned files and checks their digests |

The ExpressLRS receiver build of triklet is made from the ExpressLRS fork, which states its own components.
