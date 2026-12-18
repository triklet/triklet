import {POWER_CYCLE, StepError} from './errors.js';
import {FlightController} from './fc.js';
import {installParts, writeImage} from './flash.js';
import {Link} from './link.js';
import {awaitBridge, awaitReceiver, enterStub, identifyDevice} from './device.js';
import {
    DOMAINS, checkAssembly, discriminatorFrom, familyFacts, familyOf, installPlan, noList, optionsFrom, otherParts,
    parseIntegrated, pathProducts, productImage, remembered, variantName, variantsOf, wifiFileName,
} from './integrated.js';
import {
    BRIDGE, INTEGRATED, VCP, defaultPort, describeDevice, deviceLabel, fcWarning, fileSlug, hex, imageFacts,
    imageMatch, manifestBoards, partsLayout, portProblem, receiverMatch, receiverVerdict, stubMatch, writeVerdict,
} from './protocol.js';

const RATE = 420000;
const BOOT_MS = 15000;
const $ = (id) => document.getElementById(id);
const STALE_LIST = 'The firmware list is out of date: report it.';
const OPTIONS_KEY = 'trikletElrsOptions';

const state = {
    product: BRIDGE,
    path: null,
    integrated: null,
    pick: null,
    files: new Map(),
    stub: null,
    link: null, fc: null, ident: null, manifest: null,
    boards: [],
    fetched: new Map(),
    image: null,
    written: null,
    install: null,
    parts: new Map(),
};

const FLOWS = {
    [BRIDGE]: {
        path: {
            offers: ['usb', 'uart', 'wifi'],
            start: startBoards,
            ready: (name) => Boolean(pathChosen(name)),
            label: (name) => PATHS[name].label,
            next: (name) => PATHS[name].act(),
            install: (name) => {
                const {board, parts, chip} = pathChosen(name);
                return {label: board.product_name, parts, chip};
            },
            file: () => {
                const {board, parts} = pathChosen('wifi');
                return {label: board.product_name, data: parts[0].data, sha256: board.sha256,
                    name: `triklet-${fileSlug(board.product_name)}.bin`};
            },
        },
        pickBox: 'choose-image',
        load: loadManifest,
        warning: () => null,
        render: renderBoards,
        chosen: () => state.image,
        label: 'Flash',
        next: flash,
        prepare: async () => true,
        match: (device) => imageMatch(device, state.image.target, state.manifest, state.image.board),
        stubMatch: () => null,
        written: () => {
            const target = state.image.target;
            return {name: target, verdict: (d) => writeVerdict(d, target)};
        },
        awaitBoot: awaitBridge,
    },
    [INTEGRATED]: {
        path: {
            offers: ['uart', 'wifi'],
            start: startReceivers,
            ready: (name) => Boolean(state.pick && (PATHS[name].take === 'app' || state.pick.data)),
            label: () => 'Next',
            next: async () => showOptions(),
            install: receiverInstall,
            file: () => ({label: state.pick.product.product_name, data: state.image.bytes, sha256: null,
                name: wifiFileName(state.pick)}),
        },
        pickBox: 'choose-receiver',
        load: loadIntegrated,
        warning: fcWarning,
        render: renderReceivers,
        chosen: () => state.pick,
        label: 'Next',
        next: async () => showOptions(),
        prepare: prepareReceiverImage,
        match: (device) => receiverMatch(device, state.pick.product),
        stubMatch: (name) => stubMatch(name, state.pick.family, state.pick.product),
        written: () => {
            const product = state.pick.product;
            return {name: product.product_name, verdict: (d) => receiverVerdict(d, product)};
        },
        awaitBoot: awaitReceiver,
    },
};
const flow = () => FLOWS[state.product];

function log(line, cls = '') {
    const div = document.createElement('div');
    div.textContent = line;
    if (cls) div.className = cls;
    $('log').appendChild(div);
    $('log').scrollTop = $('log').scrollHeight;
}

function rawLog(bytes, dir) {
    if (!$('raw').checked) return;
    log(`${dir === 'in' ? '<-' : '->'} ${hex(bytes.slice(0, 64), ' ')}${bytes.length > 64 ? ` (+${bytes.length - 64})` : ''}`, 'raw');
}

const STAGE = {
    'step-path': 1, 'step-connect': 1, 'step-setup': 2, 'step-mismatch': 2, 'step-write': 3, 'step-done': 4,
    'step-verified': 4, 'step-options': 2, 'step-usb': 2, 'step-uart': 2, 'step-wifi': 2, 'step-installed': 4,
};

function show(step) {
    for (const s of document.querySelectorAll('section.step')) s.hidden = s.id !== step;
    for (const li of $('progress').children) {
        const n = Number(li.dataset.n);
        li.className = n === STAGE[step] ? 'now' : n < STAGE[step] ? 'done' : '';
    }
}

function fail(e) {
    const box = $('problem');
    if (e instanceof StepError) {
        $('problem-what').textContent = e.message;
        $('problem-do').textContent = e.advice;
    } else {
        $('problem-what').textContent = `Unexpected error: ${e.message}`;
        $('problem-do').textContent = POWER_CYCLE;
        console.error(e);
    }
    log(`problem: ${$('problem-what').textContent}`, 'bad');
    box.hidden = false;
    setButtons(false);
    updateFlash();
    updatePaths();
}

function setButtons(disabled) {
    for (const b of document.querySelectorAll('main .actions button, main .paths button')) b.disabled = disabled;
    if (!disabled) updateProduct();
}

function updateProduct() {
    for (const el of document.querySelectorAll('[data-product]')) el.hidden = el.dataset.product !== state.product;
    for (const name of Object.keys(PATHS)) $(`${name}-start`).disabled = !flow().path.offers.includes(name);
}

function clearProblem() {
    $('problem').hidden = true;
}

async function openLink(port) {
    state.link = new Link(port);
    state.link.onBytes = rawLog;
    await state.link.open(115200);
}

async function closeLink() {
    if (state.link) await state.link.close();
    state.link = null;
}

function needSerial() {
    if (!('serial' in navigator)) {
        throw new StepError('This browser has no Web Serial.',
            'Open the page in desktop Chrome or Edge. Other browsers can install through Setup\'s update instead.');
    }
}

async function connect(prefer = null) {
    needSerial();
    await closeLink();
    let port;
    const granted = prefer === null ? [] : await navigator.serial.getPorts();
    try {
        port = granted.length === 1 ? granted[0] : await navigator.serial.requestPort();
    } catch (e) {
        throw new StepError('No port was chosen.', 'Press Connect and pick the flight controller\'s USB port.');
    }
    try {
        await openLink(port);
    } catch (e) {
        throw new StepError(`The port would not open: ${e.message}.`,
            'Close the Betaflight or INAV Configurator and any other program using the port, then press Connect again.');
    }
    state.fc = new FlightController(state.link);
    const listed = state.written ? null : flow().load();
    const info = await state.fc.identify();
    log(`flight controller: ${info.firmware} ${info.version}, board ${info.board}`);
    $('fc-line').textContent = `${info.firmware} ${info.version} on ${info.board}`;
    const warning = flow().warning(state.fc.flavor, info.version);
    $('fc-warning').textContent = warning || '';
    $('fc-warning').hidden = !warning;
    if (warning) log(warning, 'bad');
    await state.fc.enterCli();
    await state.fc.serialMap();
    const chosen = defaultPort(state.fc.ports, state.fc.flavor, prefer, state.product);
    await listed;
    renderSetup(chosen);
    show('step-setup');
    return chosen;
}

async function fetchJson(url) {
    try {
        const r = await fetch(url, {cache: 'no-store'});
        return r.ok ? await r.json() : null;
    } catch (e) {
        return null;
    }
}

async function loadManifest() {
    state.manifest = await fetchJson('manifest.json');
    state.boards = state.manifest ? manifestBoards(state.manifest) : [];
}

function renderSetup(chosen) {
    $('choose-image').before($('choose-receiver'));
    const list = $('port');
    list.replaceChildren(option('', 'Choose the UART'));
    for (const row of state.fc.ports) if (row.ident !== VCP) list.appendChild(option(String(row.ident), row.name));
    list.value = chosen === null ? '' : String(chosen);
    updateProduct();
    for (const f of Object.values(FLOWS)) $(f.pickBox).hidden = Boolean(state.written) || f !== flow();
    $('flash').textContent = state.written ? 'Verify' : flow().label;
    if (state.written) return updateFlash();
    flow().render();
}

function renderBoards() {
    fillMakers($('maker'), state.boards);
    $('manifest-none').hidden = state.boards.length > 0;
    $('manifest-pick').hidden = state.boards.length === 0;
    showBoards();
}

function fillMakers(select, boards) {
    select.replaceChildren(option('', 'Choose the manufacturer'));
    for (const m of new Set(boards.map((b) => b.manufacturer))) select.appendChild(option(m, m));
}

function fillBoards(select, boards, placeholder = 'Choose the board') {
    select.replaceChildren(option('', placeholder));
    for (const b of boards) select.appendChild(option(b.id, b.product_name));
}

function fillBoardsOf(select, boards, maker, placeholder) {
    fillBoards(select, boards.filter((b) => b.manufacturer === maker), placeholder);
    select.disabled = !maker;
}

function option(value, label) {
    const o = document.createElement('option');
    o.value = value;
    o.textContent = label;
    return o;
}

function chosenPort() {
    const v = $('port').value;
    return v === '' || !state.fc ? null : state.fc.ports.find((r) => r.ident === Number(v));
}

function updateFlash() {
    const row = chosenPort();
    const problem = row && portProblem(row, state.fc.flavor, state.product);
    $('port-problem').textContent = problem || '';
    $('port-problem').hidden = !problem;
    $('flash').disabled = !row || Boolean(problem) || (!state.written && !flow().chosen());
}

function showBoards() {
    fillBoardsOf($('board'), state.boards, $('maker').value);
    dropImage();
}

function dropImage() {
    state.image = null;
    updateFlash();
}

async function chooseBoard() {
    const board = state.boards.find((b) => b.id === $('board').value);
    if (board) await useListed(board);
    else dropImage();
}

async function sha256hex(bytes) {
    return hex(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)));
}

async function useListed(board) {
    if (!state.fetched.has(board.sha256)) state.fetched.clear();
    const bytes = await fetchOnce(state.fetched, board.file, board.sha256, board.product_name);
    if ($('board').value !== board.id) return;
    useImage(bytes, board.file, board.sha256, board);
}

function fetchOnce(cache, file, sha256, product) {
    if (!cache.has(sha256)) {
        const got = fetchChecked(file, sha256, product);
        cache.set(sha256, got);
        got.catch(() => cache.delete(sha256));
    }
    return cache.get(sha256);
}

async function fetchChecked(file, sha256, product) {
    const r = await fetch(file, {cache: 'no-store'});
    if (!r.ok) {
        log(`fetch ${file}: ${r.status}`, 'bad');
        throw new StepError(`The firmware for ${product} could not be downloaded (${r.status}).`,
            'Reload the page and try again.');
    }
    const bytes = new Uint8Array(await r.arrayBuffer());
    const sha = await sha256hex(bytes);
    if (sha !== sha256) {
        log(`fetch ${file}: SHA-256 ${sha}, the list names ${sha256}`, 'bad');
        throw new StepError(`The firmware downloaded for ${product} is not the one the list names.`,
            'Reload the page. If it happens again, the firmware list is out of date: report it.');
    }
    return bytes;
}

function useImage(bytes, source, sha, board) {
    const facts = imageFacts(bytes);
    if (facts.problem) throw new StepError(facts.problem, STALE_LIST);
    state.image = {...facts, bytes, board};
    log(`image ${facts.target}, ${facts.chip}, ${facts.size} bytes, from ${source}, SHA-256 ${sha}`);
    updateFlash();
}

async function flash() {
    setButtons(true);
    if (!state.written && !await flow().prepare()) return setButtons(false);
    const row = chosenPort();
    state.ident = row.ident;
    log(`opening passthrough on ${row.name} at ${RATE}`);
    const how = await state.fc.passthrough(state.ident, RATE, state.product);
    log(`passthrough open on ${row.name}, ${how}`, 'good');
    const device = await identifyDevice(state.link, log);
    if (state.written) {
        const verdict = judge(device);
        if (!verdict.ok) {
            state.written = null;
            throw new StepError(verdict.text, POWER_CYCLE + ' Then run the install again.');
        }
        setButtons(false);
        return;
    }
    const match = flow().match(device);
    log(match.text, match.ok ? 'good' : 'bad');
    if (match.ok) return write();
    showMismatch(deviceLabel(device, state.manifest), match.text);
}

function showMismatch(found, text) {
    $('device-line').textContent = found;
    $('mismatch-text').textContent = text;
    setButtons(false);
    show('step-mismatch');
}

async function startOver() {
    const fc = state.fc;
    if (fc && fc.inCli) {
        await fc.leave();
        log('left the CLI; the flight controller reboots and nothing was changed');
    } else if (fc && fc.forwarding) {
        log('the flight controller is still forwarding: power-cycle it before you connect again');
    }
    await closeLink();
    state.fc = null;
    state.path = null;
    state.image = null;
    state.stub = null;
    setButtons(false);
    show('step-path');
}

async function write() {
    setButtons(true);
    show('step-write');
    if (state.stub === null) {
        const name = await enterStub(state.link, log);
        const match = flow().stubMatch(name);
        if (match) log(match.text, match.ok ? 'good' : 'bad');
        if (match && !match.ok) {
            state.stub = name;
            return showMismatch(name, match.text);
        }
    }
    state.stub = null;
    const port = state.link.port;
    await closeLink();
    const started = Date.now();
    await writeImage(port, RATE, state.image.bytes, state.image.chip, (s) => log(s.trim()), progressBar);
    state.written = flow().written();
    state.image = null;
    state.fetched.clear();
    state.files.clear();
    log(`written and verified in ${((Date.now() - started) / 1000).toFixed(1)} s`, 'good');
    $('bar-text').textContent = 'Written. Waiting for triklet to start...';
    let booted = null;
    try {
        await openLink(port);
        booted = await flow().awaitBoot(state.link, log, BOOT_MS);
    } catch (e) {
        log(`could not ask the new image: ${e.message}`);
    }
    await closeLink();
    setButtons(false);
    const verdict = booted && judge(booted);
    if (verdict && verdict.ok) return;
    $('done-line').textContent = verdict ? verdict.text
        : 'triklet is written and its checksum verified, but it did not answer yet.';
    show('step-done');
}

function progressBar(written, total) {
    const f = total ? written / total : 0;
    $('bar').value = f;
    $('bar-text').textContent = `${Math.round(100 * f)} %`;
}

async function verify() {
    show('step-connect');
    if (await connect(state.ident) === state.ident) await flash();
}

function judge(d) {
    const verdict = state.written.verdict(d);
    log(`verify: ${describeDevice(d)}, written ${state.written.name}: ${verdict.text}`, verdict.ok ? 'good' : 'bad');
    if (verdict.ok) {
        $('verified-line').textContent = verdict.text;
        show('step-verified');
    }
    return verdict;
}

async function loadIntegrated() {
    const doc = await fetchJson('integrated/integrated.json');
    state.integrated = doc ? parseIntegrated(doc) : noList('The list of receiver firmware could not be loaded.');
    for (const r of state.integrated.refused) log(`ExpressLRS ${r.release} not offered: ${r.why}`, 'bad');
}

function rememberedOptions() {
    try {
        return JSON.parse(localStorage.getItem(OPTIONS_KEY)) || {};
    } catch (e) {
        return {};
    }
}

function remember(values) {
    try {
        localStorage.setItem(OPTIONS_KEY, JSON.stringify({...rememberedOptions(), ...values}));
    } catch (e) {  }
}

function renderReceivers() {
    const list = state.integrated;
    const releases = list.releases;
    $('receiver-none').textContent = list.problem ? `${list.problem} Reload the page.`
        : 'The list names no receiver this page can install. Reload the page.';
    $('receiver-none').hidden = releases.length > 0;
    $('receiver-pick').hidden = releases.length === 0;
    const select = $('release');
    select.replaceChildren(...releases.map((r) => option(r.release, `ExpressLRS ${r.release}`)));
    for (const r of list.refused) {
        const o = option('', `ExpressLRS ${r.release} (not offered by this page)`);
        o.disabled = true;
        select.appendChild(o);
    }
    showReceivers();
}

const chosenRelease = () => state.integrated.releases.find((r) => r.release === $('release').value);

const listedProducts = (release) => (release ? pathProducts(release, state.path || 'fc') : []);

function chosenProduct() {
    const release = chosenRelease();
    return release && listedProducts(release).find((p) => p.id === $('rx-product').value);
}

function showReceivers() {
    const release = chosenRelease();
    fillMakers($('rx-maker'), listedProducts(release));
    return showReceiversOf();
}

function showReceiversOf() {
    const release = chosenRelease();
    fillBoardsOf($('rx-product'), listedProducts(release), $('rx-maker').value, 'Choose the receiver');
    return showVariants();
}

function showVariants() {
    const product = chosenProduct();
    const variants = product ? variantsOf(product) : [];
    const select = $('rx-variant');
    select.replaceChildren(...(variants.length === 1 ? [] : [option('', 'Choose the region')]),
        ...variants.map((v) => option(v, variantName(v))));
    const kept = rememberedOptions().variant;
    if (variants.includes(kept)) select.value = kept;
    select.disabled = variants.length < 2;
    return chooseReceiver();
}

async function chooseReceiver() {
    state.pick = null;
    updateChoice();
    const release = chosenRelease();
    const product = chosenProduct();
    const variant = $('rx-variant').value;
    if (!release || !product || !variant) return;
    remember({variant});
    const family = familyOf(release, product, variant);
    if (!family) throw new StepError(`The list names no ${variant} firmware for ${product.product_name}.`, STALE_LIST);
    const path = state.path;
    const others = path && PATHS[path].take === 'all' ? otherParts(family) : [];
    const entries = [family, product.layout, ...others];
    for (const sha of state.files.keys()) {
        if (!entries.some((e) => e.sha256 === sha)) state.files.delete(sha);
    }
    const [firmware, layout, ...rest] = await Promise.all(entries.map((e) =>
        fetchOnce(state.files, `integrated/${e.file}`, e.sha256, product.product_name)));
    const again = () => chosenProduct() !== product || $('rx-variant').value !== variant || state.path !== path;
    if (again()) return;
    const facts = familyFacts(firmware, family);
    if (facts.problem) throw new StepError(facts.problem, STALE_LIST);
    const pick = {release, product, family, firmware, layoutJson: new TextDecoder().decode(layout), chip: facts.chip,
        data: others.length ? new Map(others.map((p, k) => [p.file, rest[k]])) : null};
    log(`receiver ${product.product_name}: ExpressLRS ${release.release} ${family.name} ${variant}, ` +
        `${facts.chip}, ${firmware.length} bytes, SHA-256 ${family.sha256}`);
    const check = await checkAssembly(pick, sha256hex);
    log(check.text, check.ok ? 'good' : 'bad');
    if (!check.ok) {
        throw new StepError('This page does not assemble the receiver\'s firmware as the list says it should.',
            STALE_LIST);
    }
    if (again()) return;
    state.pick = pick;
    updateChoice();
}

function updateChoice() {
    updateFlash();
    updatePaths();
}

function showOptions() {
    const {release, product, family} = state.pick;
    const kept = rememberedOptions();
    const defaults = release.default_options;
    $('options-line').textContent = `${product.product_name}, ExpressLRS ${release.release}, ` +
        variantName(family.variant);
    $('opt-wifi').value = kept.wifiInterval ?? defaults['wifi-on-interval'] ?? '';
    $('opt-lock').checked = kept.lock ?? defaults['lock-on-first-connection'] ?? true;
    $('opt-domain').replaceChildren(option('', 'Choose the domain'),
        ...DOMAINS.map((d) => option(String(d.value), d.name)));
    $('opt-domain').value = kept.domain ?? '';
    $('opt-domain-field').hidden = !family.takes_domain;
    $('options-problem').hidden = true;
    $('options-flash').textContent = state.path ? PATHS[state.path].label : 'Flash';
    $('options-fc-note').hidden = Boolean(state.path);
    $('options-wifi-note').hidden = state.path !== 'wifi';
    show('step-options');
}

async function optionsGo() {
    if (!state.path) return flash();
    if (!await prepareReceiverImage()) return;
    return PATHS[state.path].act();
}

function receiverInstall() {
    const {product, chip, data} = state.pick;
    const plan = installPlan(state.pick, state.image.bytes, data);
    if (plan.problem) throw new StepError(plan.problem, STALE_LIST);
    for (const p of plan.parts) log(`part ${p.file.split('/').pop()} at 0x${p.address.toString(16)}, ${p.data.length} bytes`);
    return {label: product.product_name, parts: plan.parts, chip};
}

function optionsForm() {
    return {phrase: $('opt-phrase').value, wifiInterval: $('opt-wifi').value, lock: $('opt-lock').checked,
        domain: $('opt-domain').value};
}

async function prepareReceiverImage() {
    const {release, family} = state.pick;
    const form = optionsForm();
    const made = optionsFrom(form, release.default_options, family.takes_domain);
    $('options-problem').textContent = made.problem || '';
    $('options-problem').hidden = !made.problem;
    if (made.problem) return false;
    remember(remembered(form));
    const discriminator = discriminatorFrom(crypto.getRandomValues(new Uint32Array(1))[0]);
    const image = productImage(state.pick, made.options, discriminator);
    if (image.problem) throw new StepError(image.problem, 'Change the option that made it so, then press Flash again.');
    state.image = {bytes: image.image, chip: state.pick.chip};
    log(`image for ${state.pick.product.product_name}: ${image.image.length} bytes, flash discriminator ${discriminator}`);
    return true;
}

function partsOf(name, board) {
    if (PATHS[name].take === 'app') return [{file: board.file, sha256: board.sha256}];
    const layout = partsLayout(board);
    if (layout.problem) throw new StepError(layout.problem, STALE_LIST);
    return layout.parts;
}

const HOLD_BOOT = 'hold its BOOT button (marked BOOT or B, not RST or R) while you plug it back in, then release it';
const PATHS = {
    usb: {
        boards: () => state.boards.filter((b) => b.first_install === 'usb'),
        byMaker: false,
        serial: true,
        take: 'all',
        act: () => pathInstall('usb'),
        label: 'Install',
        how: 'installed over USB',
        baud: 115200,
        watchdog: true,
        port: `Press Install and pick the board's USB port. If it is not listed, unplug the board, ${HOLD_BOOT}, ` +
            'or try another cable (some carry power only).',
        noAnswer: `Unplug the board, ${HOLD_BOOT}, then press Install again.`,
        done: 'and the board restarted',
    },
    uart: {
        boards: () => state.boards,
        byMaker: true,
        serial: true,
        take: 'all',
        act: () => pathInstall('uart'),
        label: 'Install',
        how: 'installed over UART',
        erase: () => $('uart-erase').checked,
        baud: 460800,
        port: 'Press Install and pick the adapter\'s port. If it is not listed, plug the adapter in again.',
        noAnswer: 'Unplug the adapter, hold the board\'s boot button while you plug it back in, release it, then ' +
            'press Install again. Check that the adapter\'s TX goes to the board\'s RX, and its RX to the ' +
            'board\'s TX.',
        done: 'power the board off and on to start it',
    },
    wifi: {
        boards: () => state.boards,
        byMaker: true,
        serial: false,
        take: 'app',
        act: wifiDownload,
        label: 'Download',
        how: 'saved for a Wi-Fi update',
    },
};

const picked = (name) => PATHS[name].boards().find((b) => b.id === $(`${name}-board`).value);

async function pathStart(name) {
    if (PATHS[name].serial) needSerial();
    state.path = name;
    await flow().path.start(name);
    updatePath(name);
    show(`step-${name}`);
}

async function startBoards(name) {
    await loadManifest();
    const boards = PATHS[name].boards();
    if (PATHS[name].byMaker) {
        fillMakers($(`${name}-maker`), boards);
        fillBoardsOf($(`${name}-board`), boards, '');
    } else {
        fillBoards($(`${name}-board`), boards);
    }
    $(`${name}-none`).hidden = boards.length > 0;
    $(`${name}-pick`).hidden = boards.length === 0;
}

async function startReceivers(name) {
    await loadIntegrated();
    const chooser = $('choose-receiver');
    $(`${name}-receiver`).appendChild(chooser);
    chooser.hidden = false;
    renderReceivers();
}

const pathKey = (name, board) =>
    [PATHS[name].take, board.id, board.sha256, ...board.parts.map((p) => p.sha256)].join();

function pathChosen(name) {
    const board = picked(name);
    return board && state.install && state.install.key === pathKey(name, board) ? state.install : null;
}

function updatePath(name) {
    $(`${name}-act`).textContent = flow().path.label(name);
    $(`${name}-act`).disabled = state.path !== name || !flow().path.ready(name);
}

const updatePaths = () => Object.keys(PATHS).forEach(updatePath);

const fetchPart = (part, board) => fetchOnce(state.parts, part.file, part.sha256, board.product_name);

async function pathChooseBoard(name) {
    updatePath(name);
    const board = picked(name);
    if (!board || pathChosen(name)) return;
    const wanted = partsOf(name, board);
    for (const sha of state.parts.keys()) {
        if (!board.parts.some((p) => p.sha256 === sha) && sha !== board.sha256) state.parts.delete(sha);
    }
    const parts = await Promise.all(wanted.map(async (p) => ({...p, data: await fetchPart(p, board)})));
    if ($(`${name}-board`).value !== board.id) return;
    const facts = imageFacts(parts.find((p) => p.file === board.file).data);
    if (facts.problem) throw new StepError(facts.problem, STALE_LIST);
    for (const p of parts) log(`part ${p.file}${p.offset ? ` at ${p.offset}` : ''}, ${p.data.length} bytes`);
    log(`image ${facts.target}, ${facts.chip}, for ${board.product_name}, ${PATHS[name].how}`);
    state.install = {key: pathKey(name, board), board, parts, chip: facts.chip};
    updatePath(name);
}

async function pathInstall(name) {
    const path = PATHS[name];
    const {label, parts, chip} = flow().path.install(name);
    setButtons(true);
    let port;
    try {
        port = await navigator.serial.requestPort();
    } catch (e) {
        throw new StepError('No port was chosen.', path.port);
    }
    show('step-write');
    const started = Date.now();
    const erase = Boolean(path.erase && path.erase());
    const restarted = await installParts(port, parts, chip,
        {baud: path.baud, noAnswer: path.noAnswer, watchdog: Boolean(path.watchdog), erase}, (s) => log(s.trim()),
        progressBar);
    state.image = null;
    log(`installed and verified in ${((Date.now() - started) / 1000).toFixed(1)} s` +
        `${erase ? ', the chip erased first' : ''}`, 'good');
    $('installed-line').textContent = `triklet for ${label} is written, every part's checksum ` +
        `verified; ${restarted ? path.done : 'power the board off and on to start it'}.`;
    setButtons(false);
    show('step-installed');
}

async function wifiDownload() {
    const {label, data, sha256, name} = flow().path.file();
    const url = URL.createObjectURL(new Blob([data], {type: 'application/octet-stream'}));
    const a = document.createElement('a');
    a.href = url;
    a.download = name;
    a.click();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
    log(`saved ${name} for ${label}, ${data.length} bytes, SHA-256 ${sha256 || await sha256hex(data)}`, 'good');
    show('step-wifi');
}

const run = (fn) => () => { clearProblem(); return fn().catch(fail); };
$('connect').onclick = run(() => connect());
$('flash').onclick = run(() => (state.written ? flash() : flow().next()));
$('cancel').onclick = run(startOver);
$('cancel-write').onclick = run(startOver);
$('write-anyway').onclick = run(write);
$('options-flash').onclick = run(optionsGo);
$('options-back').onclick = () => show(state.path ? `step-${state.path}` : 'step-setup');
$('options-cancel').onclick = run(startOver);
$('release').onchange = run(showReceivers);
$('rx-maker').onchange = run(showReceiversOf);
$('rx-product').onchange = run(showVariants);
$('rx-variant').onchange = run(chooseReceiver);
for (const input of document.querySelectorAll('input[name=product]')) {
    input.onchange = () => {
        state.product = input.value;
        updateProduct();
    };
}
$('problem-again').onclick = run(startOver);
$('port').onchange = updateFlash;
$('maker').onchange = showBoards;
$('board').onchange = run(chooseBoard);
$('verify').onclick = run(verify);
$('again').onclick = () => { state.written = null; show('step-path'); };
$('path-fc').onclick = () => {
    state.path = null;
    show('step-connect');
};
$('connect-back').onclick = () => show('step-path');
for (const name of Object.keys(PATHS)) {
    $(`${name}-start`).onclick = run(() => pathStart(name));
    $(`${name}-board`).onchange = run(() => pathChooseBoard(name));
    $(`${name}-cancel`).onclick = run(startOver);
    $(`${name}-act`).onclick = run(() => flow().path.next(name));
    if (PATHS[name].byMaker) {
        const makers = $(`${name}-maker`);
        makers.onchange = () => {
            fillBoardsOf($(`${name}-board`), PATHS[name].boards(), makers.value);
            updatePath(name);
        };
    }
}
$('installed-again').onclick = () => show('step-path');
$('copy-log').onclick = async () => {
    const button = $('copy-log');
    const lines = [...$('log').children].map((d) => d.textContent);
    const head = [`triklet web flasher log, ${new Date().toISOString()}`, navigator.userAgent, ''];
    try {
        await navigator.clipboard.writeText([...head, ...lines, ''].join('\n'));
        button.textContent = 'Copied';
    } catch (e) {
        button.textContent = 'Copy failed';
    }
    setTimeout(() => { button.textContent = 'Copy to clipboard'; }, 2000);
};

$('theme').onclick = () => {
    const root = document.documentElement;
    root.dataset.theme = root.dataset.theme === 'light' ? 'dark' : 'light';
    try { localStorage.setItem('trikletTheme', root.dataset.theme); } catch (e) {  }
};
updateProduct();
show('step-path');
