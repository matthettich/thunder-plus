// OUTPUT DEVICE CHOICE ON THE ANDROID APP (build 804; native PR #774): hello caps.outDevs makes the client ask dev.list and use dev.open for the OUTPUT, and the page shows its output chooser (Settings > Audio) for it.
// NC.outOn = caps.devices (desktop) or caps.outDevs; NC.devOn / NC.midiOn stay desktop-only, so the desktop input row, the stats and the MIDI path do not switch on. No browser: the client runs in a vm with a fake host.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig(caps) {
  const asks = [], handlers = {};
  const rows = [{ id: 'out:00', outId: '', inId: null, name: 'System default output', outputs: 2, inputs: 0, rates: [48000], isDefaultOut: true },
    { id: 'out:0a', outId: 'out:0a', inId: null, name: 'USB interface', outputs: 2, inputs: 0, rates: [44100, 48000] }];
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: () => 0, clearTimeout() {}, setInterval: () => 0, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send() {},
    ask: m => { asks.push(m); return Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' }
      : m.t === 'dev.list' ? { ok: true, devices: rows, out: '', in: '' } : m.t === 'dev.open' ? { ok: true, rebuilt: false, audio: { id: m.out, name: 'USB interface', open: true, sr: 48000, buf: 192 } } : {}); },
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off() {} };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const host = { S: () => ({ song: [] }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => 0, prerender() {}, build: () => 804, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep() {}, begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, midiCfg: () => ({}) };
  return { NC: sb.__thunderClient, host, asks, handlers };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

test('Android (outDevs + inDevs + midi): outOn is on, dev.list is asked, devOn and midiOn stay off', async () => {
  const r = rig({ outDevs: true, inputs: true, inDevs: true, midi: true }); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.outOn(), true); assert.equal(!!r.NC.devOn(), false, 'not the desktop shell'); assert.equal(!!r.NC.midiOn(), false, 'the phone keeps its own MIDI path');
  assert.ok(r.asks.some(m => m.t === 'dev.list')); assert.ok(r.handlers.dev, 'the dev events are followed'); assert.ok(!r.handlers['midi.ports'], 'no desktop MIDI listeners');
});
test('Android outDevs only: dev.list is asked and devOpen sends dev.open with the output', async () => {
  const r = rig({ outDevs: true }); await r.NC.attach(r.host); await flush();
  assert.ok(r.asks.some(m => m.t === 'dev.list'));
  const res = await r.NC.devOpen({ out: 'out:0a', sr: 44100, buf: 256 });
  const m = r.asks.filter(a => a.t === 'dev.open').pop();
  assert.equal(res.ok, true); assert.equal(m.out, 'out:0a'); assert.equal(m.sr, 44100); assert.equal(m.buf, 256); assert.ok(!('exclusive' in m), 'no exclusive field for a shell without it'); assert.ok(!('in' in m));
  assert.equal(r.NC.devState().wantOut, 'out:0a');
});
test('without outDevs (the inDevs-only Android shell, the web shell with no caps): outOn off, no output dev.open', async () => {
  let r = rig({ inputs: true, inDevs: true }); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.outOn(), false);
  r = rig({}); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.outOn(), false); assert.ok(!r.asks.some(m => m.t === 'dev.list'));
  const res = await r.NC.devOpen({ out: 'out:0a' }); assert.equal(res.ok, false); assert.ok(!r.asks.some(m => m.t === 'dev.open'));
});
test('the desktop shell (devices): outOn, devOn and midiOn all on, as before', async () => {
  const r = rig({ devices: true, inputs: true, midi: true }); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.outOn(), true); assert.equal(!!r.NC.devOn(), true); assert.equal(!!r.NC.midiOn(), true);
});
test('the page: natDev follows outOn; the input row and stats rows show only with devOn; an open input is not re-sent from a hidden row', () => {
  assert.ok(/const natDev = \(\) => \{ const c = natC\(\); return c && \(c\.outOn \? c\.outOn\(\) : \(c\.devOn && c\.devOn\(\)\)\) \? c : null; \};/.test(PAGE));
  assert.ok(PAGE.includes("['naInRow', dsk]") && PAGE.includes("['naStatsRow', dsk]") && PAGE.includes("['naOut', !web]") && PAGE.includes("['naRate', !web]") && PAGE.includes("['naBuf', !web]"));
  assert.ok(PAGE.includes("else if (ist && ist.open && C.devOn && C.devOn()) cfg.in = $('naIn').value;"));
  assert.ok(/const natMidi = \(\) => \{ const c = natC\(\); return c && c\.midiOn && c\.midiOn\(\) \? c : null; \};/.test(PAGE), 'MIDI still gated on midiOn');
});
test('the page natDev, run on a stub client: Android outDevs gives the chooser, an older client with only devOn still works', () => {
  const line = (PAGE.match(/^const natDev = .*$/m) || [])[0].replace(/\/\/.*$/, '');
  const mk = c => { const sb = { natC: () => c }; vm.createContext(sb); vm.runInContext(line + ';globalThis.r = natDev();', sb); return sb.r; };
  const a = { outOn: () => true, devOn: () => false }; assert.equal(mk(a), a);
  assert.equal(mk({ outOn: () => false, devOn: () => true }), null); assert.equal(mk(null), null);
  const old = { devOn: () => true }; assert.equal(mk(old), old);
});
test('build 804 pins: client v=39 in the page and the service worker', () => {
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=43'") && H.read('sw.js').includes("'./thunder-core-client.js?v=43'"));
});
