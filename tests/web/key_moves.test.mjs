// T-036 acceptance tests: moving, swapping, copying and pasting keys in the settings page draft
// (pure helpers in web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

const none = () => ({ kind: 'none', entity_id: '', label: '' });
const grid = () => {
  const keys = Array.from({ length: 15 }, none);
  keys[0] = { kind: 'sensor', entity_id: 'sensor.solar_power', label: 'SOLAR' };
  keys[5] = { kind: 'light', entity_id: 'light.porch', label: '' };
  keys[6] = { kind: 'run', entity_id: 'scene.movie', label: 'MOVIE' };
  return keys;
};

test('isEmptyKey', () => {
  assert.equal(S.isEmptyKey(none()), true);
  assert.equal(S.isEmptyKey(null), true);
  assert.equal(S.isEmptyKey({ kind: '' }), true);
  assert.equal(S.isEmptyKey({ kind: 'light', entity_id: '', label: '' }), false);  /* a type picked counts as set up */
});

test('moveKey: the key goes to the target, the source becomes empty, nothing else changes', () => {
  const keys = grid();
  const before = JSON.stringify(keys);
  const out = S.moveKey(keys, 5, 2);
  assert.deepEqual(out[2], { kind: 'light', entity_id: 'light.porch', label: '' });
  assert.deepEqual(out[5], none());
  assert.deepEqual(out[0], keys[0]);
  assert.equal(out.length, 15);
  assert.equal(JSON.stringify(keys), before);            /* the input is not changed */
  out[2].label = 'X';
  assert.equal(keys[5].label, '');                       /* no shared objects */
});

test('moveKey onto a set-up key replaces it', () => {
  const out = S.moveKey(grid(), 6, 0);
  assert.equal(out[0].entity_id, 'scene.movie');
  assert.deepEqual(out[6], none());
});

test('moveKey to itself or out of range returns an unchanged copy', () => {
  const keys = grid();
  assert.deepEqual(S.moveKey(keys, 5, 5), keys);
  assert.deepEqual(S.moveKey(keys, 5, 15), keys);
  assert.deepEqual(S.moveKey(keys, -1, 3), keys);
  assert.notEqual(S.moveKey(keys, 5, 5), keys);
});

test('swapKeys', () => {
  const keys = grid();
  const out = S.swapKeys(keys, 0, 6);
  assert.equal(out[0].entity_id, 'scene.movie');
  assert.equal(out[6].entity_id, 'sensor.solar_power');
  assert.equal(keys[0].entity_id, 'sensor.solar_power');
  assert.deepEqual(S.swapKeys(keys, 0, 99), keys);
});

test('pasteKey puts a copy of the clipboard key at the target', () => {
  const keys = grid();
  const clip = S.copyKeyForClipboard(keys[5]);
  const out = S.pasteKey(keys, 9, clip);
  assert.deepEqual(out[9], keys[5]);
  assert.deepEqual(out[5], keys[5]);                    /* the original stays */
  out[9].label = 'Y';
  assert.equal(clip.label, '');                         /* pasting twice gives independent keys */
  assert.deepEqual(S.pasteKey(keys, 9, null), keys);    /* nothing copied: no change */
});

test('clearKey', () => {
  const out = S.clearKey(grid(), 0);
  assert.deepEqual(out[0], none());
  assert.equal(out[5].entity_id, 'light.porch');
});

test('dropQuestion: null when no question is needed, else names the key that would be lost', () => {
  const keys = grid();
  assert.equal(S.dropQuestion(keys, 5, 2), null);                    /* empty target: just move */
  assert.equal(S.dropQuestion(keys, 5, 5), null);                    /* same key */
  assert.equal(S.dropQuestion(keys, 5, 0), 'Key 1 (SOLAR) is already set up. Replace it, or swap the two keys?');
  assert.equal(S.dropQuestion(keys, 0, 5), 'Key 6 (PORCH) is already set up. Replace it, or swap the two keys?');
});

test('pasteQuestion: null for an empty target, else asks before replacing', () => {
  const keys = grid();
  const clip = S.copyKeyForClipboard(keys[0]);
  assert.equal(S.pasteQuestion(keys, 3, clip), null);
  assert.equal(S.pasteQuestion(keys, 6, clip), 'Replace key 7 (MOVIE) with the copied key?');
  assert.equal(S.pasteQuestion(keys, 6, null), null);
});
