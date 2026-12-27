import {POWER_CYCLE} from './errors.js';

export function crc8(bytes, crc = 0) {
    for (const b of bytes) {
        crc ^= b;
        for (let i = 0; i < 8; i++) {
            crc = crc & 0x80 ? ((crc << 1) ^ 0xd5) & 0xff : (crc << 1) & 0xff;
        }
    }
    return crc;
}

const ascii = (s) => Array.from(s, (c) => c.charCodeAt(0));
export function text(bytes) {
    let s = '';
    for (let i = 0; i < bytes.length; i += 8192) s += String.fromCharCode(...bytes.subarray(i, i + 8192));
    return s;
}
export const hex = (bytes, sep = '') => Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join(sep);

export const MSP_FC_VARIANT = 2;
export const MSP_FC_VERSION = 3;
export const MSP_BOARD_INFO = 4;

export function mspRequest(cmd) {
    return Uint8Array.from([0x24, 0x4d, 0x3c, 0, cmd, cmd]);
}

export function mspReply(buf, cmd) {
    for (let i = 0; i + 6 <= buf.length; i++) {
        if (buf[i] !== 0x24 || buf[i + 1] !== 0x4d || buf[i + 2] !== 0x3e) continue;
        const len = buf[i + 3];
        if (buf[i + 4] !== cmd || i + 6 + len > buf.length) continue;
        let x = len ^ cmd;
        for (let k = 0; k < len; k++) x ^= buf[i + 5 + k];
        if (x === buf[i + 5 + len]) return buf.slice(i + 5, i + 5 + len);
    }
    return null;
}

export const FIRMWARES = {
    bf: {
        variant: 'BTFL', name: 'Betaflight', passthroughTail: '',
        functions: {1: 'MSP', 2: 'GPS', 4: 'FrSky', 8: 'HoTT', 16: 'LTM', 32: 'SmartPort', 64: 'Serial RX',
            128: 'Blackbox', 512: 'MAVLink', 1024: 'ESC sensor', 2048: 'SmartAudio', 4096: 'IBUS',
            8192: 'Tramp', 16384: 'RCDevice', 32768: 'Lidar', 65536: 'FrSky OSD', 131072: 'VTX MSP'},
    },
    inav: {
        variant: 'INAV', name: 'INAV', passthroughTail: ' rxtx',
        functions: {1: 'MSP', 2: 'GPS', 8: 'HoTT', 16: 'LTM', 32: 'SmartPort', 64: 'Serial RX', 128: 'Blackbox',
            256: 'MAVLink', 512: 'IBUS', 1024: 'RCDevice', 2048: 'SmartAudio', 4096: 'Tramp',
            16384: 'Optical flow', 32768: 'Log', 65536: 'Rangefinder', 131072: 'FFPV VTX',
            262144: 'ESC serial', 524288: 'SIM telemetry', 1048576: 'FrSky OSD', 2097152: 'DJI HD OSD',
            4194304: 'Servo serial', 8388608: 'SmartPort master', 33554432: 'MSP OSD',
            67108864: 'Gimbal', 134217728: 'Head tracker'},
    },
};
const SERIAL_RX = 64;

export function flavorOf(variant) {
    const v = text(variant).slice(0, 4);
    return Object.keys(FIRMWARES).find((k) => FIRMWARES[k].variant === v) || null;
}

const CLI_ALLOWED = [
    /^#$/,
    /^serial$/,
    /^serialpassthrough (\d+|UART\d+|SOFTSERIAL\d+) \d+( rxtx)?$/,
    /^exit$/,
];

export function cliAllowed(line) {
    return CLI_ALLOWED.some((re) => re.test(line));
}

export const VCP = 20;

function parseIdent(tok) {
    if (/^\d+$/.test(tok)) return Number(tok);
    const t = tok.toUpperCase();
    if (t === 'VCP') return VCP;
    let m = /^UART(\d+)$/.exec(t);
    if (m) return Number(m[1]) - 1;
    m = /^SOFTSERIAL(\d+)$/.exec(t);
    if (m) return 29 + Number(m[1]);
    return null;
}

function identName(ident) {
    if (ident === VCP) return 'VCP';
    if (ident < VCP) return `UART${ident + 1}`;
    if (ident === 30 || ident === 31) return `SOFTSERIAL${ident - 29}`;
    return String(ident);
}

export function parseSerialMap(out) {
    const rows = [];
    for (const line of out.split(/\r?\n/)) {
        const parts = line.trim().split(/\s+/);
        if (parts.length !== 7 || parts[0] !== 'serial') continue;
        const ident = parseIdent(parts[1]);
        if (ident === null) continue;
        rows.push({ident, name: identName(ident), mask: Number(parts[2]), mspBaud: Number(parts[3])});
    }
    return rows;
}

function functionNames(mask, flavor) {
    const names = [];
    for (const [bit, name] of Object.entries(FIRMWARES[flavor].functions)) if (mask & Number(bit)) names.push(name);
    if (mask && !names.length) names.push(`function ${mask}`);
    return names;
}

const MSP_RATE = 115200;

const fix = (what) => `Press Cancel, then in the Configurator's Ports tab ${what}, Save and Reboot, close the ` +
    'Configurator, and press Connect again.';

export const BRIDGE = 'bridge';
export const INTEGRATED = 'integrated';

export function portProblem(row, flavor, product = BRIDGE) {
    if (row.ident === VCP) return `${row.name} is the USB port the page is connected through.`;
    if (product === INTEGRATED) {
        return row.mask & SERIAL_RX ? null : `${row.name} has no Serial RX on, and the page reaches the receiver ` +
            'through the UART it is the aircraft\'s receiver on. Choose the UART with Serial RX. If there is ' +
            `none: ${fix(`turn Serial RX on for the receiver's UART`)}`;
    }
    if (row.mask) {
        const names = functionNames(row.mask, flavor).join(' and ');
        const rx = row.mask & SERIAL_RX ? ' Serial RX usually means the aircraft\'s receiver is on this UART: if ' +
            'triklet is wired to another UART, choose that one instead.' : '';
        return `${row.name} has ${names} on, and the page can only reach triklet through a UART with no ` +
            `function.${rx} To use ${row.name}: ${fix(`turn ${names} off on ${row.name}`)}`;
    }
    if (row.mspBaud !== MSP_RATE) {
        return `${row.name}'s MSP rate is ${row.mspBaud}, and the page needs it at ${MSP_RATE}. ` +
            fix(`set ${row.name}'s MSP rate to ${MSP_RATE} (leave MSP itself off)`);
    }
    return null;
}

export function passthroughRefusal(rows, ident, flavor, product = BRIDGE) {
    const row = rows.find((r) => r.ident === ident);
    const problem = row ? portProblem(row, flavor, product) : `The flight controller listed no port ${ident}.`;
    return problem && `Passthrough was not opened on ${row ? row.name : `port ${ident}`}: ${problem}`;
}

export function passthroughLines(ident, baud, flavor) {
    const tail = FIRMWARES[flavor].passthroughTail;
    return [`serialpassthrough ${ident} ${baud}${tail}`, `serialpassthrough ${identName(ident)} ${baud}${tail}`];
}

export function passthroughEcho(out) {
    if (out.includes('Invalid port')) return {kind: 'invalid'};
    const ports = [];
    for (const line of out.split(/\r?\n/)) {
        const m = /^(?:Port1:|Forwarding data to) *(\w+)/.exec(line.trim()) ||
            /^Port (\d+) (?:opened|already open)/.exec(line.trim());
        const ident = m ? parseIdent(m[1]) : null;
        if (ident !== null) ports.push(ident);
    }
    if (!out.includes('Forwarding') && !ports.length) return {kind: 'none'};
    const baud = /baud = (\d+)/.exec(out);
    return {kind: 'started', ports, baud: baud ? Number(baud[1]) : null,
            alreadyOpen: out.includes('already open') && !baud};
}

export function echoProblem(echo, ident, baud, out, product = BRIDGE) {
    const other = echo.ports.find((p) => p !== ident);
    if (!echo.ports.length || other !== undefined) {
        return {problem: !echo.ports.length
            ? `The flight controller started passthrough but did not say which port: ${out.trim()}. ` +
              'Nothing was sent to it.'
            : `Asked for port ${ident}, the flight controller opened port ${other}. Nothing was sent to it.`,
        advice: POWER_CYCLE + ' Then report this, with the log: the port form was misread.'};
    }
    if (echo.alreadyOpen && product !== INTEGRATED) {
        return {problem: 'The flight controller says the port was already open, so it keeps that port\'s own ' +
            'rate. Nothing was sent to it.',
        advice: 'Turn every function off on triklet\'s port in the Ports tab, Save and Reboot. ' + POWER_CYCLE};
    }
    if (echo.baud !== null && echo.baud !== baud && !echo.alreadyOpen) {
        return {problem: `The flight controller opened the port at ${echo.baud}, not ${baud}. Nothing was sent to it.`,
            advice: POWER_CYCLE};
    }
    return null;
}

export function crsfFrame(payload) {
    return Uint8Array.from([0xec, payload.length + 1, ...payload, crc8(payload)]);
}

export const CRSF_PING = crsfFrame([0x28, 0xec, 0xc8]);

export const CRSF_BL_TRIGGER = crsfFrame([0x32, ...ascii('blESP82')]);
export const ROM_TRAINING = Uint8Array.from([0x07, 0x07, 0x12, 0x20, ...new Array(32).fill(0x55)]);

const CRSF_SYNC = 0xc8;
const CRSF_FC = 0xc8;
const CRSF_RECEIVER = 0xec;

export function deviceInfo(buf) {
    for (let i = 0; i + 3 < buf.length; i++) {
        const size = buf[i + 1];
        if (buf[i] !== CRSF_SYNC || buf[i + 2] !== 0x29 || size < 4 || i + 2 + size > buf.length) continue;
        const frame = buf.subarray(i + 2, i + 2 + size);
        if (frame[1] !== CRSF_FC || frame[2] !== CRSF_RECEIVER) continue;
        if (crc8(frame.subarray(0, -1)) !== frame[frame.length - 1]) continue;
        const body = frame.slice(3, -1);
        const end = body.indexOf(0);
        if (end < 0 || body.length < end + 1 + 12) continue;
        const hw = body.slice(end + 5, end + 9);
        const sw = body.slice(end + 9, end + 13);
        return {name: text(body.slice(0, end)), version: `${sw[1]}.${sw[2]}.${sw[3]}`,
            triklet: hw[0] === 0x54 ? `${hw[1]}.${hw[2]}.${hw[3]}` : null};
    }
    return null;
}

export const ELRS_MIN_VERSION = [3, 1, 0];

export function versionAtLeast(version, floor) {
    const v = version.split('.').map(Number);
    for (let i = 0; i < floor.length; i++) {
        if ((v[i] || 0) !== floor[i]) return (v[i] || 0) > floor[i];
    }
    return true;
}

export function triggerName(bytes) {
    const line = text(bytes).split('\n').slice(0, -1).find((l) => l.includes('ESP') || l.includes('_RX'));
    return line === undefined ? null : line.replace(/[^\x20-\x7e]+/g, ' ').trim();
}

const MAINT_MAGIC = [0xa5, 0x43, 0x42, 0x4d];
const MAINT_VERSION = 1;
const MAINT_REPLY = 0x80;
const MAINT_MAX_PAYLOAD = 32;
const MAINT_INFO_BENCH = 0x01;
const MAINT_INFO_HEALTH = 0x02;
const MAINT_INFO_HEALTH_LEN = 5;
export const MAINT_GET_INFO = 0x02;

export function maintRequest(verb, payload = []) {
    const body = [...MAINT_MAGIC, MAINT_VERSION, payload.length, verb, ...payload];
    return Uint8Array.from([...body, crc8(body)]);
}

export function maintReply(buf, verb) {
    for (let i = 0; i + 8 <= buf.length; i++) {
        if (MAINT_MAGIC.some((b, k) => buf[i + k] !== b)) continue;
        const len = buf[i + 5];
        if (buf[i + 4] !== MAINT_VERSION || len > MAINT_MAX_PAYLOAD || buf[i + 6] !== (verb | MAINT_REPLY)) continue;
        const end = i + 7 + len;
        if (end >= buf.length || crc8(buf.slice(i, end)) !== buf[end]) continue;
        return buf.slice(i + 7, end);
    }
    return null;
}

export function bridgeInfo(payload) {
    if (payload.length < 2) return null;
    const nameAt = 2 + (payload[1] & MAINT_INFO_HEALTH ? MAINT_INFO_HEALTH_LEN : 0);
    if (payload.length < nameAt) return null;
    return {bench: Boolean(payload[1] & MAINT_INFO_BENCH), image: text(payload.slice(nameAt))};
}

const CHIPS = {0: 'ESP32', 2: 'ESP32-S2', 5: 'ESP32-C3', 9: 'ESP32-S3', 12: 'ESP32-C2'};
const TARGET_MARKER = [0xcb, 0xb1, 0xd6, 0xe5];
const APP_SLOT = 0x1e0000;

export function imageChip(bytes) {
    if (bytes.length < 16 || bytes[0] !== 0xe9) {
        return {problem: 'This firmware does not start like an ESP32 app image.'};
    }
    const chipId = bytes[12] | (bytes[13] << 8);
    return {chipId, chip: CHIPS[chipId]};
}

const listKey = (b) => `${b.manufacturer}\u0000${b.product_name}`.toLowerCase();
export const byMakerThenName = (a, b) => listKey(a).localeCompare(listKey(b));

export function imageFacts(bytes) {
    const head = imageChip(bytes);
    if (head.problem) return head;
    if (bytes.length > APP_SLOT) {
        return {problem: `This firmware is ${bytes.length} bytes; an app slot holds ${APP_SLOT}.`};
    }
    const {chipId, chip} = head;
    if (!chip) return {problem: `This firmware declares chip id ${chipId}, which the page cannot name.`};
    let at = bytes.indexOf(TARGET_MARKER[0]);
    while (at >= 0 && !TARGET_MARKER.every((b, k) => bytes[at + k] === b)) at = bytes.indexOf(TARGET_MARKER[0], at + 1);
    let target = null;
    if (at >= 0) {
        const start = at + TARGET_MARKER.length;
        let end = start;
        while (end < bytes.length && bytes[end] !== 0 && end - start < 64) end++;
        target = text(bytes.slice(start, end));
    }
    if (!target) {
        return {problem: 'This firmware carries no triklet target marker, so it is not a triklet image.'};
    }
    return {chip, target, size: bytes.length};
}

export const imagesRun = (device, names) =>
    device.kind === 'bridge' && device.image ? names.filter((n) => n.startsWith(device.image)) : [];

export function runsImage(device, name, names = []) {
    const fits = imagesRun(device, [...new Set([name, ...names])]);
    if (!fits.includes(name)) return 'no';
    return fits.length > 1 ? 'unsure' : 'yes';
}

export const imageNames = (manifest) => (manifest ? manifest.images.map((im) => im.name) : []);

export function manifestBoards(manifest) {
    const boards = manifest.images.flatMap((im) => im.products.map((p) => ({
        ...p, image: im.name, file: im.file, sha256: im.sha256,
        first_install: im.first_install, parts: im.parts || [],
    })));
    return boards.sort(byMakerThenName);
}

export const fileSlug = (name) => name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');

export const baseName = (file) => file.split('/').pop();

export function partsLayout(board) {
    if (!board.parts.length) {
        return {problem: `The firmware list names no parts for a complete install of ${board.product_name}.`};
    }
    const bad = board.parts.find((p) => !/^0x[0-9a-f]+$/i.test(p.offset));
    if (bad) return {problem: `A part of ${board.product_name}'s firmware has the offset ${bad.offset}, not an address.`};
    const parts = board.parts.map((p) => ({...p, address: Number.parseInt(p.offset, 16)}))
        .sort((a, b) => a.address - b.address);
    for (let k = 1; k < parts.length; k++) {
        if (parts[k - 1].address + parts[k - 1].size > parts[k].address) {
            return {problem: `Two parts of ${board.product_name}'s firmware overlap at ${parts[k].offset}.`};
        }
    }
    if (!parts.some((p) => p.file === board.file)) {
        return {problem: `The parts of ${board.product_name}'s complete install do not include its firmware.`};
    }
    return {parts};
}

export function describeDevice(d) {
    return d.kind === 'elrs' ? `ExpressLRS ${d.version}${d.triklet ? ` with triklet ${d.triklet}` : ''}, ` +
        `configured as "${d.name}"`
        : `triklet, running image "${d.image}"${d.bench ? ' (a bench image)' : ''}`;
}

function servedBy(device, manifest) {
    const images = imagesRun(device, imageNames(manifest));
    const boards = manifest
        ? manifestBoards(manifest).filter((b) => images.includes(b.image)).map((b) => b.product_name) : [];
    return boards.length ? `triklet for ${boards.join(', ')}` : 'triklet for a board not in the list';
}

export function deviceLabel(d, manifest) {
    return d.kind === 'elrs' ? describeDevice(d) : servedBy(d, manifest) + (d.bench ? ' (a bench image)' : '');
}

export function imageMatch(device, target, manifest, board) {
    if (device.kind === 'elrs') return nameMatch(device, board, 'board');
    const runs = runsImage(device, target, imageNames(manifest));
    if (runs === 'yes') return {ok: true, text: `The board runs triklet for ${board.product_name}.`};
    return {ok: false, text: runs === 'unsure'
        ? `The board runs ${servedBy(device, manifest)}: the page cannot tell which. Check that it is ` +
          `${board.product_name}.`
        : `The board runs ${servedBy(device, manifest)}, not for ${board.product_name}.`};
}

function nameMatch(device, chosen, noun) {
    const ok = chosen.device_name === device.name;
    return {ok, text: ok
        ? `The receiver is configured as "${device.name}", as ${chosen.product_name} is.`
        : `The receiver is configured as "${device.name}", but ${chosen.product_name} is ` +
            (chosen.device_name ? `configured as "${chosen.device_name}"` : 'not in the device list') +
            `. Check that you chose the right ${noun}.`};
}

export function writeVerdict(device, written, names = [], label = 'this board') {
    const runs = runsImage(device, written, names);
    if (runs === 'yes') return {ok: true, text: `The board runs triklet for ${label}.`};
    if (runs === 'unsure') {
        return {ok: false, unsure: true, text: 'The board answers with triklet, but the page cannot tell whether ' +
            'it is the firmware written or the one for a similar board.'};
    }
    return {ok: false, text: device.kind === 'bridge'
        ? 'The board answers, but with other firmware than the one written.'
        : `The device still answers as ExpressLRS ("${device.name}"): the new image did not boot.`};
}

export function defaultPort(rows, flavor, product = BRIDGE) {
    const ready = rows.filter((r) => !portProblem(r, flavor, product)).map((r) => r.ident);
    return ready.length === 1 ? ready[0] : null;
}

const FC_FLOORS = {
    [BRIDGE]: {bf: [25, 12, 5], inav: [8, 0, 0]},
    [INTEGRATED]: {bf: [25, 12, 5], inav: [9, 0, 0]},
};
const FLOOR_NAMES = {bf: (f) => `20${f.join('.')}`, inav: (f) => f.join('.')};

export function fcWarning(flavor, version, product = INTEGRATED) {
    const floor = (FC_FLOORS[product] || {})[flavor];
    if (!floor || (version !== '?' && versionAtLeast(version, floor))) return null;
    const name = FIRMWARES[flavor].name;
    const needs = `${name} ${FLOOR_NAMES[flavor](floor)} or newer`;
    const found = version === '?' ? `The ${name} version could not be read` : `This flight controller runs ${name} ${version}`;
    return `triklet needs ${needs}. ${found}: the image installs, but triklet will not work with this ` +
        `flight controller until you update ${name}.`;
}

export function receiverMatch(device, product) {
    if (device.kind !== 'elrs') {
        return {ok: false, text: `triklet on dedicated hardware answers on this UART, not an ExpressLRS receiver. Check that ` +
            `you chose the receiver's UART.`};
    }
    return nameMatch(device, product, 'receiver');
}

export function stubMatch(name, family, product) {
    const seen = name.trim().toUpperCase();
    const ok = seen === family.target_name || Boolean(product.prior_target_name &&
        seen === product.prior_target_name.toUpperCase());
    return {ok, text: ok ? `The receiver's update names its hardware ${seen}, as ${product.product_name}'s firmware does.`
        : `The receiver's update names its hardware ${seen}, but ${product.product_name}'s firmware is built for ` +
          `${family.target_name}. Check that you chose the right receiver.`};
}

export function receiverVerdict(device, product) {
    if (device.kind !== 'elrs') return {ok: false, text: 'triklet on dedicated hardware answers, not the receiver written.'};
    if (device.name !== product.device_name) {
        return {ok: false, text: `The receiver answers as "${device.name}", not as ${product.product_name}'s ` +
            `"${product.device_name}".`};
    }
    if (!device.triklet) {
        return {ok: false, text: `The receiver answers as "${device.name}", but as ExpressLRS ${device.version} ` +
            'without triklet: the firmware written is not the one running.'};
    }
    return {ok: true, text: `The receiver runs triklet ${device.triklet} for ${product.product_name}.`};
}
