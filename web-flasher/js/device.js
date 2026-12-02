// The device on the far side of the passthrough: what it is, and putting it
// into its serial-update stub. A reply identifies it; silence identifies
// nothing, and nothing is written to a device that did not answer.

import {
    CRSF_BL_TRIGGER, CRSF_PING, ELRS_MIN_VERSION, MAINT_GET_INFO, ROM_TRAINING, bridgeInfo, describeDevice,
    deviceInfo, maintReply, maintRequest, triggerName, versionAtLeast,
} from './protocol.js';
import {POWER_CYCLE, StepError} from './errors.js';
import {sleep} from './link.js';

// How long the trigger is repeated before the page gives up.
const TRIGGER_MS = 10000;
// How long a bridge is asked before the port counts as silent: about four probes.
const BRIDGE_MS = 4000;

// An ExpressLRS receiver answers a CRSF device ping. A triklet bridge answers
// GET_INFO, once the ROM training burst has shown it the 420000 rate (a silent
// bridge rests at 115200 and holds the rate it last read a burst at for
// 400 ms). Each ignores the other's probe.
export async function identifyDevice(link, log) {
    link.clear();
    for (let i = 0; i < 3; i++) {
        const device = await probeElrs(link);
        if (device) {
            log(`answered: ${describeDevice(device)}`);
            if (!versionAtLeast(device.version, ELRS_MIN_VERSION)) {
                throw new StepError(`This receiver runs ExpressLRS ${device.version}. Only ` +
                    `${ELRS_MIN_VERSION.join('.')} and newer carry the serial update the page writes through.`,
                    'Update the receiver to a current ExpressLRS with the ExpressLRS Configurator first, then ' +
                    'start again.');
            }
            return device;
        }
    }
    const bridge = await awaitBridge(link, log, BRIDGE_MS);
    if (bridge) return bridge;
    throw new StepError('Nothing answered on that port: neither an ExpressLRS receiver nor a triklet bridge.',
        'Check that the battery is plugged in (USB alone may not power the receiver), that you picked the port the ' +
        'bridge is wired to, and that TX and RX are not swapped. ' + POWER_CYCLE);
}

// A passthrough an earlier attempt left open: the FC forwards every byte to
// the device and answers no MSP itself (INAV has no way out of passthrough).
// One probe of each kind; true if a device answered. The page tells the user
// and writes nothing through it: only the FC's own echo proves which UART a
// passthrough forwards to.
export async function leftForwarding(link) {
    link.clear();
    return Boolean(await probeElrs(link) || await probeBridge(link, () => {}));
}

async function probeElrs(link) {
    await link.write(CRSF_PING);
    const found = await link.until(1000, deviceInfo);
    return found ? {kind: 'elrs', name: found.name, version: found.version} : null;
}

async function probeBridge(link, log) {
    await link.write(ROM_TRAINING);
    await sleep(30);
    await link.write(maintRequest(MAINT_GET_INFO));
    const reply = await link.until(1000, (b) => maintReply(b, MAINT_GET_INFO));
    const info = reply && bridgeInfo(reply);
    if (!info) return null;
    const device = {kind: 'bridge', image: info.image, bench: info.bench};
    log(`answered: ${describeDevice(device)}`);
    return device;
}

// The bridge that boots after the write, through the passthrough still open:
// asked until it answers or ms runs out. Null if it never answered.
export async function awaitBridge(link, log, ms) {
    const deadline = Date.now() + ms;
    link.clear();
    while (Date.now() < deadline) {
        const found = await probeBridge(link, log);
        if (found) return found;
    }
    return null;
}

// upstream's reset_to_bootloader: the ROM training burst, 200 ms, then the
// trigger. Sent until the stub prints its target name; ExpressLRS 4.1.0's
// single send can miss, so a few tries are cheap. No name, no write: the page
// does not flash blind.
export async function enterStub(link, log) {
    const deadline = Date.now() + TRIGGER_MS;
    link.clear();
    while (Date.now() < deadline) {
        await link.write(ROM_TRAINING);
        await sleep(200);
        await link.write(CRSF_BL_TRIGGER);
        const name = await link.until(800, triggerName);
        if (name) {
            log(`The device entered its serial update and named "${name}"`);
            await sleep(300);
            return;
        }
    }
    throw new StepError('The device did not enter its serial update: it named no target after the trigger.',
        'Nothing was written. ' + POWER_CYCLE);
}
