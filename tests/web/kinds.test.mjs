// T-035b acceptance tests: the "switch" and "run" key kinds in the settings page logic (web/settings.js).
// Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('KINDS offers switch and run right after lock, with labels naming what they take', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.deepEqual(kinds.slice(0, 6), ['none', 'sensor', 'light', 'lock', 'switch', 'run']);
  const label = (kind) => S.KINDS.find(k => k.kind === kind).label;
  assert.match(label('switch'), /switch/i);
  assert.match(label('switch'), /fan/i);
  assert.match(label('run'), /scene/i);
  assert.match(label('run'), /script/i);
});

test('domainsForKind lists every accepted domain, in the deck_core order', () => {
  assert.deepEqual(S.domainsForKind('switch'), ['switch', 'input_boolean', 'fan', 'automation']);
  assert.deepEqual(S.domainsForKind('run'), ['scene', 'script', 'button', 'input_button']);
  assert.deepEqual(S.domainsForKind('light'), ['light']);
  assert.deepEqual(S.domainsForKind('media_next'), ['media_player']);
  assert.deepEqual(S.domainsForKind('none'), []);
  assert.deepEqual(S.domainsForKind('bogus'), []);
  assert.equal(S.domainForKind('switch'), 'switch');      /* first domain, as before */
  assert.equal(S.domainForKind('run'), 'scene');
});

test('kindAllowsEntity matches the domain exactly and needs a name', () => {
  assert.equal(S.kindAllowsEntity('switch', 'fan.attic'), true);
  assert.equal(S.kindAllowsEntity('switch', 'input_boolean.guest_mode'), true);
  assert.equal(S.kindAllowsEntity('switch', 'light.porch'), false);
  assert.equal(S.kindAllowsEntity('switch', 'switchx.coffee'), false);
  assert.equal(S.kindAllowsEntity('switch', 'switch.'), false);
  assert.equal(S.kindAllowsEntity('run', 'input_button.test'), true);
  assert.equal(S.kindAllowsEntity('run', 'automation.dusk'), false);
  assert.equal(S.kindAllowsEntity('none', 'light.porch'), false);
  assert.equal(S.kindAllowsEntity('light', ' light.porch '), true);   /* trimmed like the rest of the page */
});

test('searchEntities filters by a list of domains too', () => {
  const e = S.parseEntities('switch.coffee\tCoffee\nfan.attic\tAttic fan\nlight.porch\tPorch\n' +
                            'scene.movie\tMovie night\nscript.bedtime\tBedtime\nautomation.dusk\tDusk\n');
  assert.deepEqual(S.searchEntities(e, '', S.domainsForKind('switch')).map(x => x.id),
                   ['switch.coffee', 'fan.attic', 'automation.dusk']);
  assert.deepEqual(S.searchEntities(e, 'movie', S.domainsForKind('run')).map(x => x.id), ['scene.movie']);
  assert.deepEqual(S.searchEntities(e, '', 'light').map(x => x.id), ['light.porch']);   /* a string still works */
  assert.equal(S.searchEntities(e, '', []).length, 6);                                   /* empty list: no filter */
});

test('validateKey names all accepted domains', () => {
  assert.equal(S.validateKey({ kind: 'switch', entity_id: 'fan.attic', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'run', entity_id: 'button.restart', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'switch', entity_id: 'light.porch', label: '' }),
               'Pick a switch, input_boolean, fan or automation entity');
  assert.equal(S.validateKey({ kind: 'run', entity_id: 'switch.coffee', label: '' }),
               'Pick a scene, script, button or input_button entity');
  assert.equal(S.validateKey({ kind: 'light', entity_id: 'switch.coffee', label: '' }), 'Pick a light entity');
  assert.equal(S.validateKey({ kind: 'run', entity_id: '', label: '' }), 'Pick an entity');
});

test('default titles and Try press', () => {
  assert.equal(S.tileTitle({ kind: 'switch', entity_id: 'switch.coffee_maker', label: '' }), 'COFFEE_MA');
  assert.equal(S.tileTitle({ kind: 'run', entity_id: 'scene.movie', label: '' }), 'MOVIE');
  assert.equal(S.canPress({ kind: 'run', entity_id: 'scene.movie', label: '' }), true);
  assert.equal(S.canPress({ kind: 'switch', entity_id: 'fan.attic', label: '' }), true);
  assert.equal(S.canPress({ kind: 'switch', entity_id: 'light.porch', label: '' }), false);
});

test('save payload carries the new kinds', () => {
  const keys = Array.from({ length: 15 }, () => ({ kind: 'none', entity_id: '', label: '' }));
  keys[0] = { kind: 'switch', entity_id: ' fan.attic ', label: ' ATTIC ' };
  keys[1] = { kind: 'run', entity_id: 'scene.movie', label: '' };
  const body = S.buildSavePayload({ ha_url: 'http://ha', wifi_ssid: 'Home', ha_token: '', wifi_password: '', keys });
  assert.deepEqual(body.keys[0], { kind: 'switch', entity_id: 'fan.attic', label: 'ATTIC' });
  assert.equal(body.keys[1].kind, 'run');
});
