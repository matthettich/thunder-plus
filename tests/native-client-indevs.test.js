// REC (c), build 793: the Android live shell says hello caps.inputs + caps.inDevs (not caps.devices). The client then uses dev.list / dev.open for the INPUT (NC.inOn), while NC.devOn / NC.midiOn stay
// desktop-only (caps.devices): the phone keeps its own MIDI path and Settings > Audio does not switch to the shell's output list. No browser: the client runs in a vm with a fake host and core.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');

function rig(caps) {
  const asks = [], handlers = {};
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: () => 0, clearTimeout() {}, setInterval: () => 0, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send() {},
    ask: m => { asks.push(m); return Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' }
      : m.t === 'dev.list' ? { ok: true, devices: [{ id: 'in:01', inId: 'in:01', outId: null, name: 'Mic', inputs: 2, outputs: 0 }], out: '', in: '' } : m.t === 'dev.open' ? { ok: true } : {}); },
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off() {} };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const host = { S: () => ({ song: [] }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => 0, prerender() {}, build: () => 793, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep() {}, begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, midiCfg: () => ({}) };
  return { NC: sb.__thunderClient, host, asks, handlers };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

test('Android (inputs + inDevs): the input is on, dev.list is asked, MIDI and devices stay off', async () => {
  const r = rig({ inputs: true, inDevs: true, midi: true }); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.inOn(), true);
  assert.equal(!!r.NC.devOn(), false, 'not the desktop shell');
  assert.equal(!!r.NC.midiOn(), false, 'the phone keeps its own MIDI path');
  assert.ok(r.asks.some(m => m.t === 'dev.list'), 'the input list is fetched');
  assert.ok(!r.handlers['midi.ports'], 'no desktop MIDI listeners');
});
test('a shell with neither devices nor inDevs: no input, no dev.list', async () => {
  const r = rig({ inputs: true }); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.inOn(), false);
  assert.ok(!r.asks.some(m => m.t === 'dev.list'));
});
test('the desktop shell (devices + inputs + midi): unchanged', async () => {
  const r = rig({ devices: true, inputs: true, midi: true }); await r.NC.attach(r.host); await flush();
  assert.equal(!!r.NC.inOn(), true); assert.equal(!!r.NC.devOn(), true); assert.equal(!!r.NC.midiOn(), true);
});
