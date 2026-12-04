// T-053 acceptance tests: key previews load at most 2 at a time, so the page never ties up the device's few
// connections (it has 4 for web visitors). Run: node --test tests/web/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../../web/settings.js');

test('createLoadQueue runs at most `limit` jobs at once, in order, until each calls done', () => {
  const q = S.createLoadQueue(2);
  const started = [], finish = {};
  for (const name of ['a', 'b', 'c', 'd', 'e']) q.add(done => { started.push(name); finish[name] = done; });
  assert.deepEqual(started, ['a', 'b']);
  assert.equal(q.active(), 2);
  assert.equal(q.waiting(), 3);
  finish.b();
  assert.deepEqual(started, ['a', 'b', 'c']);
  finish.b();                                     /* a second done from the same job changes nothing */
  assert.deepEqual(started, ['a', 'b', 'c']);
  finish.a(); finish.c();
  assert.deepEqual(started, ['a', 'b', 'c', 'd', 'e']);
  finish.d(); finish.e();
  assert.equal(q.active(), 0);
  assert.equal(q.waiting(), 0);
});

test('a job that throws still frees its slot; clear() drops waiting jobs', () => {
  const q = S.createLoadQueue(1);
  const started = [];
  q.add(() => { started.push('boom'); throw new Error('x'); });
  q.add(done => { started.push('next'); });
  assert.deepEqual(started, ['boom', 'next']);
  q.add(() => started.push('dropped'));
  q.clear();
  assert.equal(q.waiting(), 0);
  assert.deepEqual(started, ['boom', 'next']);
  assert.throws(() => S.createLoadQueue(0));
});
