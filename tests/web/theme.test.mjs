// T-027 acceptance tests: theme in the settings page logic (web/settings.js). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

const keys = Array.from({ length: 15 }, () => ({ kind: 'none', entity_id: '', label: '' }));
const form = (o) => Object.assign({ ha_url: 'http://ha', wifi_ssid: 'Home', ha_token: '', wifi_password: '', keys }, o);

test('buildSavePayload sends a known theme', () => {
  assert.equal(S.buildSavePayload(form({ theme: 'riso-paper' })).theme, 'riso-paper');
  assert.equal(S.buildSavePayload(form({ theme: 'north-woods' })).theme, 'north-woods');
});

test('buildSavePayload leaves out a missing or unknown theme', () => {
  assert.equal('theme' in S.buildSavePayload(form({})), false);
  assert.equal('theme' in S.buildSavePayload(form({ theme: 'neon' })), false);
});

test('isDirty notices a theme change; missing means north-woods', () => {
  const saved = { ha_url: 'http://ha', wifi_ssid: 'Home', theme: 'north-woods', keys };
  assert.equal(S.isDirty(saved, form({ theme: 'north-woods' })), false);
  assert.equal(S.isDirty(saved, form({ theme: 'riso-paper' })), true);
  assert.equal(S.isDirty({ ha_url: 'http://ha', wifi_ssid: 'Home', keys }, form({ theme: 'north-woods' })), false);
  assert.equal(S.isDirty({ ha_url: 'http://ha', wifi_ssid: 'Home', keys }, form({})), false);
});
