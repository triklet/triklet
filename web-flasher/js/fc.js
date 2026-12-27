import {
    BRIDGE, FIRMWARES, MSP_BOARD_INFO, MSP_FC_VARIANT, MSP_FC_VERSION, cliAllowed, echoProblem, flavorOf, mspReply,
    mspRequest, parseSerialMap, passthroughEcho, passthroughLines, passthroughRefusal, text,
} from './protocol.js';
import {POWER_CYCLE, StepError} from './errors.js';
import {leftForwarding} from './device.js';

export class FlightController {
    constructor(link) {
        this.link = link;
        this.flavor = null;
        this.inCli = false;
        this.forwarding = false;
        this.ports = [];
    }

    async _msp(cmd) {
        for (let i = 0; i < 3; i++) {
            await this.link.write(mspRequest(cmd));
            const reply = await this.link.until(500, (b) => mspReply(b, cmd));
            if (reply) return reply;
        }
        return null;
    }

    async identify() {
        this.link.clear();
        const variant = await this._msp(MSP_FC_VARIANT);
        if (!variant) {
            if (await leftForwarding(this.link)) {
                throw new StepError('The flight controller is still in passthrough from an earlier attempt: the ' +
                    'receiver answered instead of the flight controller.', POWER_CYCLE);
            }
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

    async leave() {
        if (!this.inCli) return;
        try {
            await this.cli('exit', 200);
        } catch (e) {  }
        this.inCli = false;
    }

    async passthrough(ident, baud, product = BRIDGE) {
        if (this.forwarding) {
            throw new StepError('The flight controller is still forwarding from the last attempt, so it cannot ' +
                'open passthrough again.', POWER_CYCLE);
        }
        const refusal = passthroughRefusal(this.ports, ident, this.flavor, product);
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
            const bad = echoProblem(echo, ident, baud, out, product);
            if (bad) throw new StepError(bad.problem, bad.advice);
            return `confirmed by the FC: port ${ident}` +
                (echo.alreadyOpen ? ', already open at its own rate' : echo.baud ? ` at ${echo.baud}` : '');
        }
        throw new StepError('The flight controller refused both forms of the passthrough command.', POWER_CYCLE);
    }
}
