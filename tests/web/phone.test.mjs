// T-022a acceptance tests: phone fixes for the settings page. Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');
const html = readFileSync(new URL('../../web/settings.html', import.meta.url), 'utf8');

test('suggestQuery: the saved id alone lists everything', () => {
  assert.equal(S.suggestQuery('light.living_room_lamp', 'light.living_room_lamp'), '');
  assert.equal(S.suggestQuery('  light.porch ', 'light.porch'), '');
});

test('suggestQuery: anything else is searched as typed (trimmed)', () => {
  assert.equal(S.suggestQuery('den', 'light.living_room_lamp'), 'den');
  assert.equal(S.suggestQuery('  kitchen  ', ''), 'kitchen');
  assert.equal(S.suggestQuery('light.porchx', 'light.porch'), 'light.porchx');
  assert.equal(S.suggestQuery('Light.porch', 'light.porch'), 'Light.porch');
});

test('suggestQuery: null/undefined are empty', () => {
  assert.equal(S.suggestQuery(null, null), '');
  assert.equal(S.suggestQuery(undefined, 'light.porch'), '');
  assert.equal(S.suggestQuery('den', undefined), 'den');
});

test('entity box is phone friendly', () => {
  const tag = html.match(/<input[^>]*id="entity"[^>]*>/s);
  assert.ok(tag, 'entity input exists');
  for (const attr of ['inputmode="search"', 'enterkeyhint="search"', 'autocapitalize="none"', 'autocorrect="off"']) {
    assert.ok(tag[0].includes(attr), 'entity input has ' + attr);
  }
});

test('inputs are 16px so iOS does not zoom on focus', () => {
  assert.match(html, /input,\s*select\s*\{[^}]*font-size:\s*16px/s);
});

test('focus empties the box and Clear keeps the type', () => {
  assert.match(html, /el\.entity\.value\s*=\s*''/, 'focus empties the box so typing starts a new search');
  assert.match(html, /suggestQuery\(/, 'focus uses suggestQuery');
  /* T-036: touchstart is allowed for the key grid's long press, never for picking a suggestion. */
  assert.doesNotMatch(html, /item\.addEventListener\('touchstart'/, 'picking on touchstart would pick when a finger starts a scroll');
  assert.equal((html.match(/touchstart/g) || []).length, 1, 'touchstart only for the long press on a key tile');
  const clear = html.match(/function onClear\(\)\s*\{[\s\S]*?\n  \}/);
  assert.ok(clear, 'onClear exists');
  assert.ok(!/draft\[selected\]\s*=\s*emptyKey\(\)/.test(clear[0]), 'Clear no longer resets the type');
});
