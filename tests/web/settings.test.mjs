// T-015 acceptance tests: settings page logic (web/settings.js). Run: node --test tests/web/
// Entity IDs here are made up.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

const ENT_TEXT =
  'light.porch\tPorch Light\n' +
  'light.kitchen_counter\tKitchen Counter\n' +
  'sensor.solar_power\tSolar Power\n' +
  'sensor.kitchen_temp\tKitchen Temperature\n' +
  'lock.front_door\tFront Door\n' +
  'media_player.kitchen\tKitchen Speaker\n' +
  'bad line without tab\n' +
  '\n' +
  'light.no_name\t\r\n';

test('parseEntities: lines, domains, CRLF, skips junk, empty name -> id', () => {
  const e = S.parseEntities(ENT_TEXT);
  assert.equal(e.length, 7);
  assert.deepEqual(e[0], { id: 'light.porch', name: 'Porch Light', domain: 'light' });
  assert.deepEqual(e[6], { id: 'light.no_name', name: 'light.no_name', domain: 'light' });
  assert.deepEqual(S.parseEntities(''), []);
});

test('KINDS: all config kinds with labels, none first', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.deepEqual(kinds, ['none', 'sensor', 'light', 'lock', 'switch', 'run', 'status', 'cover', 'weather', 'thermostat', 'vacuum', 'media_prev', 'media_play_pause',
                           'media_next', 'media_vol_down', 'media_vol_up']);   /* T-035b: switch, run; T-037b: status; T-039b: cover; T-046: weather; T-049b: thermostat */
  for (const k of S.KINDS) assert.equal(typeof k.label, 'string');
});

test('domainForKind', () => {
  assert.equal(S.domainForKind('sensor'), 'sensor');
  assert.equal(S.domainForKind('light'), 'light');
  assert.equal(S.domainForKind('lock'), 'lock');
  for (const k of ['media_prev', 'media_play_pause', 'media_next', 'media_vol_down', 'media_vol_up'])
    assert.equal(S.domainForKind(k), 'media_player');
  assert.equal(S.domainForKind('none'), '');
  assert.equal(S.domainForKind('bogus'), '');
});

test('searchEntities: domain filter, case-insensitive words over name+id, name-prefix first, limit', () => {
  const e = S.parseEntities(ENT_TEXT);
  assert.deepEqual(S.searchEntities(e, 'kitchen', 'light').map(x => x.id), ['light.kitchen_counter']);
  assert.deepEqual(S.searchEntities(e, 'KITCHEN', '').map(x => x.id),
                   ['light.kitchen_counter', 'sensor.kitchen_temp', 'media_player.kitchen']);
  assert.deepEqual(S.searchEntities(e, 'temp kit', '').map(x => x.id), ['sensor.kitchen_temp']);
  assert.deepEqual(S.searchEntities(e, 'solar_p', 'sensor').map(x => x.id), ['sensor.solar_power']);
  // name starting with the query ranks before a match elsewhere
  assert.deepEqual(S.searchEntities(e, 'po', '').map(x => x.id), ['light.porch', 'sensor.solar_power']);
  // empty query lists the domain (original order), limit respected
  assert.deepEqual(S.searchEntities(e, '', 'light').map(x => x.id),
                   ['light.porch', 'light.kitchen_counter', 'light.no_name']);
  assert.equal(S.searchEntities(e, '', '', 2).length, 2);
  assert.equal(S.searchEntities(e, '', '').length, 7);   // default limit 50
  assert.deepEqual(S.searchEntities(e, 'zzz', ''), []);
});

test('tileTitle mirrors the deck default titles', () => {
  assert.equal(S.tileTitle({ kind: 'light', entity_id: 'light.front_porch', label: '' }), 'FRONT_POR');
  assert.equal(S.tileTitle({ kind: 'sensor', entity_id: 'sensor.solar', label: '' }), 'SOLAR');
  assert.equal(S.tileTitle({ kind: 'lock', entity_id: 'lock.x', label: 'MY LOCK' }), 'MY LOCK');
  assert.equal(S.tileTitle({ kind: 'media_prev', entity_id: 'media_player.a', label: '' }), '|<<');
  assert.equal(S.tileTitle({ kind: 'media_play_pause', entity_id: 'media_player.a', label: '' }), 'PLAY');
  assert.equal(S.tileTitle({ kind: 'media_next', entity_id: 'media_player.a', label: '' }), '>>|');
  assert.equal(S.tileTitle({ kind: 'media_vol_down', entity_id: 'media_player.a', label: '' }), 'VOL -');
  assert.equal(S.tileTitle({ kind: 'media_vol_up', entity_id: 'media_player.a', label: '' }), 'VOL +');
  assert.equal(S.tileTitle({ kind: 'none', entity_id: '', label: '' }), '');
  assert.equal(S.tileTitle({ kind: 'light', entity_id: '', label: '' }), '');
});

test('validateKey: client-side checks', () => {
  assert.equal(S.validateKey({ kind: 'none', entity_id: '', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'light', entity_id: 'light.a', label: 'OK' }), null);
  assert.equal(S.validateKey({ kind: 'light', entity_id: '', label: '' }), 'Pick an entity');
  assert.equal(S.validateKey({ kind: 'light', entity_id: 'switch.a', label: '' }), 'Pick a light entity');
  assert.equal(S.validateKey({ kind: 'media_next', entity_id: 'light.a', label: '' }), 'Pick a media_player entity');
  assert.equal(S.validateKey({ kind: 'light', entity_id: 'light.a', label: '1234567890123456' }),
               'Label is too long (15 max)');
});

test('buildSavePayload: secrets only when typed, none keys minimal, 15 keys', () => {
  const keys = Array.from({ length: 15 }, () => ({ kind: 'none', entity_id: 'leftover', label: 'x' }));
  keys[0] = { kind: 'light', entity_id: 'light.porch', label: ' PORCH ' };
  const p = S.buildSavePayload({ ha_url: ' http://h:8123 ', wifi_ssid: 'Net', ha_token: '', wifi_password: '', keys });
  assert.equal(p.ha_url, 'http://h:8123');
  assert.equal(p.wifi_ssid, 'Net');
  assert.ok(!('ha_token' in p));
  assert.ok(!('wifi_password' in p));
  assert.equal(p.keys.length, 15);
  assert.deepEqual(p.keys[0], { kind: 'light', entity_id: 'light.porch', label: 'PORCH' });
  assert.deepEqual(p.keys[1], { kind: 'none' });
  const q = S.buildSavePayload({ ha_url: 'http://h', wifi_ssid: '', ha_token: 'tok', wifi_password: 'pw', keys });
  assert.equal(q.ha_token, 'tok');
  assert.equal(q.wifi_password, 'pw');
  // must be serialisable and not mutate input
  assert.equal(keys[0].label, ' PORCH ');
  JSON.parse(JSON.stringify(q));
});

test('T-016 canPress', () => {
  assert.equal(S.canPress({ kind: 'light', entity_id: 'light.a', label: '' }), true);
  assert.equal(S.canPress({ kind: 'media_vol_up', entity_id: 'media_player.a', label: '' }), true);
  assert.equal(S.canPress({ kind: 'lock', entity_id: 'lock.a', label: '' }), true);
  assert.equal(S.canPress({ kind: 'sensor', entity_id: 'sensor.a', label: '' }), false);
  assert.equal(S.canPress({ kind: 'none', entity_id: '', label: '' }), false);
  assert.equal(S.canPress({ kind: 'light', entity_id: '', label: '' }), false);
  assert.equal(S.canPress({ kind: 'light', entity_id: 'switch.a', label: '' }), false);
});

test('T-016 pressPayload', () => {
  assert.deepEqual(S.pressPayload({ kind: 'lock', entity_id: ' lock.a ', label: 'X' }, false),
                   { kind: 'lock', entity_id: 'lock.a', confirm: false });
  assert.deepEqual(S.pressPayload({ kind: 'lock', entity_id: 'lock.a', label: '' }, 1),
                   { kind: 'lock', entity_id: 'lock.a', confirm: true });
});

test('T-016 isDirty', () => {
  const keys = () => Array.from({ length: 15 }, () => ({ kind: 'none', entity_id: '', label: '' }));
  const saved = { ha_url: 'http://h', wifi_ssid: 'Net', keys: keys() };
  saved.keys[0] = { kind: 'light', entity_id: 'light.a', label: 'A' };
  const form = () => ({ ha_url: 'http://h', wifi_ssid: 'Net', ha_token: '', wifi_password: '',
                        keys: saved.keys.map(k => ({ ...k })) });
  assert.equal(S.isDirty(saved, form()), false);
  let f = form(); f.keys[0].label = ' A ';           assert.equal(S.isDirty(saved, f), false);
  f = form(); f.keys[1] = { kind: 'none', entity_id: 'x', label: 'y' }; assert.equal(S.isDirty(saved, f), false);
  f = form(); f.keys[0].label = 'B';                 assert.equal(S.isDirty(saved, f), true);
  f = form(); f.keys[2].kind = 'light';              assert.equal(S.isDirty(saved, f), true);
  f = form(); f.wifi_ssid = 'Other';                 assert.equal(S.isDirty(saved, f), true);
  f = form(); f.wifi_password = 'pw';                assert.equal(S.isDirty(saved, f), true);
  f = form(); f.ha_url = ' http://h ';               assert.equal(S.isDirty(saved, f), false);
});
