// E2: the native I/O helper crashing has to reach the page: a take is kept, the input goes back to off, and it can be started again.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { extract } = require('./helpers/extract');
const { boot, withElectron } = require('./helpers/fake-electron');

const gone = w => w.sent.filter(s => s[0] === 'thunder:io-gone').length;
const start = m => m.handlers['thunder:io-start'](m.win().ipcEvent);

test('main: the helper exiting is told to the page, and the next start forks a new one', async () => {
  const m = boot();
  assert.equal((await start(m)).ok, true);
  m.children[0].emit('exit', 1);
  assert.equal(gone(m.win()), 1, 'the page was told');
  assert.equal((await start(m)).ok, true); assert.equal(m.children.length, 2, 'a fresh helper');
});
test('main: a helper the shell stopped itself is not reported as lost', async () => {
  const m = boot(); await start(m);
  const w = m.win(); w.ev.closed(); m.children[0].emit('exit', 0);
  assert.equal(gone(w), 0);
});

test('preload: io.onGone hears thunder:io-gone', () => {
  const on = {}; let api = null, heard = 0;
  withElectron({ contextBridge: { exposeInMainWorld: (n, o) => { api = o; } }, ipcRenderer: { on: (c, f) => { on[c] = f; }, sendSync: () => null, invoke() {}, send() {} }, webUtils: {} }, 'electron/preload.js');
  api.io.onGone(() => heard++); on['thunder:io-gone']({});
  assert.equal(heard, 1);
});

// ---- the page: the real recorder and helper-input functions, against a port that has gone ----
const wait = ms => new Promise(r => setTimeout(r, ms));
async function open(mode) {
  const toasts = [], takes = [], log = { nmLost: 0, closed: 0 };
  class Node { constructor() { this.held = null; this.port = { onmessage: null, postMessage: m => { if (m === 'stop') setImmediate(() => { const h = this.held; this.held = null;
    this.port.onmessage && this.port.onmessage({ data: { f0: h ? h.f0 : 0, ch: h ? h.ch : [], done: true } }); }); } }; } connect() {} disconnect() {} }
  const ctx = { currentTime: 1, sampleRate: 1000 };
  const env = { RCD: { gen: 0, on: false, sync: null, chunks: [], pk: [0, 0], hold: [0, 0] }, rcdSet: { mode, mon: false }, ctx, S: { bpm: 120 }, SMP_MAX: 600,
    IOAPI: {}, IOH: { state: 'ready', devices: [{ inId: 'a' }], port: { onmessage: () => {}, close: () => log.closed++ }, midi: true, clk: 0, clkT: 1 }, IOIN_WORKLET: '', NM: { acc: null }, iohPend: new Map(), iohHelloT: 0,
    nmLost: () => log.nmLost++, AudioWorkletNode: Node, addModuleSrc: async () => {}, iohReady: async () => true, rcdInputs: async () => [], iohInDev: () => ({ inId: 'a', name: 'Interface' }), iohClock: async () => true,
    iohAsk: async m => m.op === 'open' ? { op: 'opened', ok: true, channels: 2, deviceRate: 1000 } : null,
    wkNote() {}, tpLog() {}, natIn: () => false, mapUpd() {}, p2a: t => t, rcdMeter() {}, rcdClk() {}, rcdUi() {}, rcdClose: () => { env.rcdCloseIo(); env.closedRec = true; }, rcdLat: () => 0,
    rcdGo: m => env.RCD.node.port.postMessage(m), rcdTake: (t, how) => takes.push({ t, how }), toast: m => toasts.push(m), toastErr: m => toasts.push(m), setTimeout, clearTimeout, setInterval, clearInterval, performance, a2p: t => t * 1000 };
  vm.createContext(env);
  vm.runInContext(extract('index.html', ['rcdOpenIo', 'rcdCloseIo', 'iohDied', 'rcdMsg', 'rcdCollect', 'rcdNowR', 'rcdPerfS', 'rcdEndAt', 'rcdFreeSecs', 'rcdStop', 'rcdAbort']), env);
  const rec = new Node(); rec.port.onmessage = e => env.rcdMsg(e.data); Object.assign(env.RCD, { node: rec, ctx });
  assert.equal(await env.rcdOpenIo(rec, {}), true);
  const hold = (f0, n) => { rec.held = { f0, ch: [new Float32Array(n).fill(0.5), new Float32Array(n).fill(0.25)] }; };
  return { env, toasts, takes, log, hold };
}
const off = env => { assert.equal(env.IOH.state, 'off', 'the next open starts it again'); assert.equal(env.IOH.port, null); assert.equal(env.RCD.io, null); };

test('page: a FREE take is kept when the helper dies, and the input goes back to off', async () => {
  const { env, toasts, takes, log, hold } = await open('free');
  env.RCD.on = true; env.RCD.t0w = 1; hold(1000, 2000); env.ctx.currentTime = 3;
  env.iohDied(); await wait(250);
  assert.equal(takes.length, 1); assert.equal(takes[0].t.data.length, 2000);
  assert.match(toasts.join('|'), /Audio input lost.*the take so far is kept/);
  off(env); assert.equal(log.closed, 1); assert.equal(env.closedRec, true); assert.equal(env.IOH.devices.length, 0);
});
test('page: a PATTERN take that is recording ends where the helper died and is kept', async () => {
  const { env, takes, hold } = await open('sync');
  env.RCD.on = true; env.RCD.sync = { phase: 'rec', t0: 1, n: 1, bpm: 120 }; hold(1000, 1500); env.ctx.currentTime = 2.5;
  env.iohDied(); env.ctx.currentTime = 3; await wait(300);
  assert.equal(takes.length, 1); assert.equal(takes[0].how, 'sync'); assert.equal(takes[0].t.data.length, 1500); off(env);
});
test('page: a PATTERN take already closing is left to finish, not dropped', async () => {
  const { env, takes, hold } = await open('sync');
  env.RCD.on = true; env.RCD.sync = { phase: 'rec', t0: 1, n: 1, bpm: 120 }; hold(1000, 1500); env.ctx.currentTime = 2.5;
  env.rcdEndAt(2.5); env.iohDied(); env.ctx.currentTime = 3; await wait(300);
  assert.equal(takes.length, 1); assert.equal(takes[0].t.data.length, 1500); off(env);
});
test('page: with native MIDI connected, MIDI is let go and reconnected too', async () => {
  const { env, log } = await open('free');
  env.NM.acc = {}; env.iohDied();
  assert.equal(log.nmLost, 1); assert.equal(env.RCD.io, null);
});
test('page: a helper dying while the input opens says so: no quiet fall-back to the browser’s two inputs', async () => {
  const toasts = []; let asked = 0;
  class Node { constructor() { this.port = {}; } disconnect() {} }
  const env = { RCD: { gen: 0, on: false, sync: null, ctx: null }, rcdSet: {}, aset: {}, IOAPI: {}, IOH: { state: 'ready' }, master: {}, ctx: { state: 'running', createGain: () => ({ gain: {}, connect() {}, disconnect() {} }) },
    pgWake() {}, audio() {}, natIn: () => false, wkNote() {}, webNote() {}, tpLog() {}, addModuleSrc: async () => {}, RCD_WORKLET: '', AudioWorkletNode: Node, rcdMsg() {}, rcdCloseIo() {},
    rcdOpenIo: async () => { env.IOH.deaths = 1; env.IOH.state = 'off'; env.RCD.ioWhy = 'Interface wouldn’t open: no answer'; return false; },
    navigator: { mediaDevices: { getUserMedia: async () => { asked++; throw new Error('x'); } } }, toastErr: m => toasts.push(m) };
  vm.createContext(env); vm.runInContext(extract('index.html', ['rcdOpen2']), env);
  assert.equal(await env.rcdOpen2(), false);
  assert.equal(asked, 0); assert.match(toasts.join('|'), /Native input failed/);
});
