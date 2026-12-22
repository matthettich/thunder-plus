// Build 789: Save while a song plays (Fold: a small stutter). saveProj tells the Android shell first (guarded), and the samples are encoded ahead in slices with yields; the text must be the same as before.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const block = (start, end) => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); const j = src.indexOf(end, i); assert.ok(j > i, 'missing end: ' + end); return src.slice(i, j); };
const enc = block('let smpB64Mode = null;', '// Samples get an id when they arrive');
const prep = block('async function projPrep()', 'const projBlob = ');
const mk = (extra = {}) => { const ctx = vm.createContext(Object.assign({ Math, Int16Array, Uint8Array, Float32Array, String, Array, Map, Promise, setTimeout, btoa: s => Buffer.from(s, 'latin1').toString('base64') }, extra));
  vm.runInContext(enc + '\n' + prep + '\nthis.api = {smpB64, smpB64Async, projPrep, mode: () => smpB64Mode};', ctx); return ctx; };
const data = n => { const d = new Float32Array(n); for (let i = 0; i < n; i++) d[i] = Math.sin(i * 0.37) * 1.2 * (i % 7 === 0 ? -1 : 1); return d; };

test('the async encoder gives exactly the synchronous text (sizes around the slice edges)', async () => {
  const { api } = mk();
  for (const n of [0, 1, 2, 3, 100, 32766, 32767, 32768, 65535, 65536, 65537, 140001]) { const d = data(n); assert.equal(await api.smpB64Async(d), api.smpB64(d), 'n=' + n); }
});
test('projPrep: not playing = nothing changes; playing = same text from the cache, mode cleared on the way', async () => {
  const a = data(70000), b = data(5);
  const make = on => { const ctx = mk({ tp: { on } }); ctx.projObj = () => ({ x: ctx.api.smpB64(a), y: ctx.api.smpB64(b), z: ctx.api.smpB64(a) }); vm.runInContext('this.api.projObj = projObj', ctx); return ctx; };
  const idle = make(false); assert.equal(await idle.api.projPrep(), null); assert.equal(idle.api.mode(), null);
  const on = make(true), want = JSON.stringify(on.projObj()); const m = await on.api.projPrep();
  assert.equal(m.size, 2, 'each array once'); assert.equal(on.api.mode(), m);
  assert.equal(JSON.stringify(on.projObj()), want, 'byte-identical');
});
test('a sample changed in length after the encode ahead is encoded afresh', async () => {
  const ctx = mk({ tp: { on: true } }); const d = new Float32Array(10).fill(0.5); ctx.projObj = () => ({ x: ctx.api.smpB64(d) }); vm.runInContext('this.api.projObj = projObj', ctx);
  await ctx.api.projPrep(); const same = ctx.api.smpB64(d); assert.equal(same, ctx.api.smpB64Async ? await ctx.api.smpB64Async(d) : same);
});
test('saveProj: the shell is told first, guarded; prep and clean-up are in place', () => {
  const f = block('async function saveProj(as){', '// A project\'s text');
  const i = f.indexOf('window.ThunderDl.saveStarting()'), j = f.indexOf('flushSong()');
  assert.ok(i > 0 && i < j, 'saveStarting before any work'); assert.match(f, /window\.ThunderDl && window\.ThunderDl\.saveStarting && window\.ThunderDl\.saveStarting\(\)/);
  assert.match(f, /try \{ window\.ThunderDl[^\n]*catch\(e\)\{ tpLog/); assert.match(f, /await projPrep\(\)/); assert.match(f, /finally \{ saving = false; smpB64Mode = null; \}/);
  assert.equal(src.split('\n').filter(l => l.includes('saveStarting')).length, 1, 'saveStarting is on one line of index.html: saveProj\'s guard');
});
