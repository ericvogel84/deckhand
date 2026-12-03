// T-037b acceptance tests: the "status" key kind on the settings page (web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('KINDS offers status right after run', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.equal(kinds[kinds.indexOf('run') + 1], 'status');
  assert.match(S.KINDS.find(k => k.kind === 'status').label, /door/i);
});

test('status domains, validation, title, no Try press', () => {
  assert.deepEqual(S.domainsForKind('status'), ['binary_sensor', 'person', 'device_tracker']);
  assert.equal(S.validateKey({ kind: 'status', entity_id: 'person.alex', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'status', entity_id: 'sensor.temp', label: '' }),
               'Pick a binary_sensor, person or device_tracker entity');
  assert.equal(S.tileTitle({ kind: 'status', entity_id: 'binary_sensor.back_door', label: '' }), 'BACK_DOOR');
  assert.equal(S.canPress({ kind: 'status', entity_id: 'person.alex', label: '' }), false);   /* display only */
});
