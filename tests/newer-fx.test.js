// AN EFFECT FROM A NEWER VERSION IS KEPT (build 887; phase 5 stage S1). normTfx used to return null for a type it did not know, so opening a song made by a newer
// build and saving it lost the effect. Run on the real loader, save and live chain.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), X = require('./helpers/extract');

const ls = {};
const P = X.runClosure('index.html', ['normSong', 'freshSong', 'songOut', 'normTfx', 'tfxChain', 'fxCount', 'fxAny', 'hasTailAny', 'fxList', 'fxShort', 'fxNameOf', 'tfxDef', 'freshFx', 'voiceFromJSON', 'voiceToJSON', 'TFX_KEEP_MAX'],
  { console, setTimeout() {}, clearTimeout() {}, Float32Array, localStorage: { getItem: k => k in ls ? ls[k] : null, setItem: (k, v) => { ls[k] = String(v); } }, tpLog() {}, document: { addEventListener() {} } }, { stop: ['S', 'localStorage', 'tpLog'] });
const copy = o => JSON.parse(JSON.stringify(o));
const STEM = { type: 'newfx', on: true, grp: 3, x: { y: [1] } };
function song() {
  const j = copy(P.songOut(P.normSong(copy(P.freshSong()))));
  j.tfx[2][5] = copy(STEM); j.mfx[0] = copy(STEM);
  const part = { n: 'A', insts: copy(j.insts), mix: [], fx: { '2:5': copy(STEM) } };
  j.parts = [part];
  return j;
}

test('a slot of an unknown type keeps its place and its whole JSON through load and save', () => {
  const a = P.normSong(song()), out = copy(P.songOut(a));
  assert.equal(JSON.stringify(out.tfx[2][5]), JSON.stringify(STEM));
  assert.equal(JSON.stringify(out.mfx[0]), JSON.stringify(STEM));
  assert.deepEqual(out.parts[0].fx['2:5'], STEM);
  assert.equal(out.tfx[2].filter(Boolean).length, 1); assert.equal(out.tfx[2].length, 8);
  assert.equal(JSON.stringify(copy(P.songOut(P.normSong(copy(out))))), JSON.stringify(out), 'and again');
});
test('it is a copy, not the loaded object', () => {
  const o = copy(STEM), f = P.normTfx(o); o.x.y.push(2); assert.deepEqual(copy(f), STEM);
});
test('it is silent: not in the live chain, not counted, no tail; the other slots keep their numbers', () => {
  const A = [copy(STEM), P.normTfx({ type: 'eq' }), null];
  const chain = copy(P.tfxChain(A, 48000, 120));
  assert.deepEqual(chain.map(c => c.slot), [1]);
  assert.equal(P.fxCount([copy(STEM)]), 0); assert.ok(!P.fxAny([copy(STEM)])); assert.ok(!P.hasTailAny([copy(STEM)]));
  assert.equal(P.fxList([copy(STEM)]), 'NEWFX'); assert.equal(P.fxShort([copy(STEM)]), 'NEWFX'); assert.equal(P.fxNameOf('newfx'), 'newer version');
  assert.deepEqual(copy(P.tfxDef('newfx').ps), []); assert.match(P.tfxDef('newfx').long, /From a newer version of Thunder Plus\. It is kept with the song but does nothing here\./);
});
test('junk is still dropped', () => {
  for (const type of ['__proto__', 'constructor', 'toString', '', 7, null, undefined, ['x'], {}]) assert.equal(P.normTfx({ type, on: true }), null, String(type));
  assert.equal(P.normTfx({ type: 'newfx', big: 'x'.repeat(P.TFX_KEEP_MAX) }), null);
});
test('a song with only known effects is unchanged by all this', () => {
  const j = copy(P.songOut(P.normSong(copy(P.freshSong())))); j.tfx[0][0] = copy(P.normTfx({ type: 'eq' }));
  assert.equal(JSON.stringify(P.songOut(P.normSong(copy(j)))), JSON.stringify(j));
});
test('a pad effect of an unknown type survives the voice round trip', () => {
  const v = copy(P.voiceToJSON(P.voiceFromJSON({ name: 'p', fx: [copy(STEM)] })));
  assert.deepEqual(v.fx, [STEM]);
});
// The screens and the edit paths: every one that looks a slot's type up asks first (pins, so a refactor keeps the guard).
test('readers of a slot type are guarded', () => {
  const src = H.read('index.html');
  for (const re of [/if \(!TFX\[f\.type\]\)\{ rows\.push\(\{l:'NEWER VERSION'/, /if \(!f \|\| !TFX\[f\.type\]\) return;\n  for \(const q of TFX/, /f\.type !== o\.type \|\| !TFX\[f\.type\]\) continue; for/,
    /const D = tfxDef\(f\.type\), on = /, /for \(const q of tfxDef\(f\.type\)\.ps\)/, /\(k \+ 1\) \+ ' ' \+ tfxDef\(f\.type\)\.n \+ ' ' \+ fxNameOf/]) assert.match(src, re);
});
test('the song’s own presets of a newer effect are kept with it', () => {
  const j = copy(P.freshSong()); j.fxPre = { newfx: [{ name: 'Drums', v: { lvl: 3 }, more: [1] }], constructor: [{ name: 'x', v: {} }] };
  const o = copy(P.songOut(P.normSong(j)));
  assert.deepEqual(o.fxPre, { newfx: [{ name: 'Drums', v: { lvl: 3 }, more: [1] }] });
});
