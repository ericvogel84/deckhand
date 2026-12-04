// T-056 acceptance tests: the key editor redesign (docs/design/SETTINGS-PAGE.md section 4). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

const label = kind => S.KINDS.find(k => k.kind === kind).label;

test('type names are plain', () => {
  assert.equal(label('none'), 'Empty');
  assert.equal(label('sensor'), 'Show a sensor value');
  assert.equal(label('light'), 'Light on/off');
  assert.equal(label('lock'), 'Lock (press twice to unlock)');
  assert.equal(label('media_prev'), 'Media: previous track');
  assert.equal(label('media_play_pause'), 'Media: play/pause');
  assert.equal(label('media_next'), 'Media: next track');
  assert.equal(label('media_vol_down'), 'Media: volume down');
  assert.equal(label('media_vol_up'), 'Media: volume up');
  for (const k of S.KINDS) assert.ok(k.label.length <= 48, k.kind + ' fits the select: ' + k.label);
});

test('entityCheck: the line under the entity field', () => {
  assert.deepEqual(S.entityCheck(200, { state: 'on' }, 'Reading lamp'),
                   { tone: 'ok', text: 'Found · Reading lamp is on' });
  assert.deepEqual(S.entityCheck(200, { state: '4210', unit: 'W' }, 'Solar Power'),
                   { tone: 'ok', text: 'Found · Solar Power is 4210 W' });
  assert.deepEqual(S.entityCheck(404, null, 'x'), { tone: 'alert', text: 'Not found in Home Assistant' });
  assert.deepEqual(S.entityCheck(502, null, 'x'), { tone: 'muted', text: "Can't reach Home Assistant to check" });
  assert.deepEqual(S.entityCheck(0, null, 'x'), { tone: 'muted', text: "Can't reach Home Assistant to check" });
  assert.deepEqual(S.entityCheck(200, { state: 'on' }, ''), { tone: 'ok', text: 'Found · it is on' });
});

test('labelUse / labelHint: keys that draw no label say so instead', () => {
  for (const k of ['sensor', 'light', 'lock', 'switch', 'run', 'status', 'cover', 'vacuum']) {
    assert.equal(S.labelUse(k), 'label', k);
    assert.equal(S.labelHint(k), 'Short names fit at full size; longer ones are drawn smaller.', k);
  }
  for (const k of ['media_prev', 'media_play_pause', 'media_next', 'media_vol_down', 'media_vol_up']) {
    assert.equal(S.labelUse(k), 'icon', k);
    assert.equal(S.labelHint(k), 'This key shows an icon only.', k);
  }
  assert.equal(S.labelUse('weather'), 'weather');
  assert.equal(S.labelHint('weather'), 'The key shows the weather, so it needs no label.');
  assert.equal(S.labelUse('thermostat'), 'thermostat');
  assert.equal(S.labelHint('thermostat'), 'The key shows what the thermostat is doing, so it needs no label.');
  assert.equal(S.labelUse('none'), 'none');
  assert.equal(S.labelHint('none'), '');
});

test('fitBadge: Fits / Drawn smaller / Too long from labelFit', () => {
  assert.deepEqual(S.fitBadge(S.labelFit('PORCH')), { tone: 'ok', text: 'Fits' });
  assert.deepEqual(S.fitBadge(S.labelFit('ENTRANCE')), { tone: 'warn', text: 'Drawn smaller' });
  assert.deepEqual(S.fitBadge(S.labelFit('ENTRANCEWAYS')), { tone: 'alert', text: 'Too long' });
  assert.equal(S.fitBadge(null), null);
  assert.equal(S.fitBadge(S.labelFit('')), null);
});

test('pressNote: what Press it now will really do', () => {
  assert.deepEqual(S.pressNote('lock'), { tone: 'alert', text: 'This really locks or unlocks the door.' });
  assert.deepEqual(S.pressNote('cover'), { tone: 'alert', text: 'This really opens or closes it.' });
  for (const k of ['light', 'switch', 'run', 'vacuum', 'media_play_pause'])
    assert.deepEqual(S.pressNote(k), { tone: 'muted', text: 'Does what the key does on the deck.' }, k);
});
