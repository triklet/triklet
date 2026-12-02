// The wire formats the installation page speaks, with no I/O: the FC's MSP
// reads and CLI output, the CRSF frames an ExpressLRS receiver answers, the
// bridge's maintenance frames, and what a firmware image says about itself.

import {POWER_CYCLE} from './errors.js';

// CRC-8/DVB-S2: CRSF and the maintenance protocol both use it.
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
// In slices: a spread of a whole buffer overflows the argument limit.
export function text(bytes) {
    let s = '';
    for (let i = 0; i < bytes.length; i += 8192) s += String.fromCharCode(...bytes.subarray(i, i + 8192));
    return s;
}
export const hex = (bytes, sep = '') => Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join(sep);

// ---- MSP v1, the FC's identity -------------------------------------------

export const MSP_FC_VARIANT = 2;
export const MSP_FC_VERSION = 3;
export const MSP_BOARD_INFO = 4;

// The only MSP the page sends: requests with no payload, each a read.
export function mspRequest(cmd) {
    return Uint8Array.from([0x24, 0x4d, 0x3c, 0, cmd, cmd]); // $M< len cmd crc(xor)
}

// The first good `$M>` reply to cmd in buf, as its payload, or null.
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

// What differs between the two firmwares the page reads. `functions` is the
// serial function bits; INAV's passthrough takes a frame format as its fourth
// token, so it gets `rxtx`, and Betaflight gets no DTR action, because esptool
// reopens the port and a reset would end the copy loop.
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
// Serial RX is the same bit on both.
const SERIAL_RX = 64;

// MSP_FC_VARIANT names the firmware: "INAV" or "BTFL". The key into FIRMWARES, or null.
export function flavorOf(variant) {
    const v = text(variant).slice(0, 4);
    return Object.keys(FIRMWARES).find((k) => FIRMWARES[k].variant === v) || null;
}

// ---- the CLI ----------------------------------------------------------------

// Every line the page may send the CLI. The page reads the flight controller
// and never changes it: no `set`, no `save`, no `serial` with arguments. `exit`
// leaves the CLI by rebooting, which changes nothing, and is sent only when
// the user gives up before passthrough.
const CLI_ALLOWED = [
    /^#$/,
    /^serial$/,
    /^serialpassthrough (\d+|UART\d+|SOFTSERIAL\d+) \d+( rxtx)?$/,
    /^exit$/,
];

export function cliAllowed(line) {
    return CLI_ALLOWED.some((re) => re.test(line));
}

// Betaflight prints a function's port as a name since 2025.12 (UART1, VCP);
// INAV and every earlier Betaflight print the identifier (0, 20).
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

// `serial`'s rows: identifier, the name as printed, function mask, MSP rate.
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

// Whether a port may carry the passthrough, and if not, what the user does
// about it. A ready port carries no function and its MSP rate field is
// 115200. A port with a function is already open, and INAV forwards it at its
// configured rate, not the one passthrough asks for; a port with Serial RX is
// the aircraft's receiver.
// The USB port is the page's own link and is never ready. The text says what
// is wrong and how the user puts it right: the Configurator needs the port the
// page holds, so the fix starts with Cancel.
const fix = (what) => `Press Cancel, then in the Configurator's Ports tab ${what}, Save and Reboot, close the ` +
    'Configurator, and press Connect again.';

export function portProblem(row, flavor) {
    if (row.ident === VCP) return `${row.name} is the USB port the page is connected through.`;
    if (row.mask) {
        const names = functionNames(row.mask, flavor).join(' and ');
        const rx = row.mask & SERIAL_RX ? ' Serial RX usually means the aircraft\'s receiver is on this UART: if the ' +
            'bridge is wired to another UART, choose that one instead.' : '';
        return `${row.name} has ${names} on, and the page can only reach the bridge through a UART with no ` +
            `function.${rx} To use ${row.name}: ${fix(`turn ${names} off on ${row.name}`)}`;
    }
    if (row.mspBaud !== MSP_RATE) {
        return `${row.name}'s MSP rate is ${row.mspBaud}, and the page needs it at ${MSP_RATE}. ` +
            fix(`set ${row.name}'s MSP rate to ${MSP_RATE} (leave MSP itself off)`);
    }
    return null;
}

// Why passthrough may not open on ident, from the map the FC listed, or null.
export function passthroughRefusal(rows, ident, flavor) {
    const row = rows.find((r) => r.ident === ident);
    const problem = row ? portProblem(row, flavor) : `The flight controller listed no port ${ident}.`;
    return problem && `Passthrough was not opened on ${row ? row.name : `port ${ident}`}: ${problem}`;
}

// The passthrough line for a port. Numeric first: a name degrades to port 0 on
// INAV 8.0.1 and Betaflight 4.5.3; Betaflight 2025.12 refuses the number and
// takes the name.
export function passthroughLines(ident, baud, flavor) {
    const tail = FIRMWARES[flavor].passthroughTail;
    return [`serialpassthrough ${ident} ${baud}${tail}`, `serialpassthrough ${identName(ident)} ${baud}${tail}`];
}

// What the FC said to a passthrough line: started on which port at which rate,
// refused the form, or neither. Betaflight 4.5.3 prints "Port1: N" and
// "Port1 opened, baud = B."; INAV 8.0.1 prints "Port N opened, baud = B." and
// "Forwarding data to N, power cycle to exit." (both cli.c).
export function passthroughEcho(out) {
    if (out.includes('Invalid port')) return {kind: 'invalid'};
    if (!out.includes('Forwarding')) return {kind: 'none'};
    const port = /^Port1: *(\d+)/m.exec(out) || /Forwarding data to (\d+)/.exec(out);
    const baud = /opened, (?:default )?baud = (\d+)/.exec(out);
    return {kind: 'started', port: port ? Number(port[1]) : null, baud: baud ? Number(baud[1]) : null,
            alreadyOpen: out.includes('already open')};
}

// Whether a started echo proves the bytes go to ident at baud: null when it
// does, otherwise {problem, advice}. With no proof, nothing is sent on, and
// the FC is left forwarding.
export function echoProblem(echo, ident, baud, out) {
    if (echo.port !== ident) {
        return {problem: echo.port === null
            ? `The flight controller started passthrough but did not say which port: ${out.trim()}. ` +
              'Nothing was sent to it.'
            : `Asked for port ${ident}, the flight controller opened port ${echo.port}. Nothing was sent to it.`,
        advice: POWER_CYCLE + ' Then report this, with the log: the port form was misread.'};
    }
    if (echo.alreadyOpen) {
        return {problem: 'The flight controller says the port was already open, so it keeps that port\'s own ' +
            'rate. Nothing was sent to it.',
        advice: 'Turn every function off on the bridge\'s port in the Ports tab, Save and Reboot. ' + POWER_CYCLE};
    }
    if (echo.baud !== null && echo.baud !== baud) {
        return {problem: `The flight controller opened the port at ${echo.baud}, not ${baud}. Nothing was sent to it.`,
            advice: POWER_CYCLE};
    }
    return null;
}

// ---- CRSF, an ExpressLRS receiver -------------------------------------------

// A frame to the receiver (0xEC): the length counts type..crc, the crc covers
// type..payload.
export function crsfFrame(payload) {
    return Uint8Array.from([0xec, payload.length + 1, ...payload, crc8(payload)]);
}

// A device ping from the FC's address; ExpressLRS answers DEVICE_INFO (0x29).
export const CRSF_PING = crsfFrame([0x28, 0xec, 0xc8]);

// The serial-update trigger, upstream's bootloader.get_init_seq('CRSF',
// 'ESP82'), and the ROM training burst upstream sends before it.
export const CRSF_BL_TRIGGER = crsfFrame([0x32, ...ascii('blESP82')]);
export const ROM_TRAINING = Uint8Array.from([0x07, 0x07, 0x12, 0x20, ...new Array(32).fill(0x55)]);

// The first good DEVICE_INFO in buf: device_name and software version.
export function deviceInfo(buf) {
    for (let i = 0; i + 3 < buf.length; i++) {
        const size = buf[i + 1];
        if (buf[i + 2] !== 0x29 || size < 4 || i + 2 + size > buf.length) continue;
        const frame = buf.subarray(i + 2, i + 2 + size);
        if (crc8(frame.subarray(0, -1)) !== frame[frame.length - 1]) continue;
        const body = frame.slice(3, -1);
        const end = body.indexOf(0);
        if (end < 0 || body.length < end + 1 + 12) continue;
        const sw = body.slice(end + 9, end + 13);
        return {name: text(body.slice(0, end)), version: `${sw[1]}.${sw[2]}.${sw[3]}`};
    }
    return null;
}

// The receiver's stub has carried the serial update since ExpressLRS 3.1.0.
export const ELRS_MIN_VERSION = [3, 1, 0];

export function versionAtLeast(version, floor) {
    const v = version.split('.').map(Number);
    for (let i = 0; i < floor.length; i++) {
        if ((v[i] || 0) !== floor[i]) return (v[i] || 0) > floor[i];
    }
    return true;
}

// The trigger's answer is the receiver printing a target name: that name,
// printable, or null. The stub prints it as a line (upstream reads it with
// readline) and it arrives in pieces, so only a whole line is taken.
export function triggerName(bytes) {
    const line = text(bytes).split('\n').slice(0, -1).find((l) => l.includes('ESP') || l.includes('_RX'));
    return line === undefined ? null : line.replace(/[^\x20-\x7e]+/g, ' ').trim();
}

// ---- the bridge's maintenance protocol --------------------------------------

const MAINT_MAGIC = [0xa5, 0x43, 0x42, 0x4d]; // A5 'C' 'B' 'M'
const MAINT_VERSION = 1;
const MAINT_REPLY = 0x80;
const MAINT_MAX_PAYLOAD = 32;
const MAINT_INFO_BENCH = 0x01;
const MAINT_INFO_HEALTH = 0x02; // five bytes of reset reason and heap before the name
const MAINT_INFO_HEALTH_LEN = 5;
export const MAINT_GET_INFO = 0x02;

export function maintRequest(verb, payload = []) {
    const body = [...MAINT_MAGIC, MAINT_VERSION, payload.length, verb, ...payload];
    return Uint8Array.from([...body, crc8(body)]);
}

// The first good reply to verb in buf, as its payload, or null.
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

// GET_INFO: protocol version, flags, the health fields where the health flag
// is set (an older image sends none), then the image's name, cut to fit the payload.
export function bridgeInfo(payload) {
    if (payload.length < 2) return null;
    const nameAt = 2 + (payload[1] & MAINT_INFO_HEALTH ? MAINT_INFO_HEALTH_LEN : 0);
    if (payload.length < nameAt) return null;
    return {bench: Boolean(payload[1] & MAINT_INFO_BENCH), image: text(payload.slice(nameAt))};
}

// ---- a firmware image -------------------------------------------------------

// The ESP image header's chip id (byte 12), as esptool-js names the part.
const CHIPS = {0: 'ESP32', 2: 'ESP32-S2', 5: 'ESP32-C3', 9: 'ESP32-S3', 12: 'ESP32-C2'};
// The target marker every triklet image carries before its name
// (scripts/target_model.py MARKER_MAGIC).
const TARGET_MARKER = [0xcb, 0xb1, 0xd6, 0xe5];
// A min_spiffs app slot.
const APP_SLOT = 0x1e0000;

export function imageFacts(bytes) {
    if (bytes.length < 16 || bytes[0] !== 0xe9) {
        return {problem: 'This firmware does not start like an ESP32 app image.'};
    }
    if (bytes.length > APP_SLOT) {
        return {problem: `This firmware is ${bytes.length} bytes; an app slot holds ${APP_SLOT}.`};
    }
    const chipId = bytes[12] | (bytes[13] << 8);
    const chip = CHIPS[chipId];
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

// ---- matching a device to an image ------------------------------------------

// Whether a running bridge runs the image named `name`: the name begins with
// the bytes GET_INFO carried.
export const runsImage = (device, name) => device.kind === 'bridge' && name.startsWith(device.image);

// Every board the image list serves, with the image made for it, in the order
// the page lists them: by manufacturer, then by product name.
export function manifestBoards(manifest) {
    const boards = manifest.images.flatMap((im) => im.products.map((p) => ({
        ...p, image: im.name, file: im.file, sha256: im.sha256,
        first_install: im.first_install, parts: im.parts || [],
    })));
    const order = (b) => `${b.manufacturer}\u0000${b.product_name}`.toLowerCase();
    return boards.sort((a, b) => order(a).localeCompare(order(b)));
}

// The parts a complete install writes (direct USB, UART), each at its address:
// in address order, none overlapping another, and the board's app among them.
// A list that is not that is refused before anything is fetched.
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

// ---- the page's verdicts, as text the page shows ---------------------------

// The device as the log names it: a bridge by its image.
export function describeDevice(d) {
    return d.kind === 'elrs' ? `ExpressLRS ${d.version}, configured as "${d.name}"`
        : `triklet, running image "${d.image}"${d.bench ? ' (a bench image)' : ''}`;
}

// A bridge by the product names of the boards whose image it runs, from the list.
function servedBy(device, manifest) {
    const boards = manifest
        ? manifestBoards(manifest).filter((b) => runsImage(device, b.image)).map((b) => b.product_name) : [];
    return boards.length ? `triklet for ${boards.join(', ')}` : 'triklet for a board not in the list';
}

// The device as the page shows it: a bridge by the boards it serves, never by
// its image's name.
export function deviceLabel(d, manifest) {
    return d.kind === 'elrs' ? describeDevice(d) : servedBy(d, manifest) + (d.bench ? ' (a bench image)' : '');
}

// Whether the board the user chose, whose image is `target`, may be written to
// a device without the user's override: ok when it is made for the device,
// otherwise why not. An ExpressLRS receiver is held to the board's device name
// (its lua_name: the receiver reports only that name, which several boards may
// share, so the user names the board and the page checks the name); a running
// bridge to the image it runs.
export function imageMatch(device, target, manifest, board) {
    if (device.kind === 'elrs') {
        const ok = board.device_name === device.name;
        return {ok, text: ok
            ? `The receiver is configured as "${device.name}", as ${board.product_name} is.`
            : `The receiver is configured as "${device.name}", but ${board.product_name} is ` +
                (board.device_name ? `configured as "${board.device_name}"` : 'not in the device list') +
                '. Check that you chose the right board.'};
    }
    return runsImage(device, target)
        ? {ok: true, text: `The bridge runs triklet for ${board.product_name}.`}
        : {ok: false, text: `The bridge runs ${servedBy(device, manifest)}, not for ${board.product_name}.`};
}

// The one verdict on the device that answers after a write, in the same
// session or after a power cycle: ok when it runs the image written.
export function writeVerdict(device, written) {
    if (runsImage(device, written)) {
        return {ok: true, text: 'triklet is written and running: the bridge answers with the new firmware.'};
    }
    return {ok: false, text: device.kind === 'bridge'
        ? 'The bridge answers, but with other firmware than the one written.'
        : `The device still answers as ExpressLRS ("${device.name}"): the new image did not boot.`};
}

// The port the list selects for the user to confirm: prefer (a verify's
// port) when it is ready, otherwise the first ready port, otherwise none. A
// port with any function on is never ready, so never the default.
export function defaultPort(rows, flavor, prefer = null) {
    const ready = rows.filter((r) => !portProblem(r, flavor)).map((r) => r.ident);
    if (prefer !== null && ready.includes(prefer)) return prefer;
    return ready.length ? ready[0] : null;
}
