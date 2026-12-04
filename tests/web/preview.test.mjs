// T-051 acceptance tests: the settings page grid shows each key as the deck draws it (web/settings.js).
// Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('previewUrl asks the device to draw the key with the chosen theme', () => {
  assert.equal(S.previewUrl({ kind: 'light', entity_id: 'light.porch', label: 'Porch Light' }, 'north-woods'),
               '/api/preview.jpg?kind=light&entity_id=light.porch&label=Porch%20Light&theme=north-woods');
  assert.equal(S.previewUrl({ kind: 'sensor', entity_id: ' sensor.t ', label: '' }, 'auto'),
               '/api/preview.jpg?kind=sensor&entity_id=sensor.t&theme=auto');           /* trimmed, no empty label */
  assert.equal(S.previewUrl({ kind: 'sensor', entity_id: 'sensor.t', label: 'Café °' }, ''),
               '/api/preview.jpg?kind=sensor&entity_id=sensor.t&label=Caf%C3%A9%20%C2%B0&theme=riso-paper');
  assert.equal(S.previewUrl({ kind: 'none', entity_id: '', label: '' }, 'riso-paper'),
               '/api/preview.jpg?kind=none&theme=riso-paper');
  assert.equal(S.previewUrl({ kind: 'media_play_pause', entity_id: 'media_player.den', label: '' }, 'north-woods'),
               '/api/preview.jpg?kind=media_play_pause&entity_id=media_player.den&theme=north-woods');
});

test('previewUrl gives null for a key the device would refuse, so the tile falls back to text', () => {
  assert.equal(S.previewUrl({ kind: 'light', entity_id: 'lock.front', label: '' }, 'riso-paper'), null);
  assert.equal(S.previewUrl({ kind: 'light', entity_id: '', label: '' }, 'riso-paper'), null);
  assert.equal(S.previewUrl({ kind: 'light', entity_id: 'light.a', label: 'x'.repeat(40) }, 'riso-paper'), null);
  assert.equal(S.previewUrl({ kind: 'light', entity_id: 'light.a', label: '' }, 'neon'), null);
  assert.equal(S.previewUrl(null, 'riso-paper'), null);
});
