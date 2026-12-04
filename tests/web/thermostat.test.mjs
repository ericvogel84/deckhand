// T-049b acceptance tests: the "thermostat" key kind on the settings page (web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('KINDS offers thermostat right after weather', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.equal(kinds[kinds.indexOf('weather') + 1], 'thermostat');
  assert.match(S.KINDS.find(k => k.kind === 'thermostat').label, /page/i);
});

test('thermostat domain, validation, title; Try press does nothing', () => {
  assert.deepEqual(S.domainsForKind('thermostat'), ['climate']);
  assert.equal(S.validateKey({ kind: 'thermostat', entity_id: 'climate.main_thermostat', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'thermostat', entity_id: 'sensor.hall', label: '' }), 'Pick a climate entity');
  assert.equal(S.tileTitle({ kind: 'thermostat', entity_id: 'climate.hall', label: '' }), 'HALL');
  assert.equal(S.canPress({ kind: 'thermostat', entity_id: 'climate.hall', label: '' }), false);
});
