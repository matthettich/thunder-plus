// ONE PATCH MODULE ON THE PAGE (code-quality audit B2, build 862). The cable-graph answers (bus plan, Mixer CHN row, Arrange dock) and the edit ops of …chains
// (patchOp) and …waves (wvLiveMod) are recorded in tests/fixtures/patch-core-before-862.json as they were before the shared functions: they must stay the same,
// Map and Set order included. A rule changed on purpose changes this file: see tests/fixtures/make-patch-core-before-862.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), K = require('./helpers/patch-core-cases');
const OLD = JSON.parse(H.read('tests/fixtures/patch-core-before-862.json'));
const page = K.host(K.source());

test('graph rules: every recorded patch gives the same edges, bus plan, targets, sources, dock modules, order and feed', () => {
  const L = K.GRAPHS(); assert.deepEqual(L.map(c => c[0]), Object.keys(OLD.want.graph));
  for (const [name, song] of L) assert.deepEqual(K.graph(page, song), OLD.want.graph[name], name);
});

test('edit ops: patchOp and wvLiveMod leave the same patch, forward the same messages and refuse the same ones', () => {
  const L = [...K.OPLISTS(), ...K.EMPTY()]; assert.deepEqual(L.map(c => c[0]), Object.keys(OLD.want.ops));
  for (const [name, list, start] of L) assert.deepEqual(K.ops(page, list, start), OLD.want.ops[name], name);
});

test('800 random patches and 800 random op lists: the same answers as the old source', () => {
  const old = K.host(OLD.source.join('\n')); let buses = 0, loops = 0, pairs = 0;
  for (let i = 1; i <= 800; i++){ const s = K.randomSong(i), a = K.graph(old, s); assert.deepEqual(K.graph(page, s), a, 'song ' + i); buses += a.plan.feeds.map.length > 0; loops += a.plan.loop; pairs += a.sr.length > 0; }
  assert.ok(buses > 200 && loops > 10 && pairs > 50, `the songs reach the rules: ${buses} with a bus, ${loops} with a loop, ${pairs} with a Send / Receive pair`);
  for (let i = 1; i <= 800; i++){ const l = K.randomOps(i); assert.deepEqual(K.ops(page, l), K.ops(old, l), 'ops ' + i); }
});
