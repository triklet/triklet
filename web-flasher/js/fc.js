// The flight controller, read and never changed. Every CLI line goes through
// cli(), which refuses anything outside protocol.cliAllowed().

import {
    FIRMWARES, MSP_BOARD_INFO, MSP_FC_VARIANT, MSP_FC_VERSION, cliAllowed, echoProblem, flavorOf, mspReply,
    mspRequest, parseSerialMap, passthroughEcho, passthroughLines, passthroughRefusal, text,
} from './protocol.js';
import {POWER_CYCLE, StepError} from './errors.js';
import {leftForwarding} from './device.js';

export class FlightController {
    constructor(link) {
        this.link = link;
        this.flavor = null;
        this.inCli = false;
        this.forwarding = false; // passthrough is open: only a power cycle ends it
        this.ports = []; // the serial map this session read; passthrough opens only a port in it
    }

    async _msp(cmd) {
        for (let i = 0; i < 3; i++) {
            await this.link.write(mspRequest(cmd));
            const reply = await this.link.until(500, (b) => mspReply(b, cmd));
            if (reply) return reply;
        }
        return null;
    }

    // MSP_FC_VARIANT, _VERSION and _BOARD_INFO: which firmware, and which board.
    async identify() {
        this.link.clear();
        const variant = await this._msp(MSP_FC_VARIANT);
        if (!variant) {
            if (await leftForwarding(this.link)) {
                throw new StepError('The flight controller is still in passthrough from an earlier attempt: the ' +
                    'receiver answered instead of the flight controller.', POWER_CYCLE);
            }
            // Still possibly in passthrough: an unpowered device answers no probe.
            throw new StepError('The flight controller did not answer MSP on this port.',
                'Close the Betaflight or INAV Configurator (only one program can hold the port), check you ' +
                'picked the flight controller\'s USB port, then press Connect again. If the FC was left in ' +
                'passthrough by an earlier attempt: ' + POWER_CYCLE);
        }
        this.flavor = flavorOf(variant);
        if (!this.flavor) {
            throw new StepError(`The flight controller runs "${text(variant)}", which is neither Betaflight nor INAV.`,
                'The page supports Betaflight and INAV flight controllers only.');
        }
        const version = await this._msp(MSP_FC_VERSION);
        const board = await this._msp(MSP_BOARD_INFO);
        return {
            firmware: FIRMWARES[this.flavor].name,
            version: version && version.length >= 3 ? `${version[0]}.${version[1]}.${version[2]}` : '?',
            board: board && board.length >= 4 ? text(board.slice(0, 4)) : '?',
        };
    }

    // '#' enters the CLI from MSP; its newline makes it work from inside the CLI
    // too. The prompt is "# " at the start of a line.
    async cli(line, ms = 3000, until = (s) => s.replace(/ +$/, '').endsWith('\n#') || s.endsWith('# ')) {
        if (!cliAllowed(line)) throw new Error(`refusing to send "${line}" to the flight controller`);
        await this.link.write(new TextEncoder().encode(`${line}\n`));
        return text(await this.link.collect(ms, (b) => until(text(b))));
    }

    async enterCli() {
        this.link.clear();
        const out = await this.cli('#');
        if (!/#\s*$/.test(out)) {
            throw new StepError('The flight controller did not open its CLI.',
                'Close any other program using the port and press Connect again. ' + POWER_CYCLE);
        }
        this.inCli = true;
    }

    async serialMap() {
        const rows = parseSerialMap(await this.cli('serial'));
        if (!rows.length) {
            throw new StepError('The flight controller listed no serial ports.', POWER_CYCLE);
        }
        this.ports = rows;
    }

    // Leaving the CLI reboots the FC and changes nothing. Only before passthrough.
    async leave() {
        if (!this.inCli) return;
        try {
            await this.cli('exit', 200);
        } catch (e) { /* the FC is already rebooting */ }
        this.inCli = false;
    }

    // Open passthrough on ident at baud and prove from the FC's echo that it
    // is that port. A port the map did not list as ready (one with any
    // function on, the aircraft's receiver among them) is refused before the
    // command is sent; a wrong port or an already-open port is refused before
    // a byte is sent to the receiver.
    async passthrough(ident, baud) {
        const refusal = passthroughRefusal(this.ports, ident, this.flavor);
        if (refusal) {
            throw new StepError(refusal,
                'Put the port right as it says, or choose another UART. The flight controller is still in its CLI; ' +
                'nothing was sent.');
        }
        for (const line of passthroughLines(ident, baud, this.flavor)) {
            const out = await this.cli(line, 4000, (s) => s.includes('Forwarding') || s.includes('Invalid port'));
            const echo = passthroughEcho(out + text(await this.link.collect(300)));
            if (echo.kind === 'invalid') continue;
            if (echo.kind === 'none') {
                throw new StepError(`The flight controller did not start passthrough: ${out.trim() || 'no answer'}.`,
                    POWER_CYCLE);
            }
            this.inCli = false;
            this.forwarding = true;
            // The echo is the proof of where the bytes go.
            const bad = echoProblem(echo, ident, baud, out);
            if (bad) throw new StepError(bad.problem, bad.advice);
            return `confirmed by the FC: port ${echo.port}` + (echo.baud ? ` at ${echo.baud}` : '');
        }
        throw new StepError('The flight controller refused both forms of the passthrough command.', POWER_CYCLE);
    }
}
