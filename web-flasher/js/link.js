// One open Web Serial port: bytes in a buffer as they arrive, writes in order.
// The page holds the FC's USB port through this until it hands the port to
// esptool-js, which opens it again itself.

// Far more than any reply the page waits for.
const KEEP = 0x10000;

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

export class Link {
    constructor(port) {
        this.port = port;
        this.chunks = []; // bytes in, oldest first; joined only when a read looks
        this.held = 0;
        this.reader = null;
        this.loop = null;
        this.arrived = null; // wakes a waiting read when bytes come in
        this.onBytes = null; // the page's raw log
    }

    async open(baud) {
        await this.port.open({baudRate: baud, bufferSize: 8192});
        this.loop = this._readLoop();
    }

    async _readLoop() {
        while (this.port.readable) {
            this.reader = this.port.readable.getReader();
            try {
                for (;;) {
                    const {value, done} = await this.reader.read();
                    if (done) return;
                    if (value && value.length) this._take(value);
                }
            } catch (e) {
                // A framing or overrun error leaves the stream readable; anything
                // else ends it.
                if (!['BufferOverrunError', 'FramingError', 'BreakError', 'ParityError'].includes(e.name)) return;
            } finally {
                this.reader.releaseLock();
                this.reader = null;
            }
        }
    }

    _take(value) {
        // Bytes nobody reads (a bound receiver's CRSF while the user chooses an
        // image) are kept only up to about KEEP, oldest chunks dropped first.
        this.chunks.push(value);
        this.held += value.length;
        while (this.held - this.chunks[0].length >= KEEP) this.held -= this.chunks.shift().length;
        if (this.onBytes) this.onBytes(value, 'in');
        if (this.arrived) this.arrived();
    }

    async write(bytes) {
        const writer = this.port.writable.getWriter();
        try {
            await writer.write(bytes);
        } finally {
            writer.releaseLock();
        }
        if (this.onBytes) this.onBytes(bytes, 'out');
    }

    get buf() {
        if (this.chunks.length !== 1) {
            const buf = new Uint8Array(this.held);
            let at = 0;
            for (const c of this.chunks) { buf.set(c, at); at += c.length; }
            this.chunks = [buf];
        }
        return this.chunks[0];
    }

    clear() {
        this.chunks = [];
        this.held = 0;
    }

    // Collect bytes for up to ms, or until done(bytes) is true. done runs once
    // now and again only when bytes arrive.
    async collect(ms, done = () => false) {
        const deadline = Date.now() + ms;
        while (!done(this.buf) && Date.now() < deadline) {
            await new Promise((r) => {
                const t = setTimeout(r, deadline - Date.now());
                this.arrived = () => { clearTimeout(t); r(); };
            });
            this.arrived = null;
        }
        const got = this.buf;
        this.clear();
        return got;
    }

    // The first non-null parse(bytes) within ms, or null.
    async until(ms, parse) {
        let found = null;
        await this.collect(ms, (b) => (found = parse(b)) !== null);
        return found;
    }

    async close() {
        if (this.reader) {
            try {
                await this.reader.cancel();
            } catch (e) { /* already gone */ }
        }
        if (this.loop) await this.loop;
        try {
            await this.port.close();
        } catch (e) { /* already closed */ }
    }
}
