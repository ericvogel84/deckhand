// T-057b acceptance tests: header chips, offline banner, connection lines, saving modal, drag pill
// (docs/design/SETTINGS-PAGE.md sections 2, 3 and 5). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('signalWord from dBm (same steps as signalBars)', () => {
  assert.equal(S.signalWord(-50), 'good signal');
  assert.equal(S.signalWord(-67), 'good signal');
  assert.equal(S.signalWord(-70), 'fair signal');
  assert.equal(S.signalWord(-75), 'fair signal');
  assert.equal(S.signalWord(-80), 'weak signal');
  assert.equal(S.signalWord(null), '');
  assert.equal(S.signalWord(undefined), '');
});

test('connection lines', () => {
  assert.equal(S.wifiLine('HomeNet', -58), 'HomeNet · good signal');
  assert.equal(S.wifiLine('HomeNet', null), 'HomeNet');
  assert.equal(S.wifiLine('', -58), 'Not set up');
  assert.equal(S.haLine('http://ha.local:8123', 'connected'), 'Connected · ha.local:8123');
  assert.equal(S.haLine('http://ha.local:8123/', 'offline'), "Can't reach · ha.local:8123");
  assert.equal(S.haLine('http://ha.local:8123', null), 'ha.local:8123');            /* status not known yet */
  assert.equal(S.haLine('', 'connected'), 'Not set up');
});

test('header chips', () => {
  assert.deepEqual(S.statusChips({ ha: 'connected' }, true),
    [{ tone: 'ok', text: 'Deck online' }, { tone: 'ok', text: 'Home Assistant connected' }]);
  assert.deepEqual(S.statusChips({ ha: 'offline' }, true),
    [{ tone: 'ok', text: 'Deck online' }, { tone: 'alert', text: 'Home Assistant offline' }]);
  assert.deepEqual(S.statusChips(null, false),
    [{ tone: 'alert', text: 'Deck offline' }, { tone: 'muted', text: 'Home Assistant unknown' }]);
  assert.deepEqual(S.statusChips(null, true),
    [{ tone: 'ok', text: 'Deck online' }, { tone: 'muted', text: 'Home Assistant unknown' }]);
});

test('offline banner only when the deck says Home Assistant is offline', () => {
  assert.equal(S.showHaBanner({ ha: 'offline' }), true);
  assert.equal(S.showHaBanner({ ha: 'connected' }), false);
  assert.equal(S.showHaBanner(null), false);
});

test('saving steps', () => {
  const st = p => S.saveSteps(p).map(s => s.state);
  assert.deepEqual(S.saveSteps('saving').map(s => s.text),
    ['Settings saved', 'Restarting the deck · about 10 s', 'Reconnecting']);
  assert.deepEqual(st('saving'), ['current', 'todo', 'todo']);
  assert.deepEqual(st('restarting'), ['done', 'current', 'todo']);
  assert.deepEqual(st('reconnecting'), ['done', 'done', 'current']);
  assert.deepEqual(st('done'), ['done', 'done', 'done']);
});

test('deckRestarted: a reply with a new boot id', () => {
  assert.equal(S.deckRestarted(41, { boot: 42 }), true);
  assert.equal(S.deckRestarted(41, { boot: 41 }), false);
  assert.equal(S.deckRestarted(41, null), false);
  assert.equal(S.deckRestarted(41, {}), false);
  assert.equal(S.deckRestarted(null, { boot: 7 }), true);          /* boot id unknown before: any answer counts */
});

test('dragHint: the pill under the deck', () => {
  const keys = Array.from({ length: 15 }, () => ({ kind: 'none', entity_id: '', label: '' }));
  keys[5] = { kind: 'light', entity_id: 'light.porch', label: 'PORCH' };
  keys[8] = { kind: 'light', entity_id: 'light.hall', label: 'HALL' };
  assert.equal(S.dragHint(keys, 5, null), 'Drop on a key to move PORCH · Esc to cancel');
  assert.equal(S.dragHint(keys, 5, 2), 'Drop to move PORCH to key 3 · Esc to cancel');
  assert.equal(S.dragHint(keys, 5, 8), 'Drop on key 9 (HALL) to replace or swap · Esc to cancel');
  assert.equal(S.dragHint(keys, 5, 5), 'Drop on a key to move PORCH · Esc to cancel');
  assert.equal(S.dragHint(keys, 99, 2), '');
});
