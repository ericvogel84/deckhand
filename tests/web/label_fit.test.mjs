// T-032 acceptance tests: labelFit in web/settings.js measures a key name exactly as the deck draws it.
// Expected numbers come from deck_core's fonts: bash tools/label_widths/run.sh --measure "TEXT".
// Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('a short name is drawn at the largest size', () => {
  assert.deepEqual(S.labelFit('I'), { px: 14, fits: true, shown: 'I' });
});

test('the largest size that fits 58 px is chosen', () => {
  assert.deepEqual(S.labelFit('KITCHEN'), { px: 12, fits: true, shown: 'KITCHEN' });   /* 66 at 14, 58 at 12 */
  assert.deepEqual(S.labelFit('MMMMM'), { px: 11, fits: true, shown: 'MMMMM' });       /* 60 at 12, 55 at 11 */
  assert.deepEqual(S.labelFit('DEN DOOR'), { px: 10, fits: true, shown: 'DEN DOOR' }); /* 61 at 11, 55 at 10 */
  assert.deepEqual(S.labelFit('ENTRANCE'), { px: 9, fits: true, shown: 'ENTRANCE' });  /* 59 at 10, 55 at 9 */
});

test('a name too long even at 9 px is cut to the longest prefix that fits', () => {
  assert.deepEqual(S.labelFit('BACK DOOR'), { px: 9, fits: false, shown: 'BACK DOO' });     /* 61 -> 54 */
  assert.deepEqual(S.labelFit('FRONT DOOR'), { px: 9, fits: false, shown: 'FRONT DO' });    /* FRONT DOO is 59 */
  assert.deepEqual(S.labelFit('LIVING ROOM'), { px: 9, fits: false, shown: 'LIVING ROO' }); /* LIVING ROO is 57 */
  assert.deepEqual(S.labelFit('MMMMMMMMMMMMMMM'), { px: 9, fits: false, shown: 'MMMMMM' }); /* 6 x 9 = 54 */
});

test('per-character widths, not a character count (the same length fits or not)', () => {
  assert.equal(S.labelFit('IIIIIIIIIIIIIII').fits, true);   /* 15 narrow letters */
  assert.equal(S.labelFit('MMMMMMMMM').fits, false);         /* 9 wide letters */
});

test('the degree sign has its own width; other characters are drawn as "?"', () => {
  assert.deepEqual(S.labelFit('Porch 2°'), { px: 12, fits: true, shown: 'Porch 2°' }); /* 62 at 14, 55 at 12 */
  /* e-acute is not in the font: each counts as one "?" (5 px at 9), whatever its UTF-16/UTF-8 length. */
  assert.deepEqual(S.labelFit('é'.repeat(11)), { px: 9, fits: true, shown: 'é'.repeat(11) });
  assert.deepEqual(S.labelFit('é'.repeat(12)), { px: 9, fits: false, shown: 'é'.repeat(11) });
});

test('empty or missing text fits', () => {
  assert.deepEqual(S.labelFit(''), { px: 14, fits: true, shown: '' });
  assert.deepEqual(S.labelFit(null), { px: 14, fits: true, shown: '' });
  assert.deepEqual(S.labelFit(undefined), { px: 14, fits: true, shown: '' });
});
