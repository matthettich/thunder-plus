// Fable review, page side (21 Dec 2026): idle fade counts the page's own players and MIDI that passes the filters, the hand-over message for a
// sequencer error, stereo preset previews and the native look-ahead with an Output delay. The page's functions are cut out of index.html and run alone.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const app = H.read('index.html'), CLIENT = H.read('thunder-core-client.js');
const cut = (re) => { const m = app.match(re); assert.ok(m, 'not found: ' + re); return m[0]; };

/* ---------- the idle fade's busy list ---------- */
function busyRig() {
  const c = vm.createContext({ tp: {}, rendering: false, midi: {}, midiHeld: new Map(), kb: { held: new Map() }, synHeld: [], padSrcs: [], sndPH: [], RCD: {}, SMB: {}, rcdPrev: null, pbPreview: null });
  vm.runInContext(cut(/function idleFadeBusy\(\)\{[\s\S]*?\n?[^\n]*catch\(e\)\{ return true; \} \}/), c);
  return c;
}
test('idle fade: a take playing back, a take on the keys, a browser audition and a preset preview hold it off', () => {
  const c = busyRig(); assert.equal(c.idleFadeBusy(), false);
  for (const [on, off] of [['rcdPrev = {}', 'rcdPrev = null'], ['RCD.kv = new Map([["KeyA", {}]])', 'RCD.kv = new Map()'], ['SMB.prev = {}', 'SMB.prev = null'], ['pbPreview = {}', 'pbPreview = null']]) {
    vm.runInContext(on, c); assert.equal(c.idleFadeBusy(), true, on);
    vm.runInContext(off, c); assert.equal(c.idleFadeBusy(), false, off);
  }
});
test('the sample browser lets go of an audition when it ends (or the app would never idle)', async () => {
  const src = { connect() {}, start() {} };
  const c = vm.createContext({ SMB: { prev: null, sel: 0, ui: {} }, smbRows: () => [{ name: 'a' }], smbOpen: async () => ({ buf: {} }), audio() {}, master: {}, ctx: { createBufferSource: () => src }, toastErr() {}, natClip: () => null, natClipSoon: () => null });
  vm.runInContext(cut(/function smbStop\(\)\{[^\n]*\nasync function smbAudition\(i\)\{[\s\S]*?\n\}/), c);
  await c.smbAudition(0); assert.equal(c.SMB.prev, src);
  src.onended(); assert.equal(c.SMB.prev, null);
});

/* ---------- MIDI that counts as input ---------- */
function midiRig() {
  const woke = [], clk = [];
  const c = vm.createContext({ performance: { now: () => 0 }, idleFadeWake: () => woke.push(1), clkFrom: src => src !== 'other', clkIn: st => clk.push(st),
    midi: { inId: 'mine', inCh: 0, cc: {}, notes: [], learn: false, vel: true }, mx: {}, lxp: {}, view: '', kb: { held: new Map() }, midiHeld: new Map(), ccMove: () => true,
    kbActive: () => false, nslots: () => 0, isSyn: () => false, cur: 0 });
  vm.runInContext(cut(/function onMidi\(e, src\)\{[\s\S]*?\n\}/), c);
  const send = (bytes, src = 'mine') => { woke.length = 0; c.onMidi({ data: bytes }, src); return woke.length > 0; };
  return { send, clk };
}
test('idle fade: MIDI clock, active sensing and excluded ports or channels are not input', () => {
  const r = midiRig();
  assert.equal(r.send([0xF8]), false, 'clock'); assert.equal(r.send([0xFE]), false, 'active sensing'); assert.equal(r.send([0xFC]), false, 'stop');
  assert.equal(r.send([0x90, 60, 100], 'other'), false, 'another port'); assert.equal(r.send([0x91, 60, 100]), false, 'another channel');
  assert.equal(r.send([0xF0, 1, 2]), false, 'system exclusive');
  assert.deepEqual(r.clk, [0xF8, 0xFC], 'the clock still reaches clock in');
});
test('idle fade: a note, a knob, Start and Continue are input', () => {
  const r = midiRig();
  assert.equal(r.send([0x90, 60, 100]), true); assert.equal(r.send([0xB0, 1, 2]), true); assert.equal(r.send([0xFA]), true); assert.equal(r.send([0xFB]), true);
});

/* ---------- the hand-over from the audio-thread sequencer ---------- */
function failRig() {
  const toasts = [];
  const c = vm.createContext({ core: {}, tp: { pos: [], mode: 'song' }, MT: 8, posNow: () => c.tp.pos, tStop() {}, tStart() {}, loopCarry: () => ({}), coreDrop() {}, tpLog() {}, pbLog() {}, toast: m => toasts.push(m),
    ctx: { state: 'running', currentTime: 0 }, performance: { now: () => c.now * 1000 }, coreWanted: () => false, coreLoad() {} });
  c.now = 0;
  vm.runInContext(cut(/function coreFail\(self\)\{[\s\S]*?toast\([^\n]*5000\); \}/) + '\n' + cut(/const CORE_BAD_MAX = 3, CORE_OK_N = 5;\nfunction coreHealStep[\s\S]*?\nfunction coreHeal\(\)\{[\s\S]*?coreLoad\(\); \} catch\(e\)\{\} \}/), c);
  const steady = () => { for (let i = 0; i < 10; i++) { c.now += 2; c.ctx.currentTime += 2; c.coreHeal(); } };
  return { c, toasts, steady };
}
test('a sequencer or processor error says so, and stays on Classic for the session', () => {
  for (const why of ['error: x is not a function', 'processor error']) {
    const r = failRig(); r.c.coreFail({ why });
    assert.match(r.toasts[0], /^The tight-timing sequencer hit an error, so .*Classic/);
    assert.doesNotMatch(r.toasts[0], /clock/);
    r.steady(); assert.equal(r.c.core.bad, true, why);
  }
});
test('clock drift keeps its message and still heals', () => {
  const r = failRig(); r.c.coreFail();
  assert.match(r.toasts[0], /^The audio clock went out of step/);
  r.steady(); assert.equal(r.c.core.bad, false);
  r.c.coreFail({ why: 'deaf' }); assert.match(r.toasts[1], /^The device couldn’t keep up/);
});

/* ---------- preset preview ---------- */
async function preview(renderAsync, renderVoice) {
  const made = [];
  const ctx = { createBuffer: (ch, n) => { const b = { ch: [], numberOfChannels: ch, length: n, copyToChannel: (d, i) => { b.ch[i] = d; } }; made.push(b); return b; }, createBufferSource: () => ({ connect() {}, start() {} }) };
  const c = vm.createContext({ Float32Array, ctx, audio() {}, padSR: () => 48000, isSyn: () => false, cur: 0, renderAsync, renderVoice, toast() {}, toastErr: m => { throw new Error(m); }, master: {}, natClip: () => null, natClipSoon: () => null });
  vm.runInContext(cut(/function stBuf\(ac, d, d2, sr\)\{[^\n]*/) + '\n' + cut(/let pbOpen = null, pbPreview = null;\nfunction stopPreview[\s\S]*?\n\}/), c);
  await c.previewVoice({});
  return made[0];
}
test('preset preview plays both sides of a stereo render, from the Worker and from the page', async () => {
  const L = Float32Array.of(1, 0), R = Float32Array.of(0, 1);
  for (const b of [await preview(async () => ({ data: L, data2: R })), await preview(async () => { throw new Error('no worker'); }, () => Object.assign(L.slice(), { r: R }))]) {
    assert.equal(b.numberOfChannels, 2); assert.deepEqual([...b.ch[1]], [0, 1]);
  }
  const mono = await preview(async () => ({ data: L, data2: null })); assert.equal(mono.numberOfChannels, 1);
});

/* ---------- the native look-ahead and a port's Output delay ---------- */
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
async function client(cfg) {
  const sent = [], T = new Map(); let id = 0, now = 0;
  const sb = { Promise, Error, JSON, Object, Array, Math, isFinite, Date, setTimeout: (fn, ms) => { T.set(++id, { fn, at: now + (ms | 0) }); return id; }, clearTimeout: k => T.delete(k), setInterval: () => 0, clearInterval() {} };
  sb.window = sb;
  sb.thunderCore = { host: 'linux', send: m => sent.push(m), ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true, midi: true, devices: true }, sr: 48000 } : { ok: true, rev: m.rev, reasons: [], warn: [] }), on() {}, off() {} };
  vm.createContext(sb); vm.runInContext(CLIENT, sb);
  const tp = {}, host = { S: () => ({ song: [] }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 1, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep() {}, begin: (m, o, seq) => { tp.seq = seq; return o || {}; }, playing: () => false, fallback() {}, stopped() {}, midiCfg: () => cfg };
  const NC = sb.__thunderClient; await NC.attach(host); await flush(); NC.midiCfg(cfg);   // as the page does once its MIDI is up
  const run = ms => { const end = now + ms; for (const [k, t] of [...T].sort((a, b) => a[1].at - b[1].at)) if (t.at <= end && T.has(k)) { T.delete(k); now = t.at; t.fn(); } now = end; };
  return { NC, sent, run, leads: () => sent.filter(m => m.t === 'lead').map(m => m.s), play: async () => { NC.start('song', { row: 0 }); await flush(); run(10); await flush(); } };
}
for (const [delays, steady] of [[[0, 0, 0, 0], 0.10], [[0, 40, 0, 0], 0.14], [[200, 0, 0, 0], 0.30], [[-50, 0, 0, 0], 0.10]]) {
  test(`native look-ahead with Output delays ${delays} ms settles at ${steady} s`, async () => {
    const r = await client({ outs: ['a', '', '', ''], gearDelay: delays }); await r.play();
    r.run(2000); assert.equal(r.leads().at(-1), steady);
  });
}
test('native look-ahead is recomputed when the MIDI config changes during a PLAY', async () => {
  const r = await client({ outs: ['a', '', '', ''], gearDelay: [0, 0, 0, 0] }); await r.play(); r.run(2000);
  assert.equal(r.leads().at(-1), 0.10);
  r.NC.midiCfg({ outs: ['a', '', '', ''], gearDelay: [120, 0, 0, 0] }); assert.equal(r.leads().at(-1), 0.22);
  r.NC.midiCfg({ outs: ['a', '', '', ''], gearDelay: [0, 0, 0, 0] }); assert.equal(r.leads().at(-1), 0.10);
});
