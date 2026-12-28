// PAGE AUDIO SLEEPS (N6 step 2, build 920): in a native app, with aset.pgSleep on, the page's own AudioContext is made suspended, wakes when the page itself has to play, and sleeps again. The pieces are cut out of index.html and run in
// a vm. The whole thing on the real page and the real desktop session: native/desktop/tests/e2e/page-sleep.mjs on `native`.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i > 0 && j > i, a); return src.slice(i, j); };
const CODE = cut('const PG_WAIT = 5000', 'const playing = [];') + cut('function audio(){', '\n}\n') + '\n}\n' + cut('function bgWait(){', 'function bgArm(){') + cut('function bgArm(){', '// what a SHOWING app keeps awake') + cut('function bgIdle(){', "\ndocument.addEventListener('visibilitychange'")
  + cut('function audioInterrupted(){', "\ndocument.addEventListener('visibilitychange'") + cut('const heardNow = ', '\n') + '\nthis.api = {pgTurn, pgKeep, pgUse, audio, pgWake, pgHold, pgRest, pgNow, bgIdle, bgWait, audioInterrupted, heardNow, st:() => ({bgSus, pgT, bgSusT})};';
const quiet = c => { c.now += 6000; c.api.bgIdle(); c.now += 5000; c.api.bgIdle(); };
function rig(o = {}) {
  const log = [], timers = [];
  class AC { constructor() { this.state = 'running'; this.currentTime = 3; this.sampleRate = 48000; this.destination = {}; made.push(this); } createGain() { return { gain: { value: 1 }, connect() {} }; } addEventListener() {}
    suspend() { log.push('suspend'); this.state = 'suspended'; return Promise.resolve(); } resume() { log.push('resume'); this.state = 'running'; return Promise.resolve(); } }
  const made = [], c = { made, log, timers, window: { thunderCore: o.shell === false ? undefined : { host: 'desktop' }, AudioContext: AC }, ctx: null, master: null, aset: { vol: 90, pgSleep: o.on !== false }, cpu: {}, aLive: null, rkKick: null, bgSus: false, bgSusT: 0, lastSnd: 0, audioWake: -1e9, idleQT: 0,
    IDLE_SLEEP: true, IDLE_SLEEP_S: 90, IDLE_SLEEP_DESK_S: 300, lpOn: false, intT: 0, rendering: false, midi: { clkIn: false, outIds: ['', ''], access: null, clk: [] }, midiHeld: new Map(), kb: { held: new Set(), susd: new Set() }, synHeld: [], padSrcs: [], RCD: {}, rcdOpening: null, rcdPrev: null, pbPreview: null, SMB: {}, compHeld: new Map(), audHeld: new Map(), amap: { off: 5 }, midiOut: p => (c.outs || []).includes(p), tp: { on: false, nc: false }, phOff: 0,
    document: { hidden: false }, NCON: () => o.engine !== false, ncWantNative: () => o.classic !== true, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), latOf: () => 'interactive', wkLazy: () => true, webCtx() {}, prerender() {}, idleFadeWake() {}, hmWake() {}, idleWake() {}, audStatus() {},
    seqHandHere: () => false, idleHold: () => false, idleQuiet: () => true, pbLog: s => log.push(s), pbState: () => '', tpLog() {}, tStop() { log.push('STOP'); }, toastErr() {}, heardLat: () => 0.01, moFxLat: () => 0,
    now: 1e5, setTimeout: (f, ms) => { timers.push([f, ms]); return timers.length; }, clearTimeout() {} };
  c.performance = { now: () => c.now }; vm.createContext(c); vm.runInContext(CODE, c); return c;
}
test('with the switch on the engine is made suspended, and a tap that the native engine plays does not wake it', () => {
  const c = rig(); c.api.audio(); assert.equal(c.ctx.state, 'suspended'); assert.equal(c.bgSus, true); c.api.audio(); c.api.audio(); assert.deepEqual(c.log.filter(x => x === 'resume'), []);
});
test('the web app, the switch off, no native engine, Classic picked: made running and resumed as before', () => {
  for (const o of [{ shell: false }, { on: false }, { engine: false }, { classic: true }]) { const c = rig(o); c.api.audio(); assert.equal(c.ctx.state, 'running', JSON.stringify(o)); assert.ok(!c.log.includes('suspend')); c.ctx.state = 'suspended'; c.api.audio(); assert.equal(c.ctx.state, 'running'); assert.equal(c.api.bgWait(), 300000); c.log.length = 0; c.api.pgWake(); assert.deepEqual(c.log, []); assert.equal(c.api.pgNow(), 3); }
});
test('pgWake resumes it, audio() leaves it running for the sound, and bgIdle puts it back once it is quiet twice', () => {
  const c = rig(); c.api.audio(); c.api.pgWake(); assert.equal(c.ctx.state, 'running'); assert.equal(c.bgSus, false); c.api.audio(); assert.equal(c.ctx.state, 'running');
  c.api.bgIdle(); assert.equal(c.ctx.state, 'running', 'just asked'); c.now += 6000; c.api.bgIdle(); assert.equal(c.ctx.state, 'running', 'first quiet reading'); c.now += 5000; c.api.bgIdle(); assert.equal(c.ctx.state, 'suspended'); assert.equal(c.bgSus, true);
});
test('a wake while the suspend is still on its way is not lost', () => { const c = rig(); c.api.audio(); c.ctx.state = 'running'; c.log.length = 0; c.api.pgWake(); assert.ok(c.log.includes('resume')); assert.equal(c.bgSus, false); });
test('asked before the engine exists (a song that falls back as the first thing): it is made running', () => { const c = rig(); c.api.pgWake(); c.api.audio(); assert.equal(c.ctx.state, 'running'); });
test('it stays awake for a page song, an open input, MIDI in or out, clock in', () => {
  for (const f of [c => Object.assign(c.tp, { on: true }), c => { c.RCD.io = {}; }, c => { c.RCD.stream = {}; }, c => { c.midi.outIds[1] = 'x'; c.outs = [1]; }, c => { c.rcdOpening = {}; }, c => { c.midi.clk[0] = true; }, c => { c.midi.clkIn = true; }, c => { c.midi.access = { inputs: { size: 1 } }; }]) { const c = rig(); f(c); assert.equal(c.api.pgHold(), false); c.api.audio(); assert.equal(c.ctx.state, 'running'); }
});
test('a native song: the engine may sleep under it, and asleep is not an interruption (no resume, no STOP)', () => {
  const c = rig(); c.api.audio(); c.api.pgWake(); Object.assign(c.tp, { on: true, nc: true }); c.now += 9000; c.api.bgIdle(); c.now += 5000; c.api.bgIdle(); assert.equal(c.ctx.state, 'suspended');
  c.log.length = 0; const n = c.timers.length; c.api.audioInterrupted(); assert.deepEqual(c.log, []); assert.equal(c.timers.length, n);
  c.aset.pgSleep = false; c.api.audioInterrupted(); assert.ok(c.log.includes('resume'), 'the switch off: as before');
});
test('what is drawn runs on the page\'s clock while it may sleep, and on the engine\'s during a page song', () => {
  const c = rig(); c.api.audio(); assert.equal(c.api.pgNow(), 100); assert.equal(c.api.heardNow(), 100); c.tp.on = true; assert.equal(c.api.pgNow(), 3); assert.ok(Math.abs(c.api.heardNow() - 2.99) < 1e-9);
});
test('Reset audio settings turns it off; the row shows in the native apps only and starts on Always on', () => { assert.match(src, /delete a\.noWk; delete a\.pgSleep; return a;/); assert.match(src, /id="pgSleepRow" hidden/); assert.match(src, /\$\('pgSleepRow'\)\.hidden = !window\.thunderCore;/); assert.ok(!/pgSleep:\s*true/.test(src)); });
test('Low power and hidden look as closely as a showing app: a tail, a take, a browser sound or a sustained key is not cut', () => {
  for (const mode of [c => { c.lpOn = true; }, c => { c.document.hidden = true; }, () => {}]) for (const f of [c => { c.idleQuiet = () => false; }, c => { c.rcdPrev = {}; }, c => { c.SMB.prev = {}; }, c => { c.pbPreview = {}; }, c => { c.kb.susd.add(1); }, c => { c.audHeld.set(1, 1); }, c => { c.rcdOpening = {}; }]) {
    const c = rig(); mode(c); c.api.audio(); c.api.pgWake(); f(c); quiet(c); assert.equal(c.ctx.state, 'running'); }
  const c = rig(); c.lpOn = true; c.api.audio(); c.api.pgWake(); quiet(c); assert.equal(c.ctx.state, 'suspended'); });
test('a chosen MIDI output that is not plugged in keeps nothing awake; one that is keeps it awake in both places', () => { const c = rig(); c.midi.outIds[0] = 'x'; assert.equal(c.api.pgHold(), true); c.outs = [0]; assert.equal(c.api.pgHold(), false); c.api.audio(); quiet(c); assert.equal(c.ctx.state, 'running'); });
test('a need that comes while it sleeps wakes it, and MIDI\'s clock map is made anew', () => { const c = rig(); c.api.audio(); c.api.pgKeep(); assert.equal(c.ctx.state, 'suspended'); c.midi.clkIn = true; c.api.pgKeep(); assert.equal(c.ctx.state, 'running'); assert.equal(c.amap.off, null); });
test('many sources at once ask for one resume', async () => { const c = rig(); c.api.audio(); c.ctx.resume = () => { c.log.push('resume'); return new Promise(r => { c.go = () => { c.ctx.state = 'running'; r(); }; }); }; for (let k = 0; k < 8; k++) c.api.pgWake(); assert.equal(c.log.filter(x => x === 'resume').length, 1); c.go(); await new Promise(setImmediate); assert.equal(c.log.filter(x => /woke/.test(x)).length, 1); });
test('the engine\'s hello after the first touch shortens the wait once', () => { const c = rig({ engine: false }); c.api.audio(); c.timers.length = 0; c.api.pgTurn(); assert.equal(c.timers.length, 0); c.NCON = () => true; c.api.pgTurn(); c.api.pgTurn(); assert.deepEqual(c.timers.map(t => t[1]), [5000]); });
test('a preview the page plays wakes it before the player (a live engine starts no source: nothing else would)', () => { assert.match(src, /\n  pgWake\(\); r\.pl\.play\(ev\); return h;/); assert.match(src, /pgWake\(\); rt\.pl\.play\(n\);/); });
