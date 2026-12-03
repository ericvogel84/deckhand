// T-038 acceptance tests: a picked entity's Home Assistant name becomes the key's label, shortened to fit the key
// (web/settings.js suggestLabel / nextLabel). Widths: bash tools/label_widths/run.sh --measure "TEXT".
// Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('a name that fits is kept as written', () => {
  assert.equal(S.suggestLabel('Back Door', 'lock.back_door'), 'Back Door');          /* 49 px at 9 */
  assert.equal(S.suggestLabel('Living Room', 'light.living_room'), 'Living Room');    /* exactly 58 px */
  assert.equal(S.suggestLabel('  Den   Lights ', 'light.den'), 'Den Lights');          /* spaces tidied */
});

test('words are dropped from the end until it fits', () => {
  assert.equal(S.suggestLabel('Solar Power', 'sensor.pv'), 'Solar');                   /* 59 px: one too many */
  assert.equal(S.suggestLabel('Kitchen Counter', 'light.kc'), 'Kitchen');
  assert.equal(S.suggestLabel('Guest Bedroom Speaker', 'media_player.gb'), 'Guest');   /* also over 15 letters */
});

test('one long word is cut to 15 letters (the page then warns it is cut)', () => {
  assert.equal(S.suggestLabel('Supercalifragilisticexpialidocious', 'scene.x'), 'Supercalifragil');
});

test('no usable name: no suggestion (the key keeps its default title)', () => {
  assert.equal(S.suggestLabel('light.porch', 'light.porch'), '');                      /* HA had no name */
  assert.equal(S.suggestLabel('', 'light.porch'), '');
  assert.equal(S.suggestLabel(null, 'light.porch'), '');
  assert.equal(S.suggestLabel('   ', 'light.porch'), '');
});

test('nextLabel only replaces an empty label or the one suggested last time', () => {
  /* nextLabel(currentLabel, lastSuggested, name, id) */
  assert.equal(S.nextLabel('', '', 'Back Door', 'lock.back_door'), 'Back Door');
  assert.equal(S.nextLabel('  ', '', 'Back Door', 'lock.back_door'), 'Back Door');
  assert.equal(S.nextLabel('Back Door', 'Back Door', 'Den Lights', 'light.den'), 'Den Lights');  /* re-pick */
  assert.equal(S.nextLabel('PORCH', 'Back Door', 'Den Lights', 'light.den'), 'PORCH');          /* typed: kept */
  assert.equal(S.nextLabel('PORCH', '', 'Den Lights', 'light.den'), 'PORCH');
  assert.equal(S.nextLabel('Back Door', 'Back Door', 'light.x', 'light.x'), '');      /* no name: back to default */
});
