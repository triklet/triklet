import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {test} from 'node:test';

import {StepError} from '../js/errors.js';
import {FlightController} from '../js/fc.js';
import {awaitBridge, identifyDevice} from '../js/device.js';
import {Link} from '../js/link.js';
import {md5hex} from '../js/md5.js';
import {
    CRSF_BL_TRIGGER, CRSF_PING, MSP_BOARD_INFO, MSP_FC_VARIANT, MSP_FC_VERSION, cliAllowed, crc8, crsfFrame,
    bridgeInfo, defaultPort, describeDevice, deviceInfo, deviceLabel, echoProblem, imageFacts, imageMatch, manifestBoards, maintReply, maintRequest, runsImage, mspReply, mspRequest,
    parseSerialMap, passthroughEcho, passthroughLines, portProblem, text, triggerName, partsLayout, versionAtLeast,
    writeVerdict, BRIDGE, INTEGRATED, fcWarning, receiverMatch, receiverVerdict, stubMatch,
} from '../js/protocol.js';

const bytes = (s) => Uint8Array.from(s, (c) => c.charCodeAt(0));

test('CRSF_PING and CRSF_BL_TRIGGER match upstream\'s sequences', () => {
    assert.deepEqual([...CRSF_PING], [0xec, 0x04, 0x28, 0xec, 0xc8, crc8([0x28, 0xec, 0xc8])]);
    assert.deepEqual([...CRSF_BL_TRIGGER].slice(0, 5), [0xec, 0x09, 0x32, 0x62, 0x6c]);
    assert.equal(CRSF_BL_TRIGGER[CRSF_BL_TRIGGER.length - 1], 0x1a);
    assert.deepEqual([...maintRequest(0x02)].slice(0, 7), [0xa5, 0x43, 0x42, 0x4d, 1, 0, 2]);
    assert.deepEqual([...mspRequest(MSP_FC_VARIANT)], [0x24, 0x4d, 0x3c, 0, 2, 2]);
});

test('MSP replies are read by command and checksum', () => {
    const payload = bytes('INAV');
    let x = payload.length ^ MSP_FC_VARIANT;
    for (const b of payload) x ^= b;
    const reply = Uint8Array.from([0x24, 0x4d, 0x3e, payload.length, MSP_FC_VARIANT, ...payload, x]);
    assert.equal(text(mspReply(Uint8Array.from([0, 1, ...reply]), MSP_FC_VARIANT)), 'INAV');
    reply[reply.length - 1] ^= 1;
    assert.equal(mspReply(reply, MSP_FC_VARIANT), null);
});

test('the CLI allowlist admits reads and passthrough only', () => {
    for (const ok of ['#', 'serial', 'serialpassthrough 1 420000 rxtx', 'serialpassthrough UART2 420000', 'exit']) {
        assert.ok(cliAllowed(ok), ok);
    }
    for (const no of ['save', 'set serialrx_provider = CRSF', 'serial 1 64 115200 57600 0 115200', 'defaults',
        'serialpassthrough 1 420000 rxtx reset', 'get serialrx_provider', 'feature RX_SERIAL', '']) {
        assert.ok(!cliAllowed(no), no);
    }
});

const SERIAL_INAV = 'serial 20 1 115200 115200 0 115200\r\nserial 0 64 115200 115200 0 115200\r\n' +
    'serial 1 0 115200 115200 0 115200\r\nserial 2 1 57600 115200 0 115200\r\n# ';
const SERIAL_BF = 'serial VCP 1 115200 57600 0 115200\r\nserial UART1 64 115200 57600 0 115200\r\n' +
    'serial UART2 0 230400 57600 0 115200\r\n# ';

test('serial maps parse both print forms', () => {
    assert.deepEqual(parseSerialMap(SERIAL_INAV).map((r) => [r.ident, r.name, r.mask, r.mspBaud]),
        [[20, 'VCP', 1, 115200], [0, 'UART1', 64, 115200], [1, 'UART2', 0, 115200], [2, 'UART3', 1, 57600]]);
    assert.deepEqual(parseSerialMap(SERIAL_BF).map((r) => r.ident), [20, 0, 1]);
});

test('only a port with no function at 115200 may be picked', () => {
    const rows = parseSerialMap(SERIAL_INAV);
    assert.match(portProblem(rows[0], 'inav'), /USB port/);
    assert.match(portProblem(rows[1], 'inav'), /Serial RX.*aircraft's receiver/);
    assert.equal(portProblem(rows[2], 'inav'), null);
    assert.match(portProblem(rows[3], 'inav'), /UART3 has MSP on.*Press Cancel.*turn MSP off on UART3.*Connect again/);
    assert.match(portProblem(parseSerialMap(SERIAL_BF)[2], 'bf'), /MSP rate is 230400/);
});

const INAV_ECHO = (n) => `Port ${n} opened, baud = 420000.
Forwarding data to ${n}, power cycle to exit.
`;
const BF_ECHO = (n) =>
    `Port1: ${n} 
Port2: 20 
Port1 opened, baud = 420000.
Forwarding, power cycle to exit.
`;

const BF2025_ECHO = 'serialpassthrough UART2 420000\r\nPort1: UART2\r\nPort2: VCP\r\n' +
    'Port1 is already open, new baud = 420000.\r\nPort1: Callback removed\r\nForwarding, power cycle to exit.\r\n';

test('passthrough is numeric first, and the echo names the port', () => {
    assert.deepEqual(passthroughLines(1, 420000, 'inav'),
        ['serialpassthrough 1 420000 rxtx', 'serialpassthrough UART2 420000 rxtx']);
    assert.deepEqual(passthroughLines(1, 420000, 'bf'), ['serialpassthrough 1 420000', 'serialpassthrough UART2 420000']);
    assert.deepEqual(passthroughEcho(INAV_ECHO(1)), {kind: 'started', ports: [1, 1], baud: 420000, alreadyOpen: false});
    assert.deepEqual(passthroughEcho(BF_ECHO(0)), {kind: 'started', ports: [0], baud: 420000, alreadyOpen: false});
    assert.equal(passthroughEcho('Invalid port1 1\r\n').kind, 'invalid');
    assert.ok(passthroughEcho('Port 1 already open.\r\nForwarding data to 1, power cycle to exit.\r\n').alreadyOpen);
    assert.deepEqual(passthroughEcho('Forwarding, power cycle to exit.\r\n').ports, []);
    assert.deepEqual(passthroughEcho('Port 0 already open.\r\n'), {kind: 'started', ports: [0], baud: null, alreadyOpen: true});
    assert.deepEqual(passthroughEcho(BF2025_ECHO), {kind: 'started', ports: [1], baud: 420000, alreadyOpen: false});
});

test('only an echo naming the port and rate asked for is proof', () => {
    const started = (o) => ({kind: 'started', ports: [1], baud: 420000, alreadyOpen: false, ...o});
    assert.equal(echoProblem(started({}), 1, 420000, ''), null);
    assert.equal(echoProblem(started({baud: null}), 1, 420000, ''), null);
    assert.match(echoProblem(started({ports: [0]}), 1, 420000, '').problem, /opened port 0/);
    assert.match(echoProblem(started({ports: [1, 0]}), 1, 420000, '').problem, /opened port 0/);
    assert.match(echoProblem(started({ports: []}), 1, 420000, '').problem, /did not say which port/);
    assert.match(echoProblem(started({alreadyOpen: true}), 1, 420000, '').problem, /already open/);
    assert.match(echoProblem(started({baud: 115200}), 1, 420000, '').problem, /at 115200, not 420000/);
});

class FakeFc {
    constructor(serialOut, echo) {
        this.buf = [];
        this.sent = [];
        this.serialOut = serialOut;
        this.echo = echo;
    }

    push(s) { for (const b of typeof s === 'string' ? bytes(s) : s) this.buf.push(b); }

    async write(data) {
        this.sent.push(Uint8Array.from(data));
        if (data[0] === 0x24) {
            const cmd = data[4];
            const payload = {[MSP_FC_VARIANT]: bytes('INAV'), [MSP_FC_VERSION]: [8, 0, 1],
                [MSP_BOARD_INFO]: bytes('MF7A')}[cmd];
            let x = payload.length ^ cmd;
            for (const b of payload) x ^= b;
            this.push(Uint8Array.from([0x24, 0x4d, 0x3e, payload.length, cmd, ...payload, x]));
            return;
        }
        const line = text(data).trim();
        if (line === '#') this.push('\r\nEntering CLI Mode\r\n# ');
        else if (line === 'serial') this.push(this.serialOut);
        else if (line.startsWith('serialpassthrough')) this.push(this.echo(line));
    }

    clear() { this.buf = []; }

    async until(ms, parse) { return parse(await this.collect(ms)); }

    async collect(ms, done = () => false) {
        const got = Uint8Array.from(this.buf);
        this.buf = [];
        void done;
        return got;
    }
}

function assertReadOnly(fc) {
    for (const data of fc.sent) {
        if (data[0] === 0x24) {
            assert.equal(data.length, 6, 'an MSP request carries no payload');
            assert.ok([MSP_FC_VARIANT, MSP_FC_VERSION, MSP_BOARD_INFO].includes(data[4]), `MSP ${data[4]}`);
        } else {
            assert.ok(cliAllowed(text(data).replace(/\n$/, '')), `CLI "${text(data)}"`);
        }
    }
}

test('a whole session sends the FC nothing outside the allowlist', async () => {
    const link = new FakeFc(SERIAL_INAV, () => INAV_ECHO(1));
    const fc = new FlightController(link);
    assert.deepEqual(await fc.identify(), {firmware: 'INAV', version: '8.0.1', board: 'MF7A'});
    await fc.enterCli();
    await fc.serialMap();
    assert.equal(fc.ports.length, 4);
    assert.match(await fc.passthrough(1, 420000), /confirmed by the FC: port 1 at 420000/);
    assertReadOnly(link);
    await assert.rejects(fc.cli('save'), /refusing/);
    assert.ok(!link.sent.some((d) => text(d).startsWith('save')));
});

test('a wrong port echo stops before the receiver hears a byte', async () => {
    const link = new FakeFc(SERIAL_INAV, () => INAV_ECHO(0));
    const fc = new FlightController(link);
    await fc.identify();
    await fc.enterCli();
    await fc.serialMap();
    await assert.rejects(fc.passthrough(1, 420000), (e) => e instanceof StepError && /opened port 0/.test(e.message));
});

test('Betaflight 2025.12 refuses the number and gets the name', async () => {
    const ready = SERIAL_BF.replace('UART2 0 230400', 'UART2 0 115200');
    const link = new FakeFc(ready, (l) => (/ 1 /.test(l) ? 'Invalid port1 1\r\n# ' : BF_ECHO(1)));
    const fc = new FlightController(link);
    fc.flavor = 'bf';
    await fc.enterCli();
    await fc.serialMap();
    await fc.passthrough(1, 420000);
    assert.deepEqual(link.sent.slice(-2).map((d) => text(d).trim()),
        ['serialpassthrough 1 420000', 'serialpassthrough UART2 420000']);
    assertReadOnly(link);
});

function deviceInfoFrame(name, sw, hw = [0, 0, 0, 0]) {
    const body = [0x29, 0xc8, 0xec, ...bytes(name), 0, 0x45, 0x4c, 0x52, 0x53, ...hw, ...sw, 0x13, 0];
    return Uint8Array.from([0xc8, body.length + 1, ...body, crc8(body)]);
}

test('DEVICE_INFO names an ExpressLRS receiver and its version', () => {
    const frame = deviceInfoFrame('BFPV SuperD 2G4', [0, 4, 1, 0]);
    assert.deepEqual(deviceInfo(Uint8Array.from([0x00, 0xff, ...frame])),
        {name: 'BFPV SuperD 2G4', version: '4.1.0', triklet: null});
    assert.ok(versionAtLeast('4.1.0', [3, 1, 0]) && versionAtLeast('3.1.0', [3, 1, 0]));
    assert.ok(!versionAtLeast('3.0.2', [3, 1, 0]));
});

const infoReply = (image) => maintRequest(0x82, [1, 0, ...bytes(image)]);

function deviceFake(answer) {
    const fake = new FakeFc('', () => '');
    fake.write = async (d) => {
        fake.sent.push(Uint8Array.from(d));
        const reply = answer(d);
        if (reply) fake.push(reply);
    };
    return fake;
}
const elrsFake = (name) => deviceFake((d) => d[0] === 0xec && d[2] === 0x28 && deviceInfoFrame(name, [0, 4, 1, 0]));
const bridgeFake = (image) => deviceFake((d) => d[0] === 0xa5 && infoReply(image));
const silentFake = () => deviceFake(() => null);

test('a passthrough left open is named, and nothing goes through it', async () => {
    const elrs = elrsFake('BFPV SuperD 2G4');
    await assert.rejects(new FlightController(elrs).identify(),
        (e) => e instanceof StepError && /still in passthrough/.test(e.message));
    assert.ok(elrs.sent.every((d) => d[0] !== 0xec || d[2] === 0x28), 'only the device ping, never the trigger');

    await assert.rejects(new FlightController(bridgeFake('generic_2400_t')).identify(), /still in passthrough/);
    await assert.rejects(new FlightController(silentFake()).identify(), /did not answer MSP/);
});

test('a device is identified by the protocol that answers', async () => {
    assert.deepEqual(await identifyDevice(elrsFake('BK RR2 RX'), () => {}), {kind: 'elrs', name: 'BK RR2 RX', version: '4.1.0', triklet: null});
    assert.deepEqual(await identifyDevice(bridgeFake('generic_c3_lr1'), () => {}),
        {kind: 'bridge', image: 'generic_c3_lr1', bench: false});
    await assert.rejects(identifyDevice(silentFake(), () => {}), (e) => e instanceof StepError && /Nothing answered/.test(e.message));
});

test('after the write, the new image is asked until it answers', async () => {
    const booting = new FakeFc('', () => '');
    let probes = 0;
    booting.write = async (d) => {
        if (d[0] !== 0xa5 || ++probes < 3) return;
        booting.push(infoReply('generic_c3_lr1'));
    };
    assert.deepEqual(await awaitBridge(booting, () => {}, 5000), {kind: 'bridge', image: 'generic_c3_lr1', bench: false});
    assert.equal(probes, 3);

    assert.equal(await awaitBridge(silentFake(), () => {}, 100), null);
});

test('GET_INFO names the image after the health fields where the image sends them', () => {
    const info = (b) => bridgeInfo(Uint8Array.from(b));
    assert.deepEqual(info([1, 2, 6, 0x23, 0x01, 0x45, 0, ...bytes('generic_c3_lr1')]), {bench: false, image: 'generic_c3_lr1'});
    assert.deepEqual(info([1, 1, ...bytes('generic_c3_lr1')]), {bench: true, image: 'generic_c3_lr1'});
    assert.equal(info([1, 2, 6, 0]), null);
    assert.equal(maintReply(maintRequest(0x82, [1, 2, 6, 0, 0, 0, 0, ...bytes('x'.repeat(25))]), 0x02).length, 32);
});

test('maintenance replies need the reply bit and the crc', () => {
    const payload = [1, 1, ...bytes('x')];
    const reply = maintRequest(0x82, payload);
    assert.deepEqual([...maintReply(reply, 0x02)], payload);
    reply[reply.length - 1] ^= 1;
    assert.equal(maintReply(reply, 0x02), null);
    assert.equal(maintReply(maintRequest(0x02), 0x02), null);
});

function fakeImage(target, chipId = 0) {
    const img = new Uint8Array(4096);
    img[0] = 0xe9;
    img[12] = chipId;
    img.set([0xcb, 0xb1, 0xd6, 0xe5, ...bytes(target), 0], 1000);
    return img;
}

test('an image names its chip and its target', () => {
    assert.deepEqual(imageFacts(fakeImage('generic_c3_lr1121_ac77', 5)),
        {chip: 'ESP32-C3', target: 'generic_c3_lr1121_ac77', size: 4096});
    assert.match(imageFacts(new Uint8Array(100)).problem, /ESP32 app image/);
    const noMarker = fakeImage('x');
    noMarker.fill(0, 1000, 1010);
    assert.match(imageFacts(noMarker).problem, /no triklet target marker/);
});

test('a bridge runs an image when the name begins with what GET_INFO carried', () => {
    const rr2 = 'generic_c3_lr1121_ac77';
    assert.equal(runsImage({kind: 'bridge', image: 'generic_c3_lr1'}, rr2), true);
    assert.equal(runsImage({kind: 'bridge', image: 'generic_2400_t'}, rr2), false);
    assert.equal(runsImage({kind: 'elrs', name: 'generic_c3_lr1'}, rr2), false);
});

test('boards come from the image list by manufacturer, and a chosen board holds the receiver to its name', () => {
    const manifest = {images: [
        {name: 'c3', file: 'images/c3.bin', sha256: 'c3sha', products: [{id: 'b.x', manufacturer: 'BAYCKRC', product_name: 'BAYCKRC RR2', device_name: 'BK RR2 RX'},
            {id: 'a.y', manufacturer: 'Anyleaf', product_name: 'Anyleaf Y', device_name: 'SHARED'}]},
        {name: 'd4', file: 'images/d4.bin', sha256: 'd4sha', products: [{id: 'a.x', manufacturer: 'Anyleaf', product_name: 'Anyleaf X', device_name: 'SHARED'}]},
    ]};
    assert.deepEqual(manifestBoards(manifest).map((b) => [b.id, b.image]), [['a.x', 'd4'], ['a.y', 'c3'], ['b.x', 'c3']]);
    const [x, y] = manifestBoards(manifest);
    assert.deepEqual([y.file, y.sha256], ['images/c3.bin', 'c3sha'], 'a board carries its image');
    assert.equal(imageMatch({kind: 'elrs', name: 'SHARED'}, 'd4', manifest, x).ok, true);
    const wrong = imageMatch({kind: 'elrs', name: 'BK RR2 RX'}, 'c3', manifest, y);
    assert.equal(wrong.ok, false, 'the chosen board, not any board on its image, holds the name');
    assert.match(wrong.text, /"BK RR2 RX", but Anyleaf Y is configured as "SHARED"/);
    assert.equal(imageMatch({kind: 'bridge', image: 'c3'}, 'c3', manifest, y).ok, true, 'a bridge: its image');
    assert.equal(imageMatch({kind: 'bridge', image: 'd4'}, 'c3', manifest, y).text,
        'The bridge runs triklet for Anyleaf X, not for Anyleaf Y.');
    assert.equal(deviceLabel({kind: 'bridge', image: 'c3'}, manifest), 'triklet for Anyleaf Y, BAYCKRC RR2');
    assert.equal(deviceLabel({kind: 'elrs', name: 'SHARED', version: '4.1.0'}, manifest),
        'ExpressLRS 4.1.0, configured as "SHARED"');
});

test('a board first installed over USB carries its parts, and they are laid out before any is fetched', () => {
    const part = (file, offset, size) => ({file: `images/mini/${file}`, offset, size, sha256: file});
    const parts = [part('firmware.bin', '0x10000', 900000), part('bootloader.bin', '0x0', 20000),
        part('partitions.bin', '0x8000', 3072), part('boot_app0.bin', '0xE000', 8192)];
    const manifest = {images: [
        {name: 'mini', file: 'images/mini/firmware.bin', sha256: 's', first_install: 'usb', parts,
            products: [{id: 'generic.dedicated.mini', manufacturer: 'Generic', product_name: 'Mini', device_name: null}]},
        {name: 'rx', file: 'images/rx/firmware.bin', sha256: 'r', first_install: 'passthrough',
            products: [{id: 'b.rx', manufacturer: 'B', product_name: 'B RX', device_name: 'B RX'}]},
    ]};
    const [rx, mini] = manifestBoards(manifest);
    assert.deepEqual([mini.first_install, rx.first_install, rx.parts], ['usb', 'passthrough', []]);
    const laid = partsLayout(mini);
    assert.deepEqual(laid.parts.map((p) => [p.address, p.file.split('/').pop()]),
        [[0, 'bootloader.bin'], [0x8000, 'partitions.bin'], [0xe000, 'boot_app0.bin'], [0x10000, 'firmware.bin']]);
    const refused = (ps) => partsLayout({...mini, parts: ps}).problem;
    assert.match(refused([]), /names no parts for a complete install of Mini/);
    assert.match(refused([part('firmware.bin', '65536', 1)]), /offset 65536, not an address/);
    assert.match(refused([part('bootloader.bin', '0x0', 0x9000), parts[2], parts[0]]), /overlap at 0x8000/);
    assert.match(refused([part('bootloader.bin', '0x0', 100), part('partitions.bin', '0x0', 100)]), /overlap at 0x0/);
    assert.match(refused(parts.slice(1)), /do not include its firmware/);
});

test('no text the page shows names an image or its file', () => {
    const manifest = {images: [
        {name: 'img_c3_alpha', file: 'images/img_c3_alpha.bin', sha256: 'a', products: [{id: 'b.x', manufacturer: 'B', product_name: 'B X', device_name: 'BX'}]},
        {name: 'img_d4_beta', file: 'images/img_d4_beta.bin', sha256: 'b', products: [{id: 'b.y', manufacturer: 'B', product_name: 'B Y', device_name: 'BY'}]},
    ]};
    const [x] = manifestBoards(manifest);
    const devices = [{kind: 'elrs', name: 'BX', version: '4.1.0'}, {kind: 'elrs', name: 'ZZ', version: '4.1.0'},
        {kind: 'bridge', image: 'img_c3_al'}, {kind: 'bridge', image: 'img_d4_be', bench: true}, {kind: 'bridge', image: 'other'}];
    const texts = devices.flatMap((d) => [
        deviceLabel(d, manifest), writeVerdict(d, 'img_c3_alpha').text,
        imageMatch(d, 'img_c3_alpha', manifest, x).text,
    ]);
    for (const t of texts) assert.doesNotMatch(t, /img_|\.bin/, t);
});

test('the trigger name is taken only as a whole line', () => {
    assert.equal(triggerName(bytes('U')), null);
    assert.equal(triggerName(bytes('UNIFIED_ESP')), null, 'part of the name, as it can arrive');
    assert.equal(triggerName(bytes('UNIFIED_ESP32_2400_RX\r\n')), 'UNIFIED_ESP32_2400_RX');
    assert.equal(triggerName(Uint8Array.from([0x00, 0x80, ...bytes('UNIFIED_ESP32_2400_RX\r\n')])), 'UNIFIED_ESP32_2400_RX');
});

test('md5 agrees with node', () => {
    for (const n of [0, 1, 55, 56, 63, 64, 65, 1000, 100003]) {
        const data = Uint8Array.from({length: n}, (_, i) => (i * 7 + 3) & 0xff);
        assert.equal(md5hex(data), createHash('md5').update(data).digest('hex'), `length ${n}`);
    }
});

test('crsfFrame counts type..crc', () => {
    assert.deepEqual([...crsfFrame([0x28, 0xec, 0xc8])], [...CRSF_PING]);
});

test('an echo that names no port, or another rate, sends nothing on', async () => {
    for (const echo of ['Forwarding, power cycle to exit.\r\n', 'Port 1 opened, baud = 115200.\r\nForwarding data to 1, power cycle to exit.\r\n']) {
        const link = new FakeFc(SERIAL_INAV, () => echo);
        const fc = new FlightController(link);
        await fc.identify();
        await fc.enterCli();
        await fc.serialMap();
        await assert.rejects(fc.passthrough(1, 420000),
            (e) => e instanceof StepError && !/not opened/.test(e.message) && fc.forwarding);
    }
});

function fakePort() {
    let feed;
    const port = {
        readable: new ReadableStream({start(c) { feed = c; }}),
        writable: new WritableStream(),
        async open() {},
        async close() {},
    };
    return {port, feed: (b) => feed.enqueue(Uint8Array.from(b))};
}

test('a read ends when its bytes arrive, not at its deadline', async () => {
    const {port, feed} = fakePort();
    const link = new Link(port);
    await link.open(115200);
    setTimeout(() => feed([1, 2]), 20);
    setTimeout(() => feed([3]), 40);
    const started = Date.now();
    assert.equal(await link.until(5000, (b) => (b.length >= 3 ? b.length : null)), 3);
    assert.ok(Date.now() - started < 1000);
    assert.equal((await link.collect(50)).length, 0, 'what a read returned is gone from the buffer');
    feed([9]);
    assert.deepEqual([...await link.collect(50)], [9]);
    assert.equal(await link.until(50, () => null), null);
});

test('passthrough refuses a port the map does not show as ready, and sends nothing', async () => {
    for (const ident of [0, 2, 20, 7]) {
        const link = new FakeFc(SERIAL_INAV, () => INAV_ECHO(ident));
        const fc = new FlightController(link);
        await fc.identify();
        await fc.enterCli();
        await fc.serialMap();
        await assert.rejects(fc.passthrough(ident, 420000),
            (e) => e instanceof StepError && /Passthrough was not opened/.test(e.message), `port ${ident}`);
        assert.ok(!link.sent.some((d) => text(d).startsWith('serialpassthrough')), `port ${ident}`);
        assert.ok(fc.inCli && !fc.forwarding, 'the FC is still in its CLI');
    }
    const unread = new FlightController(new FakeFc(SERIAL_INAV, () => INAV_ECHO(1)));
    await assert.rejects(unread.passthrough(1, 420000), /listed no port 1/);
});

test("the default port is the verify's when ready, else the first ready one", () => {
    const rows = parseSerialMap(SERIAL_INAV);
    assert.equal(defaultPort(rows, 'inav'), 1);
    assert.equal(defaultPort(rows, 'inav', 1), 1);
    assert.equal(defaultPort(rows, 'inav', 0), 1, "the receiver's port is never the default");
    assert.equal(defaultPort(rows.filter((r) => r.ident !== 1), 'inav'), null);
});

test('the write verdict: the bridge running the image written, and nothing else', () => {
    assert.equal(describeDevice({kind: 'elrs', name: 'BK RR2 RX', version: '4.1.0'}), 'ExpressLRS 4.1.0, configured as "BK RR2 RX"');
    assert.equal(describeDevice({kind: 'elrs', name: 'Acme RX', version: '4.1.0', triklet: '0.3.8'}),
        'ExpressLRS 4.1.0 with triklet 0.3.8, configured as "Acme RX"');
    assert.equal(describeDevice({kind: 'bridge', image: 'generic_2400_t', bench: true}),
        'triklet, running image "generic_2400_t" (a bench image)');
    const written = 'generic_c3_lr1121_ac77';
    assert.equal(writeVerdict({kind: 'bridge', image: 'generic_c3_lr1'}, written).ok, true);
    const other = writeVerdict({kind: 'bridge', image: 'generic_2400_t'}, written);
    assert.equal(other.ok, false);
    assert.doesNotMatch(other.text, /generic/, 'the page never shows an image name');
    const elrs = writeVerdict({kind: 'elrs', name: 'BK RR2 RX'}, written);
    assert.equal(elrs.ok, false);
    assert.match(elrs.text, /did not boot/);
});

test("the receiver's product is reached only through the UART with Serial RX on", () => {
    const rows = parseSerialMap(SERIAL_INAV);
    assert.match(portProblem(rows[0], 'inav', INTEGRATED), /USB port/);
    assert.equal(portProblem(rows[1], 'inav', INTEGRATED), null);
    assert.match(portProblem(rows[2], 'inav', INTEGRATED), /UART2 has no Serial RX on.*Press Cancel.*Connect again/);
    assert.match(portProblem(rows[3], 'inav', INTEGRATED), /no Serial RX/);
    assert.equal(defaultPort(rows, 'inav', null, INTEGRATED), 0);
    assert.equal(defaultPort(rows, 'inav', 1, INTEGRATED), 0, 'a verify keeps to a ready port');
    assert.equal(defaultPort(rows, 'inav', null, BRIDGE), 1, 'the bridge is unchanged');
});

test("an already-open echo is proof for the receiver's UART, and for nothing else", () => {
    const open = {kind: 'started', ports: [0], baud: null, alreadyOpen: true};
    assert.equal(echoProblem(open, 0, 420000, '', INTEGRATED), null);
    assert.equal(echoProblem({...open, baud: 115200}, 0, 420000, '', INTEGRATED), null,
        'an open port keeps its own rate; the receiver answering CRSF proves it');
    assert.match(echoProblem(open, 0, 420000, '').problem, /already open/);
    assert.match(echoProblem({...open, ports: [1]}, 0, 420000, '', INTEGRATED).problem, /opened port 1/);
    assert.match(echoProblem({...open, alreadyOpen: false, baud: 115200}, 0, 420000, '', INTEGRATED).problem,
        /at 115200, not 420000/);
});

test("a receiver session opens passthrough on the Serial RX UART and sends nothing else", async () => {
    const link = new FakeFc(SERIAL_INAV, () => 'Port 0 already open.\r\nForwarding data to 0, power cycle to exit.\r\n');
    const fc = new FlightController(link);
    await fc.identify();
    await fc.enterCli();
    await fc.serialMap();
    await assert.rejects(fc.passthrough(0, 420000), /Serial RX/, 'the bridge refuses the receiver UART');
    assert.match(await fc.passthrough(0, 420000, INTEGRATED), /confirmed by the FC: port 0/);
    assertReadOnly(link);
    const other = new FlightController(new FakeFc(SERIAL_INAV, () => INAV_ECHO(1)));
    await other.identify();
    await other.enterCli();
    await other.serialMap();
    await assert.rejects(other.passthrough(1, 420000, INTEGRATED), /no Serial RX/);
});

test('INAV older than 9.0.0 is warned of, and nothing else is', () => {
    assert.match(fcWarning('inav', '8.0.1'), /INAV 8\.0\.1 is older than 9\.0\.0/);
    assert.match(fcWarning('inav', '?'), /could not be read/);
    assert.equal(fcWarning('inav', '9.0.0'), null);
    assert.equal(fcWarning('inav', '9.0.1'), null);
    assert.equal(fcWarning('bf', '4.5.3'), null);
});

const RX = {product_name: 'Acme RX', device_name: 'Acme RX', prior_target_name: 'Acme_Old_RX'};
const FAMILY = {target_name: 'UNIFIED_ESP32C3_2400_RX'};

test('the receiver that answers is held to the product chosen', () => {
    assert.equal(receiverMatch({kind: 'elrs', name: 'Acme RX', version: '4.1.0'}, RX).ok, true);
    const other = receiverMatch({kind: 'elrs', name: 'BK RR2 RX', version: '4.1.0'}, RX);
    assert.equal(other.ok, false);
    assert.match(other.text, /"BK RR2 RX".*"Acme RX"/);
    assert.equal(receiverMatch({kind: 'bridge', image: 'x'}, RX).ok, false);
});

test("the update stub's target is the family's, or the product's earlier one, as upstream checks it", () => {
    assert.equal(stubMatch('UNIFIED_ESP32C3_2400_RX', FAMILY, RX).ok, true);
    assert.equal(stubMatch(' unified_esp32c3_2400_rx ', FAMILY, RX).ok, true, 'upstream strips and upper-cases');
    assert.equal(stubMatch('ACME_OLD_RX', FAMILY, RX).ok, true);
    assert.equal(stubMatch('UNIFIED_ESP32C3_2400_RX_TRIKLET', FAMILY, RX).ok, false);
    assert.equal(stubMatch('ACME_OLD_RX', FAMILY, {...RX, prior_target_name: null}).ok, false);
});

test("DEVICE_INFO carries a triklet receiver's mark in hardwareVer", () => {
    const frame = deviceInfoFrame('Acme RX', [0, 4, 1, 0], [0x54, 0, 3, 8]);
    assert.equal(deviceInfo(frame).triklet, '0.3.8');
    assert.equal(deviceInfo(deviceInfoFrame('Acme RX', [0, 4, 1, 0], [0x53, 0, 3, 8])).triklet, null);
});

test('the verdict after a receiver write wants the device name and triklet in it', () => {
    const ok = receiverVerdict({kind: 'elrs', name: 'Acme RX', version: '4.1.0', triklet: '0.3.8'}, RX);
    assert.equal(ok.ok, true);
    assert.match(ok.text, /triklet 0\.3\.8 is written and running/);
    const stock = receiverVerdict({kind: 'elrs', name: 'Acme RX', version: '4.1.0', triklet: null}, RX);
    assert.equal(stock.ok, false, 'stock ExpressLRS configured as the product is not the write');
    assert.match(stock.text, /without triklet/);
    assert.equal(receiverVerdict({kind: 'elrs', name: 'Other', version: '4.1.0', triklet: '0.3.8'}, RX).ok, false);
    assert.equal(receiverVerdict({kind: 'bridge', image: 'x'}, RX).ok, false);
});
