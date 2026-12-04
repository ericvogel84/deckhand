// T-055 acceptance tests: the settings page wears the key theme, and the save bar lists the unsaved changes
// (docs/design/SETTINGS-PAGE.md sections 1, 2 and 5). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('pageTheme: the page wears the chosen look; Automatic follows the sun like the deck', () => {
  assert.equal(S.pageTheme('riso-paper', 'below_horizon'), 'riso-paper');
  assert.equal(S.pageTheme('north-woods', 'above_horizon'), 'north-woods');
  assert.equal(S.pageTheme('auto', 'below_horizon'), 'north-woods');
  assert.equal(S.pageTheme('auto', 'above_horizon'), 'riso-paper');
  assert.equal(S.pageTheme('auto', ''), 'riso-paper');
  assert.equal(S.pageTheme('auto', null), 'riso-paper');
  assert.equal(S.pageTheme('', 'below_horizon'), 'riso-paper');          /* missing = default */
  assert.equal(S.pageTheme(' north-woods ', ''), 'north-woods');
  assert.equal(S.pageTheme('neon', 'below_horizon'), 'riso-paper');
});

const keys = (over = {}) => {
  const k = Array.from({ length: 15 }, () => ({ kind: 'none', entity_id: '', label: '' }));
  k[2] = { kind: 'lock', entity_id: 'lock.front_door', label: 'FRONT' };
  k[7] = { kind: 'light', entity_id: 'light.reading_lamp', label: 'LAMP' };
  for (const [i, v] of Object.entries(over)) k[i] = { ...k[i], ...v };
  return k;
};
const saved = { ha_url: 'http://ha.local:8123', wifi_ssid: 'HomeNet', theme: 'riso-paper', keys: keys() };
const form = (over = {}, keyOver = {}) =>
  ({ ha_url: 'http://ha.local:8123', ha_token: '', wifi_ssid: 'HomeNet', wifi_password: '', theme: 'riso-paper',
     keys: keys(keyOver), ...over });

test('changeList names each unsaved change, in page order', () => {
  assert.deepEqual(S.changeList(saved, form()), []);
  assert.deepEqual(S.changeList(saved, form({}, { 7: { label: 'READING' } })), ['key 8 label']);
  assert.deepEqual(S.changeList(saved, form({}, { 7: { label: ' LAMP ' } })), []);          /* trimmed */
  assert.deepEqual(S.changeList(saved, form({}, { 7: { entity_id: 'light.hall' } })), ['key 8 device']);
  assert.deepEqual(S.changeList(saved, form({}, { 7: { entity_id: 'light.hall', label: 'HALL' } })),
                   ['key 8 device', 'key 8 label']);
  assert.deepEqual(S.changeList(saved, form({}, { 2: { kind: 'switch', entity_id: 'switch.x' } })), ['key 3 type']);
  assert.deepEqual(S.changeList(saved, form({}, { 0: { kind: 'sensor', entity_id: 'sensor.solar' } })), ['key 1 added']);
  assert.deepEqual(S.changeList(saved, form({}, { 2: { kind: 'none', entity_id: '', label: '' } })), ['key 3 cleared']);
  assert.deepEqual(S.changeList(saved, form({ theme: 'north-woods' })), ['look']);
  assert.deepEqual(S.changeList({ ...saved, theme: '' }, form()), []);                     /* missing = riso-paper */
  assert.deepEqual(S.changeList(saved, form({ ha_url: 'http://other:8123', ha_token: 'typed' })), ['Home Assistant']);
  assert.deepEqual(S.changeList(saved, form({ wifi_password: 'typed' })), ['Wi-Fi']);
  assert.deepEqual(S.changeList(saved, form({ wifi_ssid: 'Other', theme: 'auto' }, { 7: { label: 'X' } })),
                   ['Wi-Fi', 'look', 'key 8 label']);
  assert.deepEqual(S.changeList(null, null), []);
});

test('changeList agrees with isDirty', () => {
  const cases = [form(), form({ theme: 'auto' }), form({}, { 7: { label: 'X' } }), form({ ha_token: 't' }),
                 form({}, { 2: { kind: 'none', entity_id: '', label: '' } }), form({ wifi_ssid: 'x' })];
  for (const f of cases) assert.equal(S.changeList(saved, f).length > 0, S.isDirty(saved, f));
});

test('changeSummary is the save bar text', () => {
  assert.equal(S.changeSummary([]), '');
  assert.equal(S.changeSummary(['key 8 label']), '1 unsaved change · key 8 label');
  assert.equal(S.changeSummary(['key 8 label', 'look']), '2 unsaved changes · key 8 label, look');
  assert.equal(S.changeSummary(['Wi-Fi', 'look', 'key 8 label', 'key 9 type']),
               '4 unsaved changes · Wi-Fi, look +2 more');
  assert.equal(S.changeSummary(null), '');
});
