// T-022b acceptance tests: setup page logic (web/settings.js helpers). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('signalBars: 4 strong .. 1 weak, 0 for missing', () => {
  assert.equal(S.signalBars(-40), 4);
  assert.equal(S.signalBars(-55), 4);
  assert.equal(S.signalBars(-56), 3);
  assert.equal(S.signalBars(-67), 3);
  assert.equal(S.signalBars(-68), 2);
  assert.equal(S.signalBars(-75), 2);
  assert.equal(S.signalBars(-76), 1);
  assert.equal(S.signalBars(-95), 1);
  assert.equal(S.signalBars(null), 0);
  assert.equal(S.signalBars(undefined), 0);
  assert.equal(S.signalBars('x'), 0);
});

const SAVED = { wifi_ssid: 'HomeNet', wifi_password_set: true, ha_token_set: true };
const form = (o) => Object.assign({ ssid: 'HomeNet', secure: true, password: '', ha_url: 'http://ha.local:8123', ha_token: '' }, o);

test('setupPayload: same network, blank secrets keep the saved ones (not sent)', () => {
  const r = S.setupPayload(form({}), SAVED);
  assert.deepEqual(r, { ok: true, body: { wifi_ssid: 'HomeNet', ha_url: 'http://ha.local:8123' } });
});

test('setupPayload: typed secrets are sent; ssid/url/token trimmed, password as typed', () => {
  const r = S.setupPayload(form({ ssid: '  Cafe ', password: ' p w ', ha_url: ' https://ha.example ', ha_token: ' tok ' }), SAVED);
  assert.deepEqual(r, { ok: true, body: { wifi_ssid: 'Cafe', wifi_password: ' p w ', ha_url: 'https://ha.example', ha_token: 'tok' } });
});

test('setupPayload: a different secure network needs a password', () => {
  const r = S.setupPayload(form({ ssid: 'Cafe' }), SAVED);
  assert.equal(r.ok, false);
  assert.equal(r.error, 'Enter the Wi-Fi password');
});

test('setupPayload: first setup needs password and token', () => {
  const fresh = { wifi_ssid: '', wifi_password_set: false, ha_token_set: false };
  assert.equal(S.setupPayload(form({}), fresh).error, 'Enter the Wi-Fi password');
  assert.equal(S.setupPayload(form({ password: 'pw' }), fresh).error, 'Enter a Home Assistant token');
  assert.equal(S.setupPayload(form({ password: 'pw', ha_token: 't' }), fresh).ok, true);
});

test('setupPayload: open network needs no password', () => {
  const r = S.setupPayload(form({ ssid: 'Cafe', secure: false }), SAVED);
  assert.deepEqual(r, { ok: true, body: { wifi_ssid: 'Cafe', ha_url: 'http://ha.local:8123' } });
});

test('setupPayload: network name and URL checks', () => {
  assert.equal(S.setupPayload(form({ ssid: '  ' }), SAVED).error, 'Pick a Wi-Fi network');
  assert.equal(S.setupPayload(form({ ha_url: 'ha.local' }), SAVED).error,
               'Home Assistant URL must start with http:// or https://');
  assert.equal(S.setupPayload(form({ ha_url: '' }), SAVED).error,
               'Home Assistant URL must start with http:// or https://');
});

test('setupPayload: never sends keys', () => {
  const r = S.setupPayload(form({ password: 'pw', ha_token: 't' }), SAVED);
  assert.equal('keys' in r.body, false);
});

// T-058: the step bar and the done screen
test('setupSteps: the step bar', () => {
  assert.deepEqual(S.setupSteps(1), [{ text: 'Wi-Fi', state: 'current' }, { text: 'Home Assistant', state: 'todo' },
                                     { text: 'Done', state: 'todo' }]);
  assert.deepEqual(S.setupSteps(2).map(s => s.state), ['done', 'current', 'todo']);
  assert.deepEqual(S.setupSteps(3).map(s => s.state), ['done', 'done', 'current']);
  assert.deepEqual(S.setupSteps(9).map(s => s.state), ['current', 'todo', 'todo']);
});

test('joiningText', () => {
  assert.equal(S.joiningText('HomeNet'), 'Your deck is joining HomeNet');
  assert.equal(S.joiningText(' HomeNet '), 'Your deck is joining HomeNet');
  assert.equal(S.joiningText(''), 'Your deck is joining your Wi-Fi');
});
