// T-052b acceptance tests: the "vacuum" key kind on the settings page (web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('KINDS offers vacuum right after thermostat', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.equal(kinds[kinds.indexOf('thermostat') + 1], 'vacuum');
  assert.match(S.KINDS.find(k => k.kind === 'vacuum').label, /dock/i);
});

test('vacuum domain, validation, title; Try press works', () => {
  assert.deepEqual(S.domainsForKind('vacuum'), ['vacuum']);
  assert.equal(S.validateKey({ kind: 'vacuum', entity_id: 'vacuum.robot', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'vacuum', entity_id: 'switch.robot', label: '' }), 'Pick a vacuum entity');
  assert.equal(S.tileTitle({ kind: 'vacuum', entity_id: 'vacuum.robot', label: '' }), 'ROBOT');
  assert.equal(S.canPress({ kind: 'vacuum', entity_id: 'vacuum.robot', label: '' }), true);
  assert.equal(S.previewUrl({ kind: 'vacuum', entity_id: 'vacuum.robot', label: '' }, 'riso-paper'),
               '/api/preview.jpg?kind=vacuum&entity_id=vacuum.robot&theme=riso-paper');
});
