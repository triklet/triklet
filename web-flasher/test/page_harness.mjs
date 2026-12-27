import {readFileSync} from 'node:fs';

import {FORMAT} from '../js/assemble.js';
import {productImage} from '../js/integrated.js';
import {
    MSP_BOARD_INFO, MSP_FC_VARIANT, MSP_FC_VERSION, baseName, crc8, maintRequest, text,
} from '../js/protocol.js';

const VOID = new Set(['meta', 'link', 'input', 'br', 'img', 'hr']);

class El {
    constructor(doc, tag, attrs = {}) {
        this.ownerDocument = doc;
        this.tagName = tag.toUpperCase();
        this.attrs = {...attrs};
        this.children = [];
        this.parentNode = null;
        this._text = '';
        this.hidden = 'hidden' in attrs;
        this.disabled = 'disabled' in attrs;
        this.checked = 'checked' in attrs;
        this._value = attrs.value;
        this.dataset = {};
        for (const [k, v] of Object.entries(attrs)) {
            if (k.startsWith('data-')) this.dataset[k.slice(5).replace(/-(\w)/g, (_, c) => c.toUpperCase())] = v;
        }
        this.className = attrs.class || '';
        this.onclick = null;
        this.onchange = null;
    }

    get id() { return this.attrs.id || ''; }
    get classList() {
        const el = this;
        return {contains: (c) => el.className.split(/\s+/).includes(c)};
    }

    getAttribute(k) { return k in this.attrs ? this.attrs[k] : null; }
    setAttribute(k, v) { this.attrs[k] = String(v); }
    removeAttribute(k) { delete this.attrs[k]; }
    hasAttribute(k) { return k in this.attrs; }

    get value() {
        if (this.tagName !== 'SELECT') return this._value ?? '';
        const values = this.options.map((o) => o.value);
        return values.includes(this._value) ? this._value : (values[0] ?? '');
    }
    set value(v) { this._value = String(v); }
    get options() { return this.children.flatMap((c) => (c.tagName === 'OPTGROUP' ? c.children : [c])); }

    get textContent() { return this._text + this.children.map((c) => c.textContent).join(''); }
    set textContent(s) {
        this.children.forEach((c) => { c.parentNode = null; });
        this.children = [];
        this._text = String(s);
    }

    appendChild(c) {
        if (c.parentNode) c.parentNode.children.splice(c.parentNode.children.indexOf(c), 1);
        c.parentNode = this;
        this.children.push(c);
        return c;
    }
    append(...nodes) { for (const n of nodes) this.appendChild(n); }
    replaceChildren(...nodes) {
        this.children.forEach((c) => { c.parentNode = null; });
        this.children = [];
        this._text = '';
        if (this.tagName === 'SELECT') this._value = undefined;
        for (const n of nodes) this.appendChild(n);
    }
    before(node) {
        const p = this.parentNode;
        if (node.parentNode) node.parentNode.children.splice(node.parentNode.children.indexOf(node), 1);
        node.parentNode = p;
        p.children.splice(p.children.indexOf(this), 0, node);
    }

    click() {
        if (this.disabled) return undefined;
        return this.onclick && this.onclick();
    }
    focus() { this.ownerDocument.activeElement = this; }
    scrollIntoView(opts) { this.scrolledInto = opts; }

    *walk() {
        for (const c of this.children) {
            yield c;
            yield* c.walk();
        }
    }
}

function matchesCompound(el, sel) {
    const parts = sel.match(/^[a-z]+|#[\w-]+|\.[\w-]+|\[[^\]]+\]/gi) || [];
    return parts.every((p) => {
        if (p[0] === '#') return el.id === p.slice(1);
        if (p[0] === '.') return el.classList.contains(p.slice(1));
        if (p[0] === '[') {
            const [k, v] = p.slice(1, -1).split('=');
            return v === undefined ? el.hasAttribute(k) : el.getAttribute(k) === v.replace(/['"]/g, '');
        }
        return el.tagName === p.toUpperCase();
    });
}

function matches(el, selector) {
    const chain = selector.trim().split(/\s+/);
    if (!matchesCompound(el, chain[chain.length - 1])) return false;
    let at = el.parentNode;
    for (let k = chain.length - 2; k >= 0; k--) {
        while (at && !matchesCompound(at, chain[k])) at = at.parentNode;
        if (!at) return false;
        at = at.parentNode;
    }
    return true;
}

export function pageDocument() {
    const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8')
        .replace(/<script\b[^>]*>[\s\S]*?<\/script>/g, '')
        .replace(/<svg\b[\s\S]*?<\/svg>/g, '')
        .replace(/<!--[\s\S]*?-->/g, '');
    const doc = {activeElement: null};
    const root = new El(doc, 'html');
    const stack = [root];
    const re = /<(\/?)([a-zA-Z][\w-]*)([^>]*?)(\/?)>|([^<]+)/g;
    for (let m; (m = re.exec(html));) {
        if (m[5] !== undefined) {
            const top = stack[stack.length - 1];
            if (m[5].trim()) {
                const t = new El(doc, '#text');
                t._text = m[5].replace(/\s+/g, ' ');
                top.appendChild(t);
            }
            continue;
        }
        const [, close, tag, rawAttrs, self] = m;
        if (/^!doctype$/i.test(tag) || tag === 'html') continue;
        if (close) {
            while (stack.length > 1 && stack.pop().tagName !== tag.toUpperCase());
            continue;
        }
        const attrs = {};
        for (const a of rawAttrs.matchAll(/([\w-]+)(?:="([^"]*)")?/g)) attrs[a[1]] = a[2] ?? '';
        const el = new El(doc, tag, attrs);
        stack[stack.length - 1].appendChild(el);
        if (!self && !VOID.has(tag.toLowerCase())) stack.push(el);
    }
    const all = () => [...root.walk()];
    Object.assign(doc, {
        documentElement: root,
        createElement: (tag) => new El(doc, tag),
        getElementById: (id) => all().find((e) => e.id === id) || null,
        querySelectorAll: (sel) => all().filter((e) => sel.split(',').some((s) => matches(e, s))),
        querySelector: (sel) => all().find((e) => sel.split(',').some((s) => matches(e, s))) || null,
    });
    return doc;
}

const bytes = (s) => Uint8Array.from(s, (c) => c.charCodeAt(0));

function mspFrame(cmd, payload) {
    let x = payload.length ^ cmd;
    for (const b of payload) x ^= b;
    return Uint8Array.from([0x24, 0x4d, 0x3e, payload.length, cmd, ...payload, x]);
}

export function deviceInfoFrame(name, sw = [0, 4, 1, 0], hw = [0, 0, 0, 0]) {
    const body = [0x29, 0xc8, 0xec, ...bytes(name), 0, 0x45, 0x4c, 0x52, 0x53, ...hw, ...sw, 0x13, 0];
    return Uint8Array.from([0xc8, body.length + 1, ...body, crc8(body)]);
}

export const SERIAL_INAV = 'serial 20 1 115200 115200 0 115200\r\nserial 0 64 115200 115200 0 115200\r\n' +
    'serial 1 0 115200 115200 0 115200\r\n# ';
export const INAV_ECHO = (n) => `Port ${n} opened, baud = 420000.\r\nForwarding data to ${n}, power cycle to exit.\r\n`;

export function fcSession({device, hooks = {}, serial = SERIAL_INAV} = {}) {
    const s = {forwarding: false, hooks, device, lines: []};
    s.respond = (data) => {
        if (s.forwarding) {
            if (data[0] === 0xec && data[2] === 0x28 && hooks.ping) hooks.ping();
            if (data[0] === 0xec && data[2] === 0x32 && hooks.trigger) hooks.trigger();
            return s.device ? s.device(data) : null;
        }
        if (data[0] === 0x24) {
            const cmd = data[4];
            return mspFrame(cmd, {[MSP_FC_VARIANT]: bytes('INAV'), [MSP_FC_VERSION]: [9, 0, 1],
                [MSP_BOARD_INFO]: bytes('MF7A')}[cmd]);
        }
        const line = text(data).trim();
        s.lines.push(line);
        if (line === '#') return bytes('\r\nEntering CLI Mode\r\n# ');
        if (line === 'serial') return bytes(serial);
        const m = /^serialpassthrough (\d+)/.exec(line);
        if (m) {
            s.forwarding = true;
            return bytes(INAV_ECHO(Number(m[1])));
        }
        return null;
    };
    return s;
}

export const elrsDevice = (name, stubTarget = 'UNIFIED_ESP32C3_2400_RX') => (data) => {
    if (data[0] === 0xec && data[2] === 0x28) return deviceInfoFrame(name);
    if (data[0] === 0xec && data[2] === 0x32) return bytes(`${stubTarget}\n`);
    return null;
};

export const bridgeDevice = (image) => (data) =>
    (data[0] === 0xa5 ? maintRequest(0x82, [1, 0, ...bytes(image)]) : null);

export class FakePort {
    constructor(respond) {
        this.respond = respond;
        this.isOpen = false;
        this.opens = 0;
        this.readable = null;
        this.writable = null;
    }

    async open() {
        if (this.isOpen) throw new Error('The port is already open.');
        this.isOpen = true;
        this.opens++;
        this.readable = new ReadableStream({start: (c) => { this.ctl = c; }});
        this.writable = new WritableStream({
            write: (chunk) => {
                const answer = this.respond(Uint8Array.from(chunk));
                if (answer && this.isOpen) setTimeout(() => this.isOpen && this.ctl.enqueue(Uint8Array.from(answer)), 1);
            },
        });
    }

    async close() {
        this.isOpen = false;
        this.readable = null;
        this.writable = null;
    }
}

export async function sha256(data) {
    const d = new Uint8Array(await crypto.subtle.digest('SHA-256', data));
    return Array.from(d, (b) => b.toString(16).padStart(2, '0')).join('');
}

export function fakeImage(target, chipId = 5, fill = 0) {
    const img = new Uint8Array(4096).fill(fill);
    img[0] = 0xe9;
    img[12] = chipId;
    img[13] = 0;
    img.set([0xcb, 0xb1, 0xd6, 0xe5, ...bytes(target), 0], 1000);
    return img;
}

export async function boardList() {
    const a = fakeImage('img_a', 5, 1);
    const b = fakeImage('img_b', 5, 2);
    const files = {'images/a.bin': a, 'images/b.bin': b};
    const manifest = {release: '4.1.0', images: [
        {name: 'img_a', file: 'images/a.bin', sha256: await sha256(a), first_install: 'uart', parts: [],
            products: [{id: 'acme.a', manufacturer: 'Acme', product_name: 'Acme A', device_name: 'Acme A'}]},
        {name: 'img_b', file: 'images/b.bin', sha256: await sha256(b), first_install: 'uart', parts: [],
            products: [{id: 'acme.b', manufacturer: 'Acme', product_name: 'Acme B', device_name: 'Acme B'}]},
    ]};
    return {manifest, files};
}

export async function receiverList() {
    const vectors = JSON.parse(readFileSync(new URL('./assemble_vectors.json', import.meta.url), 'utf8'));
    const c = vectors.cases.find((k) => k.name === 'the release defaults, no phrase');
    const firmware = Uint8Array.from(vectors.firmwares[c.firmware].match(/../g), (b) => parseInt(b, 16));
    firmware[12] = 5;
    const layout = bytes(c.layout_json);
    const fwSha = await sha256(firmware);
    const layoutSha = await sha256(layout);
    const others = [['bootloader.bin', '0x0'], ['partitions.bin', '0x8000'], ['boot_app0.bin', '0xE000']];
    const partBytes = new Map(others.map(([n], k) => [n, new Uint8Array(0x400).fill(k + 1)]));
    const partSha = new Map();
    for (const [n, b] of partBytes) partSha.set(n, await sha256(b));
    const family = (name, variant) => {
        const file = `${name}-${variant}.bin`;
        const parts = others.map(([n, offset]) => ({file: `${name}-${variant}/${n}`, offset, size: 0x400,
            sha256: partSha.get(n)}));
        parts.push({file, offset: '0x10000', size: firmware.length, sha256: fwSha});
        return {name, variant, file, sha256: fwSha, mcu: 'esp32c3', app_slot: 0x1e0000, takes_domain: false,
            target_name: 'UNIFIED_ESP32C3_2400_RX', parts};
    };
    const release = {release: '4.1.0', assembly: FORMAT, default_options: c.options,
        check_discriminator: c.discriminator,
        families: [family('c3-2400', 'FCC'), family('c3-2400', 'LBT'), family('c3-900', 'FCC')], products: []};
    const product = (id, name, fam, variants) => ({id, manufacturer: 'Acme', product_name: name, device_name: name,
        family: fam, prior_target_name: null, upload_methods: ['betaflight', 'uart', 'wifi'],
        layout: {file: `${id}.json`, sha256: layoutSha}, variants});
    release.products = [product('acme.2400', 'Acme 2400 RX', 'c3-2400', ['FCC', 'LBT']),
        product('acme.900', 'Acme 900 RX', 'c3-900', ['FCC'])];
    const files = {};
    for (const f of release.families) {
        for (const p of f.parts) {
            files[`integrated/${p.file}`] = p.file === f.file ? firmware : partBytes.get(baseName(p.file));
        }
    }
    for (const p of release.products) {
        files[`integrated/${p.layout.file}`] = layout;
        p.check = {};
        for (const v of p.variants) {
            const fam = release.families.find((f) => f.name === p.family && f.variant === v);
            const made = productImage({release, product: p, family: fam, firmware, layoutJson: c.layout_json},
                c.options, c.discriminator);
            p.check[v] = {size: made.image.length, sha256: await sha256(made.image)};
        }
        delete p.variants;
    }
    files['integrated/integrated.json'] = {kind: 'triklet-elrs', schema: 1, releases: [release]};
    return {files, firmware};
}

export async function loadPage({serial = null, files = {}, search = '', stored = {}, storageFails = false,
    gate = () => null, secure = true} = {}) {
    const doc = pageDocument();
    const store = new Map(Object.entries(stored));
    const requests = [];
    const nav = {userAgent: 'node', clipboard: {writeText: async () => {}}};
    if (serial) {
        nav.serial = {
            requestPort: async () => { requests.push('request'); return serial(); },
            getPorts: async () => [],
        };
    }
    Object.assign(globalThis, {
        isSecureContext: secure,
        document: doc,
        location: {search},
        localStorage: storageFails ? {
            getItem: () => { throw new Error('the storage is off'); },
            setItem: () => { throw new Error('the storage is off'); },
        } : {
            getItem: (k) => (store.has(k) ? store.get(k) : null),
            setItem: (k, v) => store.set(k, String(v)),
        },
    });
    Object.defineProperty(globalThis, 'navigator', {value: nav, configurable: true, writable: true});
    if (!globalThis.setTimeout.unrefsLong) {
        const plain = globalThis.setTimeout;
        globalThis.setTimeout = Object.assign((f, ms, ...a) => {
            const t = plain(f, ms, ...a);
            if (ms >= 10000 && t.unref) t.unref();
            return t;
        }, {unrefsLong: true});
    }
    globalThis.fetch = async (url) => {
        const path = String(url);
        const held = gate(path);
        if (held) await held;
        if (!(path in files)) return {ok: false, status: 404};
        const body = files[path];
        return body instanceof Uint8Array
            ? {ok: true, status: 200, arrayBuffer: async () => body.slice().buffer}
            : {ok: true, status: 200, json: async () => body};
    };
    const app = await import(`../js/app.js?page=${Math.random()}`);
    return {app, doc, $: (id) => doc.getElementById(id), store, requests};
}

export function shownText(el) {
    if (el.hidden) return '';
    return el._text + el.children.map(shownText).join('');
}

export const until = async (cond, ms = 20000) => {
    const deadline = Date.now() + ms;
    while (!cond()) {
        if (Date.now() > deadline) throw new Error('timed out waiting');
        await new Promise((r) => setTimeout(r, 5));
    }
};
