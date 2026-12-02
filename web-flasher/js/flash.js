// Writing with esptool-js, two ways.
// writeImage: the app, through the device's serial-update stub behind the
// flight controller. The stub is already running (the trigger started it), so
// nothing is uploaded to RAM and nothing resets the device: esptool-js only
// syncs, names the chip, and writes.
// installParts: every part, through the ROM and esptool-js's own stub, over the
// board's own USB port or a USB-UART adapter, as ExpressLRS's UART method writes.

import {ESPLoader, Transport} from '../vendor/esptool-js-0.6.0/bundle.js';
import {POWER_CYCLE, StepError} from './errors.js';
import {md5hex} from './md5.js';

// The app's nominal address. Both stubs write the OTA slot the device is not
// running from, through the platform's update path, whatever this says.
const APP_ADDRESS = 0x10000;
// Upstream's passthrough block size: the FC's copy loop has no flow control.
const BLOCK = 0x0800;
// esptool's hard reset: EN pulled low and released with the boot pin released,
// so the ROM boots the flash. esptool-js 0.6.0's own 'hard_reset' only releases
// EN and never pulls it low, so it resets nothing; its custom sequence does.
const HARD_RESET = 'D0|R1|W100|R0';
// The RTC watchdog, by chip, as esptool's watchdog_reset sets it. Its system
// reset reads the boot pin again; the reset above does not on a USB-Serial/JTAG
// C3, which goes back to download mode when it was plugged in with BOOT held.
// esptool-js 0.6.0 has no watchdog reset for the C3; this
// table goes once its chip.watchdogReset serves the C3.
const RTC_WDT = {
    'ESP32-C3': {config0: 0x60008090, config1: 0x60008094, protect: 0x600080A8},
};
const WDT_KEY = 0x50D83AA1;
const WDT_RESET = ((1 << 31) | (5 << 28) | (1 << 8) | 2) >>> 0; // enabled, stage 0 resets the system

// Starts the new image: by the RTC watchdog when the path asks for it and the
// chip has one here, by EN otherwise.
async function restart(loader, log, watchdog) {
    const wdt = watchdog && RTC_WDT[loader.chip.CHIP_NAME];
    if (!wdt) {
        await loader.after('custom_reset', undefined, HARD_RESET);
        return;
    }
    log('esptool-js: restarting the board with its watchdog');
    await loader.writeReg(wdt.protect, WDT_KEY);
    await loader.writeReg(wdt.config1, 2000); // slow-clock cycles, some 15 ms
    await loader.writeReg(wdt.config0, WDT_RESET);
    try {
        await loader.writeReg(wdt.protect, 0);
    } catch (e) { /* the board may already be restarting */ }
    await new Promise((r) => setTimeout(r, 500));
}

function newLoader(transport, baudrate, log) {
    const terminal = {clean() {}, writeLine: (s) => log(s), write: (s) => log(s)};
    return new ESPLoader({transport, baudrate, terminal});
}

// esptool-js 0.6.0's loader, set up for a stub that is already running. Each
// field is checked to exist, so a version that renames one fails here instead
// of quietly writing with its own default.
function stubLoader(transport, baud, log) {
    const loader = newLoader(transport, baud, log);
    for (const f of ['romBaudrate', 'IS_STUB', 'FLASH_WRITE_SIZE', 'ESP_RUN_USER_CODE']) {
        if (!(f in loader)) throw new Error(`esptool-js has no ${f}; the page was written for 0.6.0`);
    }
    // connect() opens the port at romBaudrate, which the constructor fixes at 115200.
    loader.romBaudrate = baud;
    return loader;
}

// Every part at its address, each checked by MD5 once written. Compressed, as
// upstream's host writes (binary_flash.py, -z); esptool-js writes nothing else.
// The header's flash settings are the image's own.
async function writeParts(loader, fileArray, reportProgress, advice) {
    try {
        await loader.writeFlash({
            fileArray, flashSize: 'keep', flashMode: 'keep', flashFreq: 'keep',
            eraseAll: false, compress: true, reportProgress, calculateMD5Hash: md5hex,
        });
    } catch (e) {
        throw new StepError(`The write did not complete: ${e.message}.`, advice);
    }
}

async function disconnect(transport) {
    try {
        await transport.disconnect();
    } catch (e) { /* the port is already gone */ }
}

// A complete install, for a board with no stub of its own or one written whole:
// esptool-js resets it into the ROM (an adapter that wires no reset leaves that
// to the boot button), uploads its own stub, moves to how.baud, writes every
// part at its address and checks each MD5, then resets the board into the new
// image. parts: [{address, data}]; how: {baud, noAnswer, watchdog}, noAnswer the
// advice when the ROM does not answer, watchdog to restart by the RTC watchdog.
// Returns whether the restart was sent.
export async function installParts(port, parts, chip, how, log, progress) {
    const transport = new Transport(port, false);
    const loader = newLoader(transport, how.baud, log);
    try {
        try {
            await loader.main('default_reset');
        } catch (e) {
            throw new StepError(`The board did not answer esptool: ${e.message}.`,
                'Nothing was written. ' + how.noAnswer);
        }
        const found = loader.chip.CHIP_NAME;
        log(`esptool-js: the board is an ${found}`);
        if (found !== chip) {
            throw new StepError(`The board is an ${found} and the firmware is built for an ${chip}.`,
                'Nothing was written. Check which board you have, choose it, and press Install again.');
        }
        // esptool-js counts each part's compressed bytes; the bar shows the whole install.
        const sizes = parts.map((p) => p.data.length);
        let total = 0;
        const before = sizes.map((n) => (total += n) - n);
        await writeParts(loader, parts.map((p) => ({data: p.data, address: p.address})),
            (i, written, of) => progress(before[i] + (of ? sizes[i] * written / of : 0), total),
            'A first install can be run again: press Install again. If the board no longer answers: ' +
            how.noAnswer);
        try {
            await restart(loader, log, how.watchdog);
            return true;
        } catch (e) {
            log(`the board was not reset: ${e.message}`);
            return false;
        }
    } finally {
        await disconnect(transport);
    }
}

export async function writeImage(port, baud, image, chip, log, progress) {
    const transport = new Transport(port, false);
    const loader = stubLoader(transport, baud, log);
    try {
        try {
            await loader.detectChip('no_reset');
        } catch (e) {
            throw new StepError(`The device's serial update did not answer esptool: ${e.message}.`,
                'Nothing was written. ' + POWER_CYCLE);
        }
        const found = loader.chip.CHIP_NAME;
        log(`esptool-js: the device is an ${found}`);
        if (found !== chip) {
            throw new StepError(`The device is an ${found} and the image is built for an ${chip}.`,
                'Nothing was written. Choose the image for this board. ' + POWER_CYCLE);
        }
        // The device's stub writes as esptool's own does, in upstream's block size.
        loader.IS_STUB = true;
        loader.FLASH_WRITE_SIZE = BLOCK;
        await writeParts(loader, [{data: image, address: APP_ADDRESS}],
            (_, written, total) => progress(written, total),
            'The device still boots the firmware it had: an unfinished write is never booted. ' + POWER_CYCLE +
            ' Then try again.');
        // writeFlash leaves the stub waiting. Both stubs (ours and ExpressLRS
        // 4.1.0's) restart into the new image on RUN_USER_CODE, which has no reply.
        try {
            await loader.command(loader.ESP_RUN_USER_CODE, undefined, undefined, false);
        } catch (e) {
            log(`the restart command was not sent: ${e.message}`);
        }
    } finally {
        await disconnect(transport);
    }
}
