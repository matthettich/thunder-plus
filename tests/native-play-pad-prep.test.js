// PLAY UNDER THE NATIVE ENGINE: no long main-thread block from pad renders (build 795; owner's Fold 8: a 2.3 s stall, 24 pads at up to 484 ms each).
// host.prep used to run ensureLive() for every slot in one loop, which renders on this thread for any pad the Worker does not take. ncPrepPads() hands Worker work out
// at once and renders on this thread one pad per task. It is cut out of index.html and run in a vm with fake timers.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const m = src.match(/let ncPrepGen = 0, ncPrepT = 0;\nfunction ncPrepPads\(\)\{[\s\S]*?\n\}\n/);
assert.ok(m, 'could not find ncPrepPads(): the code moved, this test needs updating');

function rig(opt) {
  const timers = [], log = { bg: [], main: [] }; let id = 0;
  const n = opt.n, c = { cache: opt.cache.slice(), PW: { ready: !!opt.worker }, pend: [], tpLog() {},
    kit: { voices: Array.from({ length: n }, () => ({})) }, nslots: () => n, slotAt: (a, i) => a[i], rwCan: () => !!opt.worker && !!opt.can,
    stale: i => !c.cache[i] || !!opt.stale.has(i), padSR: () => 48000,
    // bgRender as the page's: a pad the Worker cannot take is rendered at once on this thread
    bgRender: i => { if (c.rwCan(c.kit.voices[i])) log.bg.push(i); else { log.main.push(i); opt.stale.delete(i); c.cache[i] = c.cache[i] || { sr: 48000 }; } },
    ensureLive: i => { const x = c.cache[i]; if (x && c.PW.ready) { if (c.stale(i)) c.bgRender(i); return; } log.main.push(i); opt.stale.delete(i); c.cache[i] = x || { sr: 48000 }; },
    setTimeout: (f, ms) => { timers.push({ f, ms, id: ++id }); return id; }, clearTimeout: t => { const k = timers.findIndex(x => x.id === t); if (k >= 0) timers.splice(k, 1); } };
  c.cache.forEach((x, i) => { if (x) x.sr = 48000; });
  vm.createContext(c);
  vm.runInContext(m[0] + '\nthis.ncPrepPads = ncPrepPads;', c);
  const runAll = () => { let tasks = 0; while (timers.length) { const t = timers.shift(); t.f(); tasks++; } return tasks; };
  return { c, log, timers, runAll };
}
const mk = rig;

test('nothing renders on this thread inside the call itself: PLAY goes first', () => {
  const r = mk({ n: 24, cache: Array(24).fill(null), stale: new Set(Array.from({ length: 24 }, (_, i) => i)), worker: false });
  r.c.ncPrepPads(); assert.equal(r.log.main.length, 0); assert.equal(r.log.bg.length, 0);
});
test('no Worker, 24 stale pads: one render per task, with a pause between (no task longer than one pad)', () => {
  const r = mk({ n: 24, cache: Array(24).fill(null), stale: new Set(Array.from({ length: 24 }, (_, i) => i)), worker: false });
  r.c.ncPrepPads(); let tasks = 0, maxPer = 0;
  while (r.timers.length) { const before = r.log.main.length, t = r.timers.shift(); assert.ok(t.ms === 0 || t.ms >= 10); t.f(); tasks++; maxPer = Math.max(maxPer, r.log.main.length - before); }
  assert.equal(r.log.main.length, 24); assert.equal(maxPer, 1); assert.ok(tasks >= 24);
});
test('Worker up: every pad goes to the Worker in one cheap task, none on this thread; up-to-date pads are skipped', () => {
  const cache = Array(6).fill(null); cache[2] = {}; cache[3] = {};
  const r = mk({ n: 6, cache, stale: new Set([2]), worker: true, can: true });
  r.c.ncPrepPads(); r.runAll();
  assert.deepEqual(r.log.main, []); assert.deepEqual(r.log.bg.sort(), [0, 1, 2, 4, 5]);
});
test('Worker up, pads it cannot take (SoundFont), all stale with an old render: still one render per task', () => {
  const r = mk({ n: 24, cache: Array.from({ length: 24 }, () => ({})), stale: new Set(Array.from({ length: 24 }, (_, i) => i)), worker: true, can: false });
  r.c.ncPrepPads(); let maxPer = 0;
  while (r.timers.length) { const before = r.log.main.length; r.timers.shift().f(); maxPer = Math.max(maxPer, r.log.main.length - before); }
  assert.equal(r.log.main.length, 24); assert.equal(maxPer, 1); assert.deepEqual(r.log.bg, []);
});
test('pads with no render at all go before pads whose render is only stale (those already sound right in the shell)', () => {
  const cache = [{}, null, {}, null, {}];
  const r = mk({ n: 5, cache, stale: new Set([0, 1, 2, 3, 4]), worker: false });
  r.c.ncPrepPads(); r.runAll(); assert.deepEqual(r.log.main, [1, 3, 0, 2, 4]);
});
test('a pad that is up to date costs nothing (ensure() would return at once)', () => {
  const r = mk({ n: 4, cache: [{}, {}, {}, {}], stale: new Set(), worker: false });
  r.c.ncPrepPads(); r.runAll(); assert.deepEqual(r.log.main, []); assert.deepEqual(r.log.bg, []);
});
test('a second PLAY drops the first one\'s remaining renders', () => {
  const r = mk({ n: 5, cache: Array(5).fill(null), stale: new Set([0, 1, 2, 3, 4]), worker: false });
  r.c.ncPrepPads(); r.timers.shift().f(); assert.equal(r.log.main.length, 1);
  r.c.ncPrepPads(); r.runAll(); assert.equal(r.log.main.length, 5, 'each pad once: the first run was replaced, the second finished the rest');
});
test('wiring: host.prep calls ncPrepPads, never a loop of ensureLive', () => {
  assert.match(src, /prep:\(\) => \{ try \{ varPrefetch\(\); \} catch\(e\)\{\} ncPrepPads\(\); \},/);
  assert.doesNotMatch(src, /prep:\(\) => \{[^\n]*ensureLive/);
});
