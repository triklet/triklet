// The installation page: one passthrough, read-only to the flight controller.
// Connect, choose the UART and the board, then Flash: open passthrough,
// identify the device, check it against the board, write. Every step that
// cannot go on says what it saw and what the user does next. The verdicts are
// protocol.js's; this file runs the flow and paints it.
//
// The steps, and what moves between them. The page opens on the paths:
//   step-path      Betaflight / INAV passthrough          -> step-connect
//                  Direct USB, UART, Wi-Fi: pathStart()   -> step-usb, step-uart, step-wifi
// Betaflight / INAV passthrough:
//   step-connect   Connect: connect()                     -> step-setup
//                  Back                                   -> step-path
//   step-setup     Flash: flash()                         -> step-write when the device matches the board,
//                                                            step-mismatch when not, the verdict on a verify
//                  Cancel: startOver()                    -> step-path
//   step-mismatch  Write anyway: write()                  -> step-write
//                  Cancel: startOver()                    -> step-path
//   step-write     (no buttons)                           -> step-verified when the new image answers,
//                                                            otherwise step-done
//   step-done      Verify: verify(), after a power cycle  -> step-setup, then the verdict
//   step-verified  Start again                            -> step-path
// Direct USB (the first install of a board that never ran ExpressLRS) and UART:
//   step-usb, step-uart  Install: pathInstall()           -> step-write, then step-installed
//                  Cancel: startOver()                    -> step-path
//   step-installed Start again                            -> step-path
// Wi-Fi:
//   step-wifi      Download: wifiDownload()               (stays; the file is saved)
//                  Cancel: startOver()                    -> step-path
// A failure shows the problem box over whatever step was showing; its Start
// again is startOver(). state.written outlives a failure: until Start again on
// step-verified, or a wrong verdict, Flash verifies the write instead.

import {POWER_CYCLE, StepError} from './errors.js';
import {FlightController} from './fc.js';
import {installParts, writeImage} from './flash.js';
import {Link} from './link.js';
import {awaitBridge, enterStub, identifyDevice} from './device.js';
import {
    VCP, defaultPort, describeDevice, deviceLabel, hex, imageFacts, imageMatch, manifestBoards, partsLayout,
    portProblem, writeVerdict,
} from './protocol.js';

const RATE = 420000; // the receiver's CRSF rate; the whole session runs at it
const BOOT_MS = 15000; // how long the new image has to start and answer
const $ = (id) => document.getElementById(id);
const STALE_LIST = 'The firmware list is out of date: report it.';

const state = {
    link: null, fc: null, ident: null, manifest: null,
    boards: [], // manifestBoards of the manifest
    fetched: new Map(), // SHA-256 -> the chosen image's bytes (a promise), checked against it; emptied by a write
    image: null, // the chosen image's facts, bytes and board, until it is written
    written: null, // the image this session wrote; Flash verifies it
    install: null, // a path's board and its parts, fetched and checked; kept for a retry
    parts: new Map(), // SHA-256 -> a part's bytes (a promise), checked; the parts of the board last chosen
};

// ---- the log and the steps --------------------------------------------------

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

// Each step's place in the progress row.
const STAGE = {
    'step-path': 1, 'step-connect': 1, 'step-setup': 2, 'step-mismatch': 2, 'step-write': 3, 'step-done': 4,
    'step-verified': 4, 'step-usb': 2, 'step-uart': 2, 'step-wifi': 2, 'step-installed': 4,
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
}

function clearProblem() {
    $('problem').hidden = true;
}

// The FC's USB port is a virtual COM port: the host's rate is nominal and the
// FC forwards at the rate passthrough opened with, so 115200 serves MSP, the
// CLI and the passthrough alike.
async function openLink(port) {
    state.link = new Link(port);
    state.link.onBytes = rawLog;
    await state.link.open(115200);
}

async function closeLink() {
    if (state.link) await state.link.close();
    state.link = null;
}

// ---- step 1: the flight controller ------------------------------------------

function needSerial() {
    if (!('serial' in navigator)) {
        throw new StepError('This browser has no Web Serial.',
            'Open the page in desktop Chrome or Edge. Other browsers can install through Setup\'s update instead.');
    }
}

// prefer: the UART of a verify; the port the user granted before is reused when
// it is the only one, and that UART is the default. Returns the UART selected.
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
    const listed = state.written ? null : loadManifest(); // fetched while the FC answers
    const info = await state.fc.identify();
    log(`flight controller: ${info.firmware} ${info.version}, board ${info.board}`);
    $('fc-line').textContent = `${info.firmware} ${info.version} on ${info.board}`;
    await state.fc.enterCli();
    await state.fc.serialMap();
    const chosen = defaultPort(state.fc.ports, state.fc.flavor, prefer);
    await listed;
    renderSetup(chosen);
    show('step-setup');
    return chosen;
}

// ---- step 2: the UART and the board -----------------------------------------

async function loadManifest() {
    try {
        const r = await fetch('manifest.json', {cache: 'no-store'});
        state.manifest = r.ok ? await r.json() : null;
    } catch (e) {
        state.manifest = null;
    }
    state.boards = state.manifest ? manifestBoards(state.manifest) : [];
}

// chosen: the port selected for the user to confirm, from defaultPort. Every
// UART can be chosen; one that cannot carry the passthrough says why, and how
// to put it right, and Flash stays off. A verify needs no image.
function renderSetup(chosen) {
    const list = $('port');
    list.replaceChildren(option('', 'Choose the UART'));
    for (const row of state.fc.ports) if (row.ident !== VCP) list.appendChild(option(String(row.ident), row.name));
    list.value = chosen === null ? '' : String(chosen);
    $('choose-image').hidden = Boolean(state.written);
    $('flash').textContent = state.written ? 'Verify' : 'Flash';
    if (state.written) return updateFlash();
    fillMakers($('maker'), state.boards);
    $('manifest-none').hidden = state.boards.length > 0;
    $('manifest-pick').hidden = state.boards.length === 0;
    showBoards();
}

function fillMakers(select, boards) {
    select.replaceChildren(option('', 'Choose the manufacturer'));
    for (const m of new Set(boards.map((b) => b.manufacturer))) select.appendChild(option(m, m));
}

function fillBoards(select, boards) {
    select.replaceChildren(option('', 'Choose the board'));
    for (const b of boards) select.appendChild(option(b.id, b.product_name));
}

// The boards under the chosen manufacturer; none until one is chosen.
function fillBoardsOf(select, boards, maker) {
    fillBoards(select, boards.filter((b) => b.manufacturer === maker));
    select.disabled = !maker;
}

function option(value, label) {
    const o = document.createElement('option');
    o.value = value;
    o.textContent = label;
    return o;
}

// The chosen UART's row, or null.
function chosenPort() {
    const v = $('port').value;
    return v === '' || !state.fc ? null : state.fc.ports.find((r) => r.ident === Number(v));
}

function updateFlash() {
    const row = chosenPort();
    const problem = row && portProblem(row, state.fc.flavor);
    $('port-problem').textContent = problem || '';
    $('port-problem').hidden = !problem;
    $('flash').disabled = !row || Boolean(problem) || (!state.written && !state.image);
}

// The board list for the chosen manufacturer; the image is dropped until a
// board chooses one again.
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

// The chosen board's image, fetched and checked once per SHA-256: boards that
// share an image, and the same board after Start again, reuse it.
async function useListed(board) {
    if (!state.fetched.has(board.sha256)) {
        state.fetched.clear(); // only the chosen image is kept
        const got = fetchChecked(board.file, board.sha256, board.product_name);
        state.fetched.set(board.sha256, got);
        got.catch(() => state.fetched.delete(board.sha256));
    }
    const bytes = await state.fetched.get(board.sha256);
    if ($('board').value !== board.id) return; // another board was chosen meanwhile
    useImage(bytes, board.file, board.sha256, board);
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

// The image's own facts; whether it suits the device is checked once Flash has
// asked the device.
function useImage(bytes, source, sha, board) {
    const facts = imageFacts(bytes);
    if (facts.problem) throw new StepError(facts.problem, STALE_LIST);
    state.image = {...facts, bytes, board};
    log(`image ${facts.target}, ${facts.chip}, ${facts.size} bytes, from ${source}, SHA-256 ${sha}`);
    updateFlash();
}

// ---- Flash: the passthrough, the device, the check --------------------------

async function flash() {
    setButtons(true);
    const row = chosenPort();
    state.ident = row.ident;
    log(`opening passthrough on ${row.name} at ${RATE}`);
    // passthrough() refuses a port the map does not show as ready, whatever the
    // page allowed to be picked.
    const how = await state.fc.passthrough(state.ident, RATE);
    log(`passthrough open on ${row.name}, ${how}`, 'good');
    const device = await identifyDevice(state.link, log);
    if (state.written) {
        const verdict = judge(device);
        if (!verdict.ok) {
            // The write did not take: the next Flash is an install again, not a verify.
            state.written = null;
            throw new StepError(verdict.text, POWER_CYCLE + ' Then run the install again.');
        }
        setButtons(false);
        return;
    }
    const match = imageMatch(device, state.image.target, state.manifest, state.image.board);
    log(match.text, match.ok ? 'good' : 'bad');
    if (match.ok) return write();
    $('device-line').textContent = deviceLabel(device, state.manifest);
    $('mismatch-text').textContent = match.text;
    setButtons(false);
    show('step-mismatch');
}

// Cancel, and Start again on the problem box: back to Connect from wherever
// the session stopped. The log says what the FC is left doing.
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
    state.image = null;
    setButtons(false);
    show('step-path');
}

// ---- step 3: the write ------------------------------------------------------

async function write() {
    setButtons(true);
    show('step-write');
    await enterStub(state.link, log);
    // esptool-js opens the port itself.
    const port = state.link.port;
    await closeLink();
    const started = Date.now();
    await writeImage(port, RATE, state.image.bytes, state.image.chip, (s) => log(s.trim()), progressBar);
    state.written = state.image.target;
    state.image = null;
    state.fetched.clear();
    log(`written and verified in ${((Date.now() - started) / 1000).toFixed(1)} s`, 'good');
    $('bar-text').textContent = 'Written. Waiting for triklet to start...';
    // The FC is still forwarding: ask the new image through the same passthrough.
    let booted = null;
    try {
        await openLink(port);
        booted = await awaitBridge(state.link, log, BOOT_MS);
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

// ---- step 4: verify after the power cycle -----------------------------------

async function verify() {
    show('step-connect');
    // The same UART as the write, when it is still usable; otherwise the user
    // picks one and presses Verify.
    if (await connect(state.ident) === state.ident) await flash();
}

// writeVerdict on the device that answered, logged; on success the verified
// step shows it.
function judge(d) {
    const verdict = writeVerdict(d, state.written);
    log(`verify: ${describeDevice(d)}, written ${state.written}: ${verdict.text}`, verdict.ok ? 'good' : 'bad');
    if (verdict.ok) {
        $('verified-line').textContent = verdict.text;
        show('step-verified');
    }
    return verdict;
}

// ---- the other paths: direct USB, UART, Wi-Fi ---------------------------------

// What a path takes of a board: every part, laid out for a write through the
// ROM, or the app alone.
function partsOf(name, board) {
    if (PATHS[name].take === 'app') return [{file: board.file, sha256: board.sha256}];
    const layout = partsLayout(board);
    if (layout.problem) throw new StepError(layout.problem, STALE_LIST);
    return layout.parts;
}

// Each path's boards, what it takes of one, and what its button does. Direct USB
// lists by name the boards that never ran ExpressLRS: on that path the
// manufacturer says nothing. UART and Wi-Fi serve every board, by manufacturer.
// Only the user chooses the board, as on the flight controller's path. The
// button of each step is `<path>-act`.
// Direct USB's way back into the ROM, said once.
const HOLD_BOOT = 'hold its BOOT button (marked BOOT or B, not RST or R) while you plug it back in, then release it';
const PATHS = {
    usb: {
        boards: () => state.boards.filter((b) => b.first_install === 'usb'),
        byMaker: false,
        serial: true,
        take: 'all',
        act: () => pathInstall('usb'),
        how: 'installed over USB',
        baud: 115200, // a USB serial port's rate is nominal; 115200 is the ROM's, so no change is asked
        watchdog: true, // its USB reset keeps the boot mode the board was plugged in with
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
        how: 'installed over UART',
        baud: 460800, // the ExpressLRS Configurator's UART rate
        port: 'Press Install and pick the adapter\'s port. If it is not listed, plug the adapter in again.',
        noAnswer: 'Unplug the adapter, hold the board\'s boot button while you plug it back in, release it, then ' +
            'press Install again. Check that the adapter\'s TX goes to the board\'s RX, and its RX to the ' +
            'board\'s TX.',
        done: 'power the board off and on to start it',
    },
    wifi: {
        boards: () => state.boards,
        byMaker: true,
        serial: false, // it only saves a file
        take: 'app', // the app alone
        act: wifiDownload,
        how: 'saved for a Wi-Fi update',
    },
};

// The board chosen on a path, or undefined.
const picked = (name) => PATHS[name].boards().find((b) => b.id === $(`${name}-board`).value);

async function pathStart(name) {
    if (PATHS[name].serial) needSerial();
    await loadManifest();
    const boards = PATHS[name].boards();
    if (PATHS[name].byMaker) {
        fillMakers($(`${name}-maker`), boards);
        fillBoardsOf($(`${name}-board`), boards, '');
    } else {
        fillBoards($(`${name}-board`), boards);
    }
    updatePath(name);
    $(`${name}-none`).hidden = boards.length > 0;
    $(`${name}-pick`).hidden = boards.length === 0;
    show(`step-${name}`);
}

// What a path takes of a board as the list now loaded names it: Direct USB and
// UART take the same parts, so a board checked on one is ready on the other.
const pathKey = (name, board) =>
    [PATHS[name].take, board.id, board.sha256, ...board.parts.map((p) => p.sha256)].join();

// The checked firmware of the board now chosen on a path, if there is one. It
// outlives Cancel and a failure, so a retry downloads nothing again.
function pathChosen(name) {
    const board = picked(name);
    return board && state.install && state.install.key === pathKey(name, board) ? state.install : null;
}

function updatePath(name) {
    $(`${name}-act`).disabled = !pathChosen(name);
}

const updatePaths = () => Object.keys(PATHS).forEach(updatePath);

// A part's bytes, fetched and checked once per SHA-256 while its board is the
// one chosen: choosing it again, or on another path, downloads nothing.
function fetchPart(part, board) {
    if (!state.parts.has(part.sha256)) {
        const got = fetchChecked(part.file, part.sha256, board.product_name);
        state.parts.set(part.sha256, got);
        got.catch(() => state.parts.delete(part.sha256));
    }
    return state.parts.get(part.sha256);
}

// What a path writes of a board, fetched and checked against the list before
// its button is offered. The app's own bytes name its chip.
async function pathChooseBoard(name) {
    updatePath(name);
    const board = picked(name);
    if (!board || pathChosen(name)) return;
    const wanted = partsOf(name, board);
    for (const sha of state.parts.keys()) { // only the chosen board's parts are kept
        if (!board.parts.some((p) => p.sha256 === sha) && sha !== board.sha256) state.parts.delete(sha);
    }
    const parts = await Promise.all(wanted.map(async (p) => ({...p, data: await fetchPart(p, board)})));
    if ($(`${name}-board`).value !== board.id) return; // another board was chosen meanwhile
    const facts = imageFacts(parts.find((p) => p.file === board.file).data);
    if (facts.problem) throw new StepError(facts.problem, STALE_LIST);
    for (const p of parts) log(`part ${p.file}${p.offset ? ` at ${p.offset}` : ''}, ${p.data.length} bytes`);
    log(`image ${facts.target}, ${facts.chip}, for ${board.product_name}, ${PATHS[name].how}`);
    state.install = {key: pathKey(name, board), board, parts, chip: facts.chip};
    updatePath(name);
}

// Direct USB and UART: every part written by esptool-js through the ROM.
async function pathInstall(name) {
    const path = PATHS[name];
    setButtons(true);
    let port;
    try {
        port = await navigator.serial.requestPort();
    } catch (e) {
        throw new StepError('No port was chosen.', path.port);
    }
    const {board, parts, chip} = pathChosen(name);
    show('step-write');
    const started = Date.now();
    const restarted = await installParts(port, parts, chip,
        {baud: path.baud, noAnswer: path.noAnswer, watchdog: Boolean(path.watchdog)}, (s) => log(s.trim()),
        progressBar);
    log(`installed and verified in ${((Date.now() - started) / 1000).toFixed(1)} s`, 'good');
    $('installed-line').textContent = `triklet for ${board.product_name} is written, every part's checksum ` +
        `verified; ${restarted ? path.done : 'power the board off and on to start it'}.`;
    setButtons(false);
    show('step-installed');
}

// Wi-Fi: the app, checked, saved for the device's own update page. The file is
// named by the board, never by the image.
async function wifiDownload() {
    const {board, parts} = pathChosen('wifi');
    const url = URL.createObjectURL(new Blob([parts[0].data], {type: 'application/octet-stream'}));
    const a = document.createElement('a');
    a.href = url;
    a.download = `triklet-${board.product_name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '')}.bin`;
    a.click();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
    log(`saved ${a.download} for ${board.product_name}, SHA-256 ${board.sha256}`, 'good');
}

// ---- wiring -----------------------------------------------------------------

const run = (fn) => () => { clearProblem(); return fn().catch(fail); };
$('connect').onclick = run(() => connect());
$('flash').onclick = run(flash);
$('cancel').onclick = run(startOver);
$('cancel-write').onclick = run(startOver);
$('write-anyway').onclick = run(write);
$('problem-again').onclick = run(startOver);
$('port').onchange = updateFlash;
$('maker').onchange = showBoards;
$('board').onchange = run(chooseBoard);
$('verify').onclick = run(verify);
$('again').onclick = () => { state.written = null; show('step-path'); };
$('path-fc').onclick = () => show('step-connect');
$('connect-back').onclick = () => show('step-path');
for (const name of Object.keys(PATHS)) {
    $(`${name}-start`).onclick = run(() => pathStart(name));
    $(`${name}-board`).onchange = run(() => pathChooseBoard(name));
    $(`${name}-cancel`).onclick = run(startOver);
    $(`${name}-act`).onclick = run(PATHS[name].act);
    if (PATHS[name].byMaker) {
        const makers = $(`${name}-maker`);
        makers.onchange = () => {
            fillBoardsOf($(`${name}-board`), PATHS[name].boards(), makers.value);
            updatePath(name);
        };
    }
}
$('installed-again').onclick = () => show('step-path');
// The log as text for a bench record or an issue, headed by when and in what browser.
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
    try { localStorage.setItem('trikletTheme', root.dataset.theme); } catch (e) { /* a private window */ }
};
show('step-path');
