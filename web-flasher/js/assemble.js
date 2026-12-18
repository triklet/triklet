import {md5hex} from './md5.js';

const PRODUCT_LEN = 128, DEVICE_LEN = 16, OPTIONS_LEN = 512, LAYOUT_LEN = 2048;
const ELRS_PREFIX = Uint8Array.of(0xbe, 0xef, 0xca, 0xfe);

export const FORMAT = 'elrs-unified-1';

const OPTION_ORDER = ['uid', 'wifi-ssid', 'wifi-password', 'wifi-on-interval', 'tlm-interval', 'fan-runtime',
    'is-airport', 'rcvr-uart-baud', 'lock-on-first-connection', 'domain', 'flash-discriminator'];

export class AssemblyError extends Error {}

const utf8 = new TextEncoder();

const SHORT = {'"': '\\"', '\\': '\\\\', '\b': '\\b', '\f': '\\f', '\n': '\\n', '\r': '\\r', '\t': '\\t'};

function quote(s) {
    let out = '"';
    for (let i = 0; i < s.length; i++) {
        const c = s[i], u = s.charCodeAt(i);
        out += SHORT[c] ?? (u >= 0x20 && u <= 0x7e ? c : '\\u' + u.toString(16).padStart(4, '0'));
    }
    return out + '"';
}

export function encode(value) {
    if (value === null || typeof value === 'boolean') return String(value);
    if (typeof value === 'string') return quote(value);
    if (typeof value === 'number') {
        if (!Number.isSafeInteger(value)) throw new AssemblyError(`${value} is not an integer`);
        return String(value);
    }
    if (Array.isArray(value)) return '[' + value.map(encode).join(', ') + ']';
    if (typeof value === 'object') return '{' + Object.keys(value).map((k) => quote(k) + ': ' + encode(value[k])).join(', ') + '}';
    throw new AssemblyError(`a ${typeof value} has no JSON form`);
}

const DECIMAL = /^\p{Nd}+$/u;

function decimal(part) {
    if (!DECIMAL.test(part)) return -1;
    let n = 0;
    for (const ch of part) {
        const cp = ch.codePointAt(0);
        let start = cp;
        while (DECIMAL.test(String.fromCodePoint(start - 1))) start--;
        n = n * 10 + (cp - start) % 10;
    }
    return n;
}

export function uid(phrase) {
    const parts = phrase.split(',').map(decimal);
    if (parts.length >= 4 && parts.length <= 6 && parts.every((p) => p >= 0 && p < 256)) {
        return [...Array(6 - parts.length).fill(0), ...parts];
    }
    const digest = md5hex(utf8.encode(`-DMY_BINDING_PHRASE="${phrase}"`));
    return Array.from({length: 6}, (_, i) => parseInt(digest.slice(2 * i, 2 * i + 2), 16));
}

export function firmwareEnd(data) {
    if (data.length < 24) throw new AssemblyError(`the firmware is ${data.length} bytes, shorter than an image header`);
    if (data[0] !== 0xe9) throw new AssemblyError('the firmware does not start with the ESP image magic');
    const segments = data[1];
    if (segments === 2) throw new AssemblyError('the firmware has two segments, an ESP8285 image');
    const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
    let pos = 24;
    for (let i = 0; i < segments; i++) {
        if (pos + 8 > data.length) throw new AssemblyError('the firmware ends inside its segment table');
        pos += 8 + view.getUint32(pos + 4, true);
    }
    if (pos > data.length) throw new AssemblyError('the firmware ends inside its last segment');
    return ((pos + 16) & ~15) + 32;
}

export function optionsJson(options, discriminator) {
    const unknown = Object.keys(options).filter((k) => !OPTION_ORDER.includes(k)).sort();
    if (unknown.length) throw new AssemblyError(`option(s) ${unknown.join(', ')} are not ones ExpressLRS reads`);
    if (!Number.isInteger(discriminator) || discriminator < 1 || discriminator >= 2 ** 32) {
        throw new AssemblyError(`the flash discriminator ${discriminator} is not in 1..2^32-1`);
    }
    const ordered = {};
    for (const k of OPTION_ORDER) if (k in options) ordered[k] = options[k];
    ordered['flash-discriminator'] = discriminator;
    return encode(ordered);
}

function field(text, width, what, truncate) {
    const raw = utf8.encode(text);
    if (raw.length > width && !truncate) throw new AssemblyError(`the ${what} is ${raw.length} bytes, over its ${width}`);
    const out = new Uint8Array(width);
    out.set(raw.subarray(0, width));
    return out;
}

export function assemble({firmware, productName, deviceName, options, layoutJson, discriminator = 1,
    priorTargetName = null}) {
    const end = firmwareEnd(firmware);
    const parts = [
        field(productName, PRODUCT_LEN, 'product name', true),
        field(deviceName, DEVICE_LEN, 'device name', true),
        field(optionsJson(options, discriminator), OPTIONS_LEN, 'options JSON', false),
        field(layoutJson, LAYOUT_LEN, 'layout JSON', false),
    ];
    if (priorTargetName) parts.push(ELRS_PREFIX, utf8.encode(priorTargetName.toUpperCase()), Uint8Array.of(0));
    const out = new Uint8Array(Math.max(firmware.length, end + parts.reduce((n, p) => n + p.length, 0)));
    out.set(firmware);
    let at = end;
    for (const p of parts) {
        out.set(p, at);
        at += p.length;
    }
    return out;
}
