// T-046 acceptance tests: the "weather" key kind on the settings page (web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('KINDS offers weather right after cover', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.equal(kinds[kinds.indexOf('cover') + 1], 'weather');
  assert.match(S.KINDS.find(k => k.kind === 'weather').label, /12 hours/i);
});

test('weather domain, validation, title; Try press does nothing', () => {
  assert.deepEqual(S.domainsForKind('weather'), ['weather']);
  assert.equal(S.validateKey({ kind: 'weather', entity_id: 'weather.forecast_demo', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'weather', entity_id: 'sensor.outside', label: '' }), 'Pick a weather entity');
  assert.equal(S.tileTitle({ kind: 'weather', entity_id: 'weather.forecast_demo', label: '' }), 'FORECAST_');
  assert.equal(S.canPress({ kind: 'weather', entity_id: 'weather.forecast_demo', label: '' }), false);
});
