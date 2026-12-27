import assert from 'node:assert/strict';
import {test} from 'node:test';

import {
    FakePort, boardList, bridgeDevice, deviceInfoFrame, elrsDevice, fcSession, loadPage, receiverList, sha256,
    SERIAL_INAV, shownText, until,
} from './page_harness.mjs';

async function connected(opts = {}) {
    const list = await boardList();
    const fc = fcSession({device: elrsDevice('Acme A'), ...opts.fc});
    const port = new FakePort(fc.respond);
    const page = await loadPage({serial: () => port, files: {'manifest.json': list.manifest, ...list.files}, ...opts});
    const {$} = page;
    $('path-fc').click();
    $('connect').click();
    await until(() => !$('step-setup').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    return {...page, fc, port, list};
}

async function chooseBoard(page, id) {
    const {$, app} = page;
    $('maker').value = 'Acme';
    $('maker').onchange();
    $('board').value = id;
    await $('board').onchange();
    assert.ok(app.state.image, 'the image is fetched and checked');
}

test('Flash writes what it took when pressed, whatever lands or changes after', async () => {
    const page = await connected();
    const {$, app, fc, list} = page;
    await chooseBoard(page, 'acme.a');
    const seen = {};
    fc.hooks.ping = () => {
        seen.choosers = ['maker', 'board', 'port'].map((id) => $(id).disabled);
        app.state.image = null;
    };
    fc.hooks.trigger = () => {
        app.state.image = {bytes: list.files['images/b.bin'], chip: 'ESP32-S3', target: 'img_b', size: 4096,
            board: app.state.boards[1]};
    };
    const writes = [];
    app.io.writeImage = async (port, baud, bytes, chip) => {
        writes.push({bytes, chip});
        fc.device = bridgeDevice('img_a');
    };
    $('flash').click();
    await until(() => !$('step-verified').hidden || !$('step-done').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.deepEqual(seen.choosers, [true, true, true], 'the choosers are off while Flash runs');
    assert.equal(writes.length, 1);
    assert.deepEqual([...writes[0].bytes], [...list.files['images/a.bin']], 'the image matched is the image written');
    assert.equal(writes[0].chip, 'ESP32-C3');
    assert.equal($('verified-line').textContent, 'The board runs triklet for Acme A.');
    assert.deepEqual(['maker', 'board', 'port'].map((id) => $(id).disabled), [false, false, false],
        'the choosers come back once it is done');
});

test('choosing another board holds Flash until that board is in hand', async () => {
    let release;
    const held = new Promise((r) => { release = r; });
    const page = await connected({gate: (path) => (path === 'images/b.bin' ? held : null)});
    const {$, app} = page;
    await chooseBoard(page, 'acme.a');
    assert.equal($('flash').disabled, false);
    $('board').value = 'acme.b';
    const choosing = $('board').onchange();
    assert.equal(app.state.image, null, 'the image of the board before is dropped');
    assert.equal($('flash').disabled, true, 'Flash waits for the board now chosen');
    release();
    await choosing;
    assert.equal(app.state.image.target, 'img_b');
    assert.equal($('flash').disabled, false);
});

async function receiverPath(path, stored = {}) {
    const {files} = await receiverList();
    const page = await loadPage({serial: () => new FakePort(() => null), files, stored});
    const {$} = page;
    const radio = page.doc.querySelectorAll('input[name=product]').find((r) => r.attrs.value === 'integrated');
    radio.checked = true;
    radio.onchange();
    await $(`${path}-start`).click();
    $('rx-maker').value = 'Acme';
    await $('rx-maker').onchange();
    return page;
}

test('a region offered alone is used, never remembered over the one the user chose', async () => {
    const page = await receiverPath('wifi', {trikletElrsOptions: JSON.stringify({variant: 'LBT'})});
    const {$, store, app} = page;
    $('rx-product').value = 'acme.900';
    await $('rx-product').onchange();
    assert.equal($('rx-variant').value, 'FCC', 'the only region is chosen');
    assert.equal($('rx-variant').disabled, true);
    await until(() => app.state.pick);
    assert.equal(JSON.parse(store.get('trikletElrsOptions')).variant, 'LBT', 'the user\'s region is kept');

    $('rx-product').value = 'acme.2400';
    await $('rx-product').onchange();
    assert.equal($('rx-variant').value, 'LBT', 'and offered where the receiver has it');
    $('rx-variant').value = 'FCC';
    await $('rx-variant').onchange();
    assert.equal(JSON.parse(store.get('trikletElrsOptions')).variant, 'FCC', 'the user\'s own change is remembered');
});

test('Connect is off while it runs: a second press opens nothing', async () => {
    const list = await boardList();
    const port = new FakePort(fcSession().respond);
    const page = await loadPage({serial: () => port, files: {'manifest.json': list.manifest, ...list.files}});
    const {$, requests} = page;
    $('path-fc').click();
    $('connect').click();
    assert.equal($('connect').disabled, true);
    $('connect').click();
    await until(() => !$('step-setup').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.deepEqual([requests.length, port.opens], [1, 1]);
});

test('a write verified after the power cycle lets the port go, and Start again keeps nothing of it', async () => {
    const page = await connected();
    const {$, app, fc} = page;
    await chooseBoard(page, 'acme.a');
    app.io.writeImage = async () => { fc.device = bridgeDevice('img_b'); };
    $('flash').click();
    await until(() => !$('step-done').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.ok(app.state.written);

    const after = fcSession({device: bridgeDevice('img_a')});
    const port = new FakePort(after.respond);
    navigator.serial.requestPort = async () => port;
    $('verify').click();
    await until(() => !$('step-verified').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.equal(port.isOpen, false, 'a successful verify closes the port');
    await $('again').click();
    assert.equal(app.state.written, null);
    assert.equal(app.state.fc, null);
    assert.equal($('step-path').hidden, false);
});

test('Start again on the problem box closes the port and drops the write', async () => {
    const page = await connected();
    const {$, app, fc, port} = page;
    await chooseBoard(page, 'acme.a');
    app.io.writeImage = async () => { fc.device = bridgeDevice('img_b'); };
    $('flash').click();
    await until(() => !$('step-done').hidden || !$('problem').hidden);
    assert.ok(app.state.written);
    navigator.serial.requestPort = async () => { throw new Error('none chosen'); };
    $('verify').click();
    await until(() => !$('problem').hidden);
    await $('problem-again').click();
    assert.equal(app.state.written, null, 'the next session installs, it does not verify');
    assert.equal(port.isOpen, false);
});

async function receiverConnected() {
    const {files} = await receiverList();
    const fc = fcSession({device: elrsDevice('Acme 2400 RX')});
    const port = new FakePort(fc.respond);
    const page = await loadPage({serial: () => port, files});
    const {$} = page;
    const radio = page.doc.querySelectorAll('input[name=product]').find((r) => r.attrs.value === 'integrated');
    radio.checked = true;
    radio.onchange();
    $('path-fc').click();
    $('connect').click();
    await until(() => !$('step-setup').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    return {...page, fc};
}

async function receiverOnOptions() {
    const page = await receiverConnected();
    const {$, app, fc} = page;
    $('rx-maker').value = 'Acme';
    await $('rx-maker').onchange();
    $('rx-product').value = 'acme.2400';
    await $('rx-product').onchange();
    $('rx-variant').value = 'FCC';
    await $('rx-variant').onchange();
    await until(() => app.state.pick);
    await $('flash').click();
    assert.equal($('step-options').hidden, false);
    $('opt-phrase').value = 'my secret phrase';
    return {...page, fc};
}

test("the log never carries what a receiver's binding phrase could be guessed from", async () => {
    const page = await receiverOnOptions();
    const {$, app, fc} = page;
    let written = null;
    app.io.writeImage = async (port, baud, image, chip, log) => {
        written = image;
        log('Wrote 4096 bytes (2000 compressed) at 0x10000 in 1.0 seconds.');
        log('File  md5: 0123456789abcdef0123456789abcdef');
        log('Flash md5: 0123456789abcdef0123456789abcdef');
        fc.device = (d) => (d[0] === 0xec && d[2] === 0x28
            ? deviceInfoFrame('Acme 2400 RX', [0, 4, 1, 0], [0x54, 0, 6, 1]) : null);
    };
    $('options-flash').click();
    await until(() => !$('step-verified').hidden || !$('step-done').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    const log = $('log').textContent;
    assert.match(log, /Wrote 4096 bytes/, 'esptool-js is still heard');
    assert.doesNotMatch(log, /md5:/i, 'no MD5 of the image assembled with the phrase');
    assert.doesNotMatch(log, /discriminator/);
    assert.ok(!log.includes(await sha256(written)), 'no SHA-256 of it either');
    assert.equal($('verified-line').textContent, 'The receiver runs triklet 0.6.1 for Acme 2400 RX.');
});

test("a receiver's Wi-Fi file is saved with no hash in the log; a published board's keeps the list's", async () => {
    const page = await receiverPath('wifi');
    const {$, app} = page;
    $('rx-product').value = 'acme.2400';
    await $('rx-product').onchange();
    $('rx-variant').value = 'LBT';
    await $('rx-variant').onchange();
    await until(() => app.state.pick);
    await $('wifi-act').click();
    assert.equal($('step-options').hidden, false, 'Next on a path opens the options');
    $('opt-phrase').value = 'my secret phrase';
    await $('options-flash').click();
    const saved = $('log').textContent;
    assert.match(saved, /saved triklet-elrs-4\.1\.0-acme-2400-rx-lbt\.bin for Acme 2400 RX, \d+ bytes/);
    assert.doesNotMatch(saved, /saved triklet-elrs[^]*SHA-256/, 'the file carries the phrase: no hash of it');
    assert.doesNotMatch(saved, /discriminator/);

    const list = await boardList();
    const board = await loadPage({files: {'manifest.json': list.manifest, ...list.files}});
    await board.$('wifi-start').click();
    board.$('wifi-maker').value = 'Acme';
    board.$('wifi-maker').onchange();
    board.$('wifi-board').value = 'acme.a';
    await board.$('wifi-board').onchange();
    await board.$('wifi-act').click();
    assert.match(board.$('log').textContent, new RegExp(`saved triklet-acme-a\\.bin for Acme A, 4096 bytes, SHA-256 ` +
        list.manifest.images[0].sha256));
});

test('a problem is brought into view and focused', async () => {
    const page = await loadPage({serial: () => { throw new Error('none chosen'); }});
    const {$, doc} = page;
    $('path-fc').click();
    await $('connect').click();
    assert.equal($('problem').hidden, false);
    assert.deepEqual($('problem').scrolledInto, {block: 'start'});
    assert.equal(doc.activeElement, $('problem'));
    assert.equal($('problem').getAttribute('tabindex'), '-1');
});

test('a write not confirmed says so, and is never shown as good', async () => {
    const page = await connected();
    const {$, app, fc} = page;
    await chooseBoard(page, 'acme.a');
    app.io.writeImage = async () => { fc.device = bridgeDevice('img_b'); };
    $('flash').click();
    await until(() => !$('step-done').hidden || !$('problem').hidden);
    const heading = $('step-done').children.find((c) => c.tagName === 'H2');
    assert.equal(heading.textContent, 'Written, not yet confirmed');
    assert.match($('done-line').textContent, /other firmware/);
    assert.equal($('done-line').className, 'notice', 'a device that answered otherwise is a warning');
});

const stepText = (el) => el.children.map(shownText).join('');

test('each product names its device: a board, or the receiver', async () => {
    const page = await loadPage({serial: () => new FakePort(() => null)});
    const {$, doc} = page;
    const radio = (value) => doc.querySelectorAll('input[name=product]').find((r) => r.attrs.value === value);
    const all = () => ['step-path', 'step-connect', 'step-mismatch', 'step-uart', 'step-wifi']
        .map((id) => stepText($(id))).join(' ');
    assert.doesNotMatch(all(), /receiver is wired|power the receiver|Check the receiver/);
    assert.match(all(), /Check the board/);
    radio('integrated').checked = true;
    radio('integrated').onchange();
    assert.match(all(), /UART the receiver is wired to/);
    assert.match(all(), /may not power the receiver/);
    assert.match(all(), /Check the receiver/);
    assert.match(all(), /everything the receiver keeps/);
    assert.doesNotMatch(all(), /the board/, 'no board is named for a receiver');
});

test("a receiver's install advice names the receiver", async () => {
    const page = await receiverPath('uart');
    const {$, app} = page;
    $('rx-product').value = 'acme.2400';
    await $('rx-product').onchange();
    $('rx-variant').value = 'FCC';
    await $('rx-variant').onchange();
    await until(() => app.state.pick);
    let how = null;
    app.io.installParts = async (port, parts, chip, h) => { how = h; return false; };
    await $('uart-act').click();
    $('opt-phrase').value = 'phrase';
    await $('options-flash').click();
    await until(() => how || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.equal(how.noun, 'receiver');
    assert.match(how.noAnswer, /the receiver's boot button/);
    await until(() => !$('step-installed').hidden);
    assert.match($('installed-line').textContent, /power the receiver off and on/);
});

test('passthrough is the recommended method, and looks like the others', async () => {
    const {$} = await loadPage({});
    assert.doesNotMatch($('path-fc').className || '', /primary/);
    assert.match($('path-fc').textContent, /Recommended/);
});

const productRadio = (page, value) =>
    page.doc.querySelectorAll('input[name=product]').find((r) => r.attrs.value === value);

test('a browser with no Web Serial is told so up front, and offered Wi-Fi alone', async () => {
    const page = await loadPage({});
    const {$} = page;
    assert.equal($('no-serial').hidden, false);
    assert.match(shownText($('no-serial')), new RegExp("^This browser can't connect to USB devices\\. Use Chrome or " +
        "Edge on a computer\\. Or use Wi-Fi: download the file here and upload it on a spare ExpressLRS receiver's " +
        'Wi-Fi page, or on the Setup page of a board that already runs triklet\\.$'));
    assert.deepEqual(['path-fc', 'usb-start', 'uart-start', 'wifi-start'].map((id) => $(id).disabled),
        [true, true, true, false]);
    productRadio(page, 'integrated').checked = true;
    productRadio(page, 'integrated').onchange();
    assert.match(shownText($('no-serial')), /upload it on the receiver's ExpressLRS Wi-Fi page\.$/);
    assert.deepEqual(['path-fc', 'uart-start', 'wifi-start'].map((id) => $(id).disabled), [true, true, false]);

    const plain = await loadPage({secure: false});
    assert.match(shownText(plain.$('no-serial')), new RegExp("^This browser can't connect to USB devices\\. This " +
        'page was not opened over https, so the browser turns USB off\\. Open the flasher at its https address\\. ' +
        'Or use Wi-Fi'));

    const served = await loadPage({serial: () => new FakePort(() => null)});
    assert.equal(served.$('no-serial').hidden, true);
    assert.deepEqual(['path-fc', 'usb-start', 'uart-start', 'wifi-start'].map((id) => served.$(id).disabled),
        [false, false, false, false]);
});

test('the ESP32 boards are listed apart from the receivers, first', async () => {
    const list = await boardList();
    list.manifest.images[1].first_install = 'usb';
    list.manifest.images[1].products[0].manufacturer = 'Generic';
    const {$} = await loadPage({files: {'manifest.json': list.manifest, ...list.files}});
    await $('wifi-start').click();
    const groups = $('wifi-maker').children.slice(1);
    assert.deepEqual(groups.map((g) => [g.tagName, g.label, g.children.map((o) => o.value)]),
        [['OPTGROUP', 'ESP32 boards', ['Generic']], ['OPTGROUP', 'ExpressLRS receivers', ['Acme']]]);
    $('wifi-maker').value = 'Generic';
    $('wifi-maker').onchange();
    assert.deepEqual($('wifi-board').options.map((o) => o.value), ['', 'acme.b']);
});

test('the product comes from the link, else from the last visit, else the default', async () => {
    const product = (page) => [page.app.state.product, productRadio(page, 'integrated').checked];
    assert.deepEqual(product(await loadPage({})), ['bridge', false]);
    assert.deepEqual(product(await loadPage({search: '?path=rx'})), ['integrated', true]);
    assert.deepEqual(product(await loadPage({stored: {trikletPath: 'rx'}})), ['integrated', true]);
    assert.deepEqual(product(await loadPage({search: '?path=board', stored: {trikletPath: 'rx'}})), ['bridge', false],
        'the link wins');
    assert.deepEqual(product(await loadPage({search: '?path=x', stored: {trikletPath: 'rx'}})), ['integrated', true]);
    const page = await loadPage({stored: {trikletPath: 'rx'}});
    assert.equal(shownText(page.$('step-path')).includes('receiver keeps its RC link'), true);
});

test('a stored product that cannot be read keeps the default', async () => {
    const page = await loadPage({stored: {}, storageFails: true});
    assert.equal(page.app.state.product, 'bridge');
});

test('the progress bar marks the current step, and lights none while the method is chosen', async () => {
    const page = await connected();
    const {$} = page;
    const bar = () => $('progress').children.map((li) => li.className + (li.getAttribute('aria-current') ? '*' : ''));
    assert.deepEqual(bar(), ['done', 'now*', '', '']);
    await $('cancel').click();
    assert.deepEqual(bar(), ['', '', '', ''], 'choosing how to install is before step 1');
});

test('Wi-Fi says the file is saved and where it goes, and drops the steps it does not run', async () => {
    const list = await boardList();
    const page = await loadPage({files: {'manifest.json': list.manifest, ...list.files}});
    const {$} = page;
    await $('wifi-start').click();
    assert.deepEqual($('progress').children.map((li) => li.hidden), [false, false, true, true]);
    $('wifi-maker').value = 'Acme';
    $('wifi-maker').onchange();
    $('wifi-board').value = 'acme.a';
    await $('wifi-board').onchange();
    assert.equal($('wifi-saved').hidden, true);
    await $('wifi-act').click();
    assert.equal($('wifi-saved').hidden, false);
    assert.equal($('wifi-saved').textContent, "Saved triklet-acme-a.bin. Now upload it on the board's Wi-Fi page.");
    $('wifi-board').value = 'acme.b';
    await $('wifi-board').onchange();
    assert.equal($('wifi-saved').hidden, true, 'another choice is not saved yet');
    await $('wifi-act').click();
    await $('wifi-cancel').click();
    assert.equal($('wifi-saved').hidden, true);
    assert.deepEqual($('progress').children.map((li) => li.hidden), [false, false, false, false]);
});

test('Flash and Next stay off after Connect until what to write is chosen', async () => {
    const page = await connected();
    const {$, app} = page;
    assert.equal(app.state.image, null);
    assert.equal($('flash').disabled, true, 'no board chosen: Flash is off');
    await chooseBoard(page, 'acme.a');
    assert.equal($('flash').disabled, false);

    const rx = await receiverConnected();
    assert.equal(rx.app.state.pick, null);
    assert.equal(rx.$('flash').disabled, true, 'no receiver chosen: Next is off');
});

test('Flash with nothing chosen says what to choose, and opens no passthrough', async () => {
    const page = await connected();
    const {$, app} = page;
    await assert.rejects(app.flash(), (e) => /No board is chosen/.test(e.message) && /Choose the board/.test(e.advice));
    assert.equal(app.state.fc.forwarding, false, 'no passthrough was opened');
    assert.equal(app.state.fc.inCli, true);

    $('port').value = '';
    await chooseBoard(page, 'acme.a');
    await assert.rejects(app.flash(), /No UART is chosen/);
    assert.equal(app.state.fc.forwarding, false);
});

test('Connect again, or Back, after Connect stopped in the CLI leaves the CLI and lets the port go', async () => {
    for (const again of ['connect', 'back']) {
        const list = await boardList();
        const stuck = fcSession({device: elrsDevice('Acme A'), serial: '\r\n# '});
        const first = new FakePort(stuck.respond);
        const second = new FakePort(fcSession({device: elrsDevice('Acme A')}).respond);
        const ports = [first, second];
        const page = await loadPage({serial: () => ports.shift(), files: {'manifest.json': list.manifest, ...list.files}});
        const {$, app} = page;
        $('path-fc').click();
        $('connect').click();
        await until(() => !$('problem').hidden);
        assert.match($('problem-what').textContent, /listed no serial ports/);
        assert.equal(app.state.fc.inCli, true);
        if (again === 'connect') {
            $('connect').click();
            await until(() => !$('step-setup').hidden || ports.length === 0 && !$('problem').hidden);
            assert.equal($('problem').hidden, true, $('problem-what').textContent);
        } else {
            await $('connect-back').click();
            assert.equal($('step-path').hidden, false);
            assert.equal(app.state.fc, null);
        }
        assert.equal(stuck.lines.at(-1), 'exit', `${again}: the CLI is left`);
        assert.equal(first.isOpen, false, `${again}: the first port is let go`);
    }
});

test('a list that fails to load while the FC is silent is no unhandled rejection', async () => {
    const seen = [];
    const heard = (e) => seen.push(e);
    process.on('unhandledRejection', heard);
    try {
        const page = await loadPage({serial: () => new FakePort(() => null), files: {'manifest.json': {}}});
        const {$} = page;
        $('path-fc').click();
        $('connect').click();
        await until(() => !$('problem').hidden);
        assert.match($('problem-what').textContent, /did not answer MSP/);
        await new Promise((r) => setTimeout(r, 50));
        assert.deepEqual(seen.map(String), []);
    } finally {
        process.off('unhandledRejection', heard);
    }
});

const TWO_READY = SERIAL_INAV.replace('\r\n# ', '\r\nserial 2 0 115200 115200 0 115200\r\n# ');

test('one ready UART is chosen for the user; of two, none is until the user picks', async () => {
    const one = await connected();
    assert.equal(one.$('port').value, '1', 'the only ready UART is chosen');

    const page = await connected({fc: {serial: TWO_READY}});
    const {$} = page;
    assert.equal($('port').value, '', 'no UART is chosen of two');
    await chooseBoard(page, 'acme.a');
    assert.equal($('flash').disabled, true, 'Flash waits for the UART');
    $('port').value = '2';
    $('port').onchange();
    assert.equal($('flash').disabled, false);
});

test('a verify with two ready UARTs opens no passthrough until the user picks one', async () => {
    const page = await connected();
    const {$, app, fc} = page;
    await chooseBoard(page, 'acme.a');
    app.io.writeImage = async () => { fc.device = bridgeDevice('img_b'); };
    $('flash').click();
    await until(() => !$('step-done').hidden || !$('problem').hidden);
    assert.ok(app.state.written);

    const after = fcSession({device: bridgeDevice('img_a'), serial: TWO_READY});
    navigator.serial.requestPort = async () => new FakePort(after.respond);
    $('verify').click();
    await until(() => !$('step-setup').hidden || !$('problem').hidden);
    await new Promise((r) => setTimeout(r, 50));
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.equal(after.forwarding, false, 'no passthrough without a pick');
    assert.equal($('port').value, '');
    assert.equal($('flash').textContent, 'Verify');
    assert.equal($('flash').disabled, true);
    $('port').value = '1';
    $('port').onchange();
    assert.equal($('flash').disabled, false);
    $('flash').click();
    await until(() => !$('step-verified').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
});

function asksToLeave() {
    const handler = globalThis.onbeforeunload;
    if (typeof handler !== 'function') return false;
    const e = {defaultPrevented: false, returnValue: undefined, preventDefault() { this.defaultPrevented = true; }};
    handler(e);
    return e.defaultPrevented;
}

test('leaving the page asks first while a write runs, and only then', async () => {
    globalThis.onbeforeunload = null;
    const page = await connected();
    const {$, app, fc} = page;
    assert.equal(asksToLeave(), false, 'connected, nothing written');
    await chooseBoard(page, 'acme.a');
    const seen = {};
    fc.hooks.ping = () => { seen.passthrough = asksToLeave(); };
    app.io.writeImage = async () => {
        seen.write = asksToLeave();
        fc.device = bridgeDevice('img_a');
    };
    $('flash').click();
    await until(() => !$('step-verified').hidden || !$('step-done').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.deepEqual(seen, {passthrough: true, write: true});
    assert.equal(asksToLeave(), false, 'written: leaving is free again');

    const failing = await connected();
    await chooseBoard(failing, 'acme.a');
    failing.app.io.writeImage = async () => { throw new Error('the port went away'); };
    failing.$('flash').click();
    await until(() => !failing.$('problem').hidden);
    assert.equal(asksToLeave(), false, 'a write that failed holds nothing');

    const mismatch = await connected({fc: {device: elrsDevice('Other RX')}});
    await chooseBoard(mismatch, 'acme.a');
    mismatch.$('flash').click();
    await until(() => !mismatch.$('step-mismatch').hidden || !mismatch.$('problem').hidden);
    assert.equal(mismatch.$('step-mismatch').hidden, false);
    assert.equal(asksToLeave(), false, 'the mismatch writes nothing until Write anyway');

    const rx = await receiverOnOptions();
    let during = null;
    rx.app.io.writeImage = async () => {
        during = asksToLeave();
        rx.fc.device = (d) => (d[0] === 0xec && d[2] === 0x28
            ? deviceInfoFrame('Acme 2400 RX', [0, 4, 1, 0], [0x54, 0, 6, 1]) : null);
    };
    rx.$('options-flash').click();
    await until(() => !rx.$('step-verified').hidden || !rx.$('step-done').hidden || !rx.$('problem').hidden);
    assert.equal(during, true, "the receiver's write asks too");
    assert.equal(asksToLeave(), false);
});

test('leaving asks during a UART install, and never for a Wi-Fi file', async () => {
    globalThis.onbeforeunload = null;
    const page = await receiverPath('uart');
    const {$, app} = page;
    $('rx-product').value = 'acme.2400';
    await $('rx-product').onchange();
    $('rx-variant').value = 'FCC';
    await $('rx-variant').onchange();
    await until(() => app.state.pick);
    let during = null;
    app.io.installParts = async () => { during = asksToLeave(); return false; };
    await $('uart-act').click();
    $('opt-phrase').value = 'phrase';
    assert.equal(asksToLeave(), false, 'the options step writes nothing yet');
    await $('options-flash').click();
    await until(() => !$('step-installed').hidden || !$('problem').hidden);
    assert.equal($('problem').hidden, true, $('problem-what').textContent);
    assert.equal(during, true);
    assert.equal(asksToLeave(), false);

    const list = await boardList();
    const wifi = await loadPage({files: {'manifest.json': list.manifest, ...list.files}});
    await wifi.$('wifi-start').click();
    wifi.$('wifi-maker').value = 'Acme';
    wifi.$('wifi-maker').onchange();
    wifi.$('wifi-board').value = 'acme.a';
    await wifi.$('wifi-board').onchange();
    await wifi.$('wifi-act').click();
    assert.equal(wifi.$('wifi-saved').hidden, false);
    assert.equal(asksToLeave(), false, 'a saved file is the user\'s to upload');
});
