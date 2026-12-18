import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';

import {AssemblyError, FORMAT, assemble, encode, optionsJson, uid} from '../js/assemble.js';

const VECTORS = JSON.parse(readFileSync(new URL('./assemble_vectors.json', import.meta.url), 'utf8'));
const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');
const FIRMWARES = Object.fromEntries(Object.entries(VECTORS.firmwares)
    .map(([name, h]) => [name, Uint8Array.from(h.match(/../g), (b) => parseInt(b, 16))]));

const inputs = (v) => ({firmware: FIRMWARES[v.firmware], productName: v.product_name, deviceName: v.device_name,
    options: v.options, layoutJson: v.layout_json, discriminator: v.discriminator, priorTargetName: v.prior_target_name});

test('the vectors are of the format this port assembles', () => {
    assert.equal(VECTORS.format, FORMAT);
});

test('a binding phrase gives the UID upstream derives', () => {
    for (const {phrase, uid: want} of VECTORS.uid) assert.deepEqual(uid(phrase), want, JSON.stringify(phrase));
});

for (const v of VECTORS.cases) {
    test(`assembly: ${v.name}`, () => {
        if (v.refused) {
            assert.throws(() => assemble(inputs(v)), AssemblyError);
            return;
        }
        assert.equal(optionsJson(v.options, v.discriminator), v.options_json);
        const image = assemble(inputs(v));
        assert.equal(image.length, v.size);
        assert.equal(sha256(image), v.sha256);
    });
}

test('a number that is not an integer is refused, not written as JavaScript writes it', () => {
    assert.throws(() => encode({a: 1.5}), AssemblyError);
    assert.throws(() => encode({n: 2 ** 53}), AssemblyError);
});
