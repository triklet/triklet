import {ESPLoader, Transport} from '../vendor/esptool-js-0.6.0/bundle.js';
import {POWER_CYCLE, StepError} from './errors.js';
import {sleep} from './link.js';
import {md5hex} from './md5.js';

const APP_ADDRESS = 0x10000;
const BLOCK = 0x0800;
const HARD_RESET = 'D0|R1|W100|R0';
const RTC_WDT = {
    'ESP32-C3': {config0: 0x60008090, config1: 0x60008094, protect: 0x600080A8},
    'ESP32-S3': {config0: 0x60008098, config1: 0x6000809C, protect: 0x600080B0},
};
const WDT_KEY = 0x50D83AA1;
const WDT_RESET = ((1 << 31) | (5 << 28) | (1 << 8) | 2) >>> 0;

async function restart(loader, log, watchdog) {
    const wdt = watchdog && RTC_WDT[loader.chip.CHIP_NAME];
    if (!wdt) {
        await loader.after('custom_reset', undefined, HARD_RESET);
        return;
    }
    log('esptool-js: restarting the board with its watchdog');
    await loader.writeReg(wdt.protect, WDT_KEY);
    await loader.writeReg(wdt.config1, 2000);
    await loader.writeReg(wdt.config0, WDT_RESET);
    try {
        await loader.writeReg(wdt.protect, 0);
    } catch (e) {  }
    await sleep(500);
}

function newLoader(transport, baudrate, log) {
    const terminal = {clean() {}, writeLine: (s) => log(s), write: (s) => log(s)};
    return new ESPLoader({transport, baudrate, terminal});
}

function stubLoader(transport, baud, log) {
    const loader = newLoader(transport, baud, log);
    for (const f of ['romBaudrate', 'IS_STUB', 'FLASH_WRITE_SIZE', 'ESP_RUN_USER_CODE']) {
        if (!(f in loader)) throw new Error(`esptool-js has no ${f}; the page was written for 0.6.0`);
    }
    loader.romBaudrate = baud;
    return loader;
}

async function writeParts(loader, fileArray, reportProgress, advice, eraseAll = false) {
    try {
        await loader.writeFlash({
            fileArray, flashSize: 'keep', flashMode: 'keep', flashFreq: 'keep',
            eraseAll, compress: true, reportProgress, calculateMD5Hash: md5hex,
        });
    } catch (e) {
        throw new StepError(`The write did not complete: ${e.message}.`, advice);
    }
}

async function disconnect(transport) {
    try {
        await transport.disconnect();
    } catch (e) {  }
}

export async function installParts(port, parts, chip, how, log, progress) {
    const noun = how.noun || 'board';
    const transport = new Transport(port, false);
    const loader = newLoader(transport, how.baud, log);
    try {
        try {
            await loader.main('default_reset');
        } catch (e) {
            throw new StepError(`The ${noun} did not answer esptool: ${e.message}.`,
                'Nothing was written. ' + how.noAnswer);
        }
        const found = loader.chip.CHIP_NAME;
        log(`esptool-js: the ${noun} is an ${found}`);
        if (found !== chip) {
            throw new StepError(`The ${noun} is an ${found} and the firmware is built for an ${chip}.`,
                `Nothing was written. Check which ${noun} you have, choose it, and press Install again.`);
        }
        const sizes = parts.map((p) => p.data.length);
        let total = 0;
        const before = sizes.map((n) => (total += n) - n);
        if (how.erase) log('esptool-js: erasing the whole chip first');
        await writeParts(loader, parts.map((p) => ({data: p.data, address: p.address})),
            (i, written, of) => progress(before[i] + (of ? sizes[i] * written / of : 0), total),
            `A first install can be run again: press Install again. If the ${noun} no longer answers: ` +
            how.noAnswer, how.erase);
        try {
            await restart(loader, log, how.watchdog);
            return true;
        } catch (e) {
            log(`the ${noun} was not reset: ${e.message}`);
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
                'Nothing was written. Choose the image for this device. ' + POWER_CYCLE);
        }
        loader.IS_STUB = true;
        loader.FLASH_WRITE_SIZE = BLOCK;
        await writeParts(loader, [{data: image, address: APP_ADDRESS}],
            (_, written, total) => progress(written, total),
            'The device still boots the firmware it had: an unfinished write is never booted. ' + POWER_CYCLE +
            ' Then try again.');
        try {
            await loader.command(loader.ESP_RUN_USER_CODE, undefined, undefined, false);
        } catch (e) {
            log(`the restart command was not sent: ${e.message}`);
        }
    } finally {
        await disconnect(transport);
    }
}
