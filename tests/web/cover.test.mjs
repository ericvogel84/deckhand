// T-039b acceptance tests: the "cover" key kind on the settings page (web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('KINDS offers cover right after status', () => {
  const kinds = S.KINDS.map(k => k.kind);
  assert.equal(kinds[kinds.indexOf('status') + 1], 'cover');
  assert.match(S.KINDS.find(k => k.kind === 'cover').label, /garage/i);
});

test('cover domain, validation, title, Try press', () => {
  assert.deepEqual(S.domainsForKind('cover'), ['cover']);
  assert.equal(S.validateKey({ kind: 'cover', entity_id: 'cover.garage_door', label: '' }), null);
  assert.equal(S.validateKey({ kind: 'cover', entity_id: 'lock.garage', label: '' }), 'Pick a cover entity');
  assert.equal(S.tileTitle({ kind: 'cover', entity_id: 'cover.blind', label: '' }), 'BLIND');
  assert.equal(S.canPress({ kind: 'cover', entity_id: 'cover.blind', label: '' }), true);
});

test('confirmQuestion words the Try press question for each kind of confirm', () => {
  assert.equal(S.confirmQuestion('unlock', 'Front Door'), 'Really unlock Front Door?');
  assert.equal(S.confirmQuestion('open', 'Garage Door'), 'Really open Garage Door?');
  assert.equal(S.confirmQuestion('', 'X'), null);
  assert.equal(S.confirmQuestion(undefined, 'X'), null);
  assert.equal(S.confirmQuestion('explode', 'X'), null);    /* unknown words are never asked about */
});
