import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';

const page = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const source = page.match(/\/\* test:aux \*\/([\s\S]*?)\/\* test:end \*\//);
assert.ok(source, 'web/index.html holds the AUX rule between /* test:aux */ and /* test:end */');
const auxChoices = new Function(source[1] + '\nreturn auxChoices;')();

const upTo = (n) => Array.from({length: n}, (_, i) => i + 1);

test('every channel up to the highest the link carries', () => {
    assert.deepEqual(auxChoices(8, 0), upTo(8));
    assert.deepEqual(auxChoices(14, 0), upTo(14));
});

test('a stored channel the link carries adds nothing', () => {
    assert.deepEqual(auxChoices(8, 5), upTo(8));
    assert.deepEqual(auxChoices(8, 8), upTo(8));
});

test('a stored channel past the link is offered alone past it', () => {
    assert.deepEqual(auxChoices(8, 10), [...upTo(8), 10]);
    assert.deepEqual(auxChoices(4, 14), [...upTo(4), 14]);
});
