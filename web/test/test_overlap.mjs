// node --test web/test/test_overlap.mjs
// The receiver page's overlap rule, run as the page holds it: the function is taken from
// web/index.html between its two test markers, with the axis limits the page declares.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';

const page = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const source = page.match(/\/\* test:overlap \*\/([\s\S]*?)\/\* test:end \*\//);
const axis = page.match(/\bAXIS_LO=(\d+), AXIS_HI=(\d+);/);
assert.ok(source, 'web/index.html holds the overlap rule between /* test:overlap */ and /* test:end */');
assert.ok(axis, 'web/index.html declares AXIS_LO and AXIS_HI');
const overlapPairs = new Function('AXIS_LO', 'AXIS_HI', source[1] + '\nreturn overlapPairs;')(+axis[1], +axis[2]);

const ctl = (key, kind, aux, lo, hi) => ({key, kind, aux, range: [lo, hi]});
const record = (kind, aux, lo, hi) => ctl('record', kind, aux, lo, hi);
const mode = (kind, aux, lo, hi) => ctl('mode', kind, aux, lo, hi);
const swc = (aux, lo, hi) => ctl('switchCamera', 'Trigger', aux, lo, hi);

const CASES = [
    ['no control holds a channel', [record('Trigger', 0, 1700, 2100), mode('Trigger', 0, 1700, 2100), swc(0, 1700, 2100)], []],
    ['one control alone', [record('Trigger', 3, 1700, 2100), mode('Trigger', 0, 1700, 2100), swc(0, 1700, 2100)], []],
    ['the same range on different channels', [record('Trigger', 3, 1700, 2100), mode('Trigger', 4, 1700, 2100), swc(5, 1700, 2100)], []],
    ['the same range on one channel', [record('Trigger', 3, 1700, 2100), mode('Trigger', 3, 1700, 2100), swc(0, 1700, 2100)],
        [['record', 'mode']]],
    ['ranges that share a stretch', [record('Switch', 3, 1300, 1800), mode('Trigger', 3, 1700, 2100), swc(0, 900, 2100)],
        [['record', 'mode']]],
    ['one range inside the other', [record('Switch', 3, 900, 2100), mode('Trigger', 3, 1400, 1600), swc(0, 900, 2100)],
        [['record', 'mode']]],
    ['ranges that share one end value', [record('Trigger', 3, 900, 1500), mode('Trigger', 3, 1500, 2100), swc(0, 900, 2100)],
        [['record', 'mode']]],
    ['ranges one microsecond apart', [record('Trigger', 3, 900, 1500), mode('Trigger', 3, 1501, 2100), swc(0, 900, 2100)], []],
    ['the two ends of one three-position switch', [record('Trigger', 3, 1700, 2100), mode('Trigger', 3, 900, 1300), swc(0, 900, 2100)], []],
    ['unassigned controls share no channel', [record('Trigger', 0, 900, 2100), mode('Trigger', 0, 900, 2100), swc(3, 900, 2100)], []],
    ['a Selector reaches the whole axis, whatever range it stores',
        [record('Trigger', 3, 1700, 2100), mode('Selector', 3, 900, 940), swc(0, 900, 2100)], [['record', 'mode']]],
    ['a Selector alone on its channel', [record('Trigger', 3, 1700, 2100), mode('Selector', 4, 900, 2100), swc(5, 1700, 2100)], []],
    ['a Selector with two others on its channel',
        [record('Switch', 6, 1700, 2100), mode('Selector', 6, 900, 2100), swc(6, 900, 1300)],
        [['record', 'mode'], ['mode', 'switchCamera']]],
    ['all three on one stretch', [record('Trigger', 3, 1700, 2100), mode('Trigger', 3, 1800, 2100), swc(3, 1900, 2100)],
        [['record', 'mode'], ['record', 'switchCamera'], ['mode', 'switchCamera']]],
    ['a pair among three channels', [record('Trigger', 3, 1700, 2100), mode('Trigger', 4, 1700, 2100), swc(3, 2000, 2100)],
        [['record', 'switchCamera']]],
];

for (const [name, ctls, want] of CASES) {
    test(name, () => assert.deepEqual(overlapPairs(ctls), want));
}

test('the order the controls are given in does not change the pairs found', () => {
    const ctls = [record('Trigger', 3, 1700, 2100), mode('Selector', 3, 900, 2100), swc(3, 900, 1300)];
    const pairs = (list) => overlapPairs(list).map((p) => p.slice().sort().join('+')).sort();
    assert.deepEqual(pairs(ctls.slice().reverse()), pairs(ctls));
});
