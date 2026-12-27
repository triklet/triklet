import {
    CRSF_BL_TRIGGER, CRSF_PING, ELRS_MIN_VERSION, MAINT_GET_INFO, ROM_TRAINING, bridgeInfo, describeDevice,
    deviceInfo, maintReply, maintRequest, triggerName, versionAtLeast,
} from './protocol.js';
import {POWER_CYCLE, StepError} from './errors.js';
import {sleep} from './link.js';

const TRIGGER_MS = 10000;
const BRIDGE_MS = 4000;

export async function identifyDevice(link, log, noun = 'board') {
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
    throw new StepError('Nothing answered on that port: neither an ExpressLRS receiver nor triklet.',
        `Check that the battery is plugged in (USB alone may not power the ${noun}), that you picked the port ` +
        `the ${noun} is wired to, and that TX and RX are not swapped. ` + POWER_CYCLE);
}

export async function leftForwarding(link) {
    link.clear();
    return Boolean(await probeElrs(link) || await probeBridge(link));
}

async function probeElrs(link) {
    await link.write(CRSF_PING);
    const found = await link.until(1000, deviceInfo);
    return found ? {kind: 'elrs', ...found} : null;
}

async function probeBridge(link) {
    await link.write(ROM_TRAINING);
    await sleep(30);
    await link.write(maintRequest(MAINT_GET_INFO));
    const reply = await link.until(1000, (b) => maintReply(b, MAINT_GET_INFO));
    const info = reply && bridgeInfo(reply);
    return info ? {kind: 'bridge', image: info.image, bench: info.bench} : null;
}

async function awaitDevice(link, log, ms, probe) {
    const deadline = Date.now() + ms;
    link.clear();
    while (Date.now() < deadline) {
        const found = await probe(link);
        if (found) {
            log(`answered: ${describeDevice(found)}`);
            return found;
        }
    }
    return null;
}

export const awaitBridge = (link, log, ms) => awaitDevice(link, log, ms, probeBridge);
export const awaitReceiver = (link, log, ms) => awaitDevice(link, log, ms, probeElrs);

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
            return name;
        }
    }
    throw new StepError('The device did not enter its serial update: it named no target after the trigger.',
        'Nothing was written. ' + POWER_CYCLE);
}
