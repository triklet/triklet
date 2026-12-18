import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';

import {FORMAT, uid} from '../js/assemble.js';
import {
    DOMAINS, checkAssembly, discriminatorFrom, familyFacts, familyOf, installPlan, optionsFrom, otherParts,
    parseIntegrated, pathProducts, productImage, releaseProducts, remembered, variantsOf, wifiFileName,
} from '../js/integrated.js';

const VECTORS = JSON.parse(readFileSync(new URL('./assemble_vectors.json', import.meta.url), 'utf8'));
const fromHex = (h) => Uint8Array.from(h.match(/../g), (b) => parseInt(b, 16));
const sha256hex = async (bytes) => createHash('sha256').update(bytes).digest('hex');

const DEFAULTS = VECTORS.cases.find((c) => c.name === 'the release defaults, no phrase');
const RELEASE = {release: '4.1.0', assembly: FORMAT, default_options: DEFAULTS.options,
    check_discriminator: DEFAULTS.discriminator, families: [], products: []};

function pick(firmware = fromHex(VECTORS.firmwares[DEFAULTS.firmware]), appSlot = 0x1e0000) {
    const product = {product_name: DEFAULTS.product_name, device_name: DEFAULTS.device_name,
        prior_target_name: DEFAULTS.prior_target_name, check: {FCC: {size: DEFAULTS.size, sha256: DEFAULTS.sha256}}};
    return {release: RELEASE, product, family: {variant: 'FCC', app_slot: appSlot}, firmware,
        layoutJson: DEFAULTS.layout_json};
}

test('a list of another kind or schema is refused whole; a release of another assembly alone', () => {
    assert.ok(parseIntegrated({kind: 'triklet-bridge', schema: 1, releases: []}).problem);
    assert.ok(parseIntegrated({kind: 'triklet-elrs', schema: 2, releases: []}).problem);
    assert.ok(parseIntegrated(null).problem);
    const list = parseIntegrated({kind: 'triklet-elrs', schema: 1, releases: [
        {release: '4.2.0', assembly: 'elrs-unified-2'}, RELEASE]});
    assert.deepEqual(list.releases.map((r) => r.release), ['4.1.0']);
    assert.deepEqual(list.refused.map((r) => r.release), ['4.2.0']);
});

test('products list by manufacturer then name; a product names its variants and their families', () => {
    const p = (id, manufacturer, name) => ({id, manufacturer, product_name: name, family: 'F', check: {LBT: {}, FCC: {}}});
    const release = {...RELEASE, products: [p('b', 'Zeta', 'A'), p('a', 'acme', 'Z'), p('c', 'Acme', 'B')],
        families: [{name: 'F', variant: 'FCC'}, {name: 'F', variant: 'LBT'}, {name: 'G', variant: 'FCC'}]};
    assert.deepEqual(releaseProducts(release).map((x) => x.id), ['c', 'a', 'b']);
    assert.deepEqual(variantsOf(release.products[0]), ['FCC', 'LBT']);
    assert.deepEqual(familyOf(release, release.products[0], 'LBT'), {name: 'F', variant: 'LBT'});
    assert.equal(familyOf(release, {...release.products[0], family: 'H'}, 'FCC'), null);
});

test("a family binary is held to its family's chip", () => {
    const fw = fromHex(VECTORS.firmwares['three segments']);
    fw[12] = 5;
    assert.deepEqual(familyFacts(fw, {mcu: 'esp32c3'}), {chip: 'ESP32-C3'});
    assert.match(familyFacts(fw, {mcu: 'esp32s3'}).problem, /chip id 5/);
    assert.match(familyFacts(new Uint8Array(64), {mcu: 'esp32c3'}).problem, /ESP32 app image/);
});

test('the page assembles a product as targetgen recorded it, and says so when it does not', async () => {
    const good = await checkAssembly(pick(), sha256hex);
    assert.ok(good.ok, good.text);
    const changed = fromHex(VECTORS.firmwares[DEFAULTS.firmware]);
    changed[40] ^= 1;
    const bad = await checkAssembly(pick(changed), sha256hex);
    assert.equal(bad.ok, false);
    assert.match(bad.text, /the list records/);
    const none = await checkAssembly({...pick(), family: {variant: 'LBT', app_slot: 0x1e0000}}, sha256hex);
    assert.equal(none.ok, false);
});

test("a product's image must fit its app slot", () => {
    assert.ok(productImage(pick(), DEFAULTS.options, 7).image);
    assert.match(productImage(pick(undefined, 100), DEFAULTS.options, 7).problem, /app slot holds 100/);
    assert.match(productImage(pick(), {bogus: 1}, 7).problem, /bogus/);
});

const FORM = {phrase: '', wifiInterval: '60', lock: true, domain: ''};
const DEFAULT_OPTIONS = {'wifi-on-interval': 60, 'rcvr-uart-baud': 420000, 'lock-on-first-connection': true};

test('the options a form gives start from the release defaults', () => {
    assert.deepEqual(optionsFrom(FORM, DEFAULT_OPTIONS, false).options, DEFAULT_OPTIONS);
    const phrase = optionsFrom({...FORM, phrase: 'a binding phrase'}, DEFAULT_OPTIONS, false).options;
    assert.deepEqual(phrase.uid, uid('a binding phrase'));
    const never = optionsFrom({...FORM, wifiInterval: '', lock: false}, DEFAULT_OPTIONS, false).options;
    assert.ok(!('wifi-on-interval' in never), 'an empty interval is never, as upstream writes no key');
    assert.equal(never['lock-on-first-connection'], false);
    for (const bad of ['-1', '1.5', 'soon', '86401']) {
        assert.ok(optionsFrom({...FORM, wifiInterval: bad}, DEFAULT_OPTIONS, false).problem, bad);
    }
});

test('a sub-GHz family needs a domain; any other ignores it', () => {
    assert.match(optionsFrom(FORM, DEFAULT_OPTIONS, true).problem, /regulatory domain/);
    assert.equal(optionsFrom({...FORM, domain: '2'}, DEFAULT_OPTIONS, true).options.domain, 2);
    assert.ok(optionsFrom({...FORM, domain: '9'}, DEFAULT_OPTIONS, true).problem);
    assert.ok(!('domain' in optionsFrom({...FORM, domain: '2'}, DEFAULT_OPTIONS, false).options));
    assert.deepEqual(DOMAINS.map((d) => d.value), [0, 1, 2, 3, 4, 5, 6, 7]);
});

test('the binding phrase is never remembered', () => {
    const kept = remembered({...FORM, phrase: 'secret'});
    assert.ok(!('phrase' in kept));
    assert.ok(!JSON.stringify(kept).includes('secret'));
});

test('a discriminator is never 0', () => {
    assert.equal(discriminatorFrom(0), 1);
    assert.equal(discriminatorFrom(0xffffffff), 0xffffffff);
    assert.equal(discriminatorFrom(-1), 0xffffffff);
});

test("each way of installing lists the products upstream flashes that way", () => {
    const p = (id, methods) => ({id, manufacturer: 'M', product_name: id, upload_methods: methods});
    const release = {...RELEASE, products: [p('a', ['betaflight', 'uart', 'wifi']), p('er6', ['uart', 'wifi']), p('x', [])]};
    assert.deepEqual(pathProducts(release, 'fc').map((x) => x.id), ['a']);
    assert.deepEqual(pathProducts(release, 'uart').map((x) => x.id), ['a', 'er6']);
    assert.deepEqual(pathProducts(release, 'wifi').map((x) => x.id), ['a', 'er6']);
    assert.deepEqual(pathProducts({...release, products: [{id: 'old', manufacturer: 'M', product_name: 'old'}]}, 'fc'),
        [], 'a product listing no method is offered nowhere');
});

function family(mcu = 'esp32c3', boot = '0x0') {
    const part = (name, offset, size) => ({file: `elrs-4.1.0/FCC/F/${name}`, offset, size, sha256: name});
    const parts = [part('bootloader.bin', boot, 0x5000), part('partitions.bin', '0x8000', 0xc00),
        part('boot_app0.bin', '0xE000', 0x2000), part('firmware.bin', '0x10000', 0x1000)];
    return {name: 'F', variant: 'FCC', mcu, app_slot: 0x1e0000, file: parts[3].file, parts};
}

const planOf = (fam, image = new Uint8Array(0x3000)) => {
    const data = new Map(otherParts(fam).map((p) => [p.file, new Uint8Array(p.size)]));
    return installPlan({product: {product_name: 'R'}, family: fam}, image, data);
};

test('a complete install writes every part at its address, the product image in place of the family binary', () => {
    const fam = family();
    assert.deepEqual(otherParts(fam).map((p) => p.file.split('/').pop()), ['bootloader.bin', 'partitions.bin', 'boot_app0.bin']);
    const image = new Uint8Array(0x3000).fill(7);
    const {parts} = planOf(fam, image);
    assert.deepEqual(parts.map((p) => p.address), [0x0, 0x8000, 0xe000, 0x10000]);
    assert.equal(parts[3].data, image);
    assert.ok(planOf(family('esp32', '0x1000')).parts, 'an ESP32 starts from 0x1000');
});

test("a complete install refuses a bootloader where the chip does not start, or a part it lacks", () => {
    assert.match(planOf(family('esp32', '0x0')).problem, /bootloader/);
    assert.match(planOf(family('esp32c3', '0x1000')).problem, /bootloader/);
    const fam = family();
    assert.match(installPlan({product: {product_name: 'R'}, family: fam}, new Uint8Array(4), new Map()).problem,
        /no bootloader.bin/);
    const overlapping = family();
    overlapping.parts[2] = {...overlapping.parts[2], size: 0x3000};
    assert.match(planOf(overlapping).problem, /overlap/);
});

test("a Wi-Fi file is named by the release, the receiver and its region", () => {
    assert.equal(wifiFileName({release: {release: '4.1.0'}, product: {product_name: 'BETAFPV SuperD 2.4GHz RX'},
        family: {variant: 'LBT'}}), 'triklet-elrs-4.1.0-betafpv-superd-2-4ghz-rx-lbt.bin');
});
