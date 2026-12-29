// A1: the browser's input going away mid-take (the track ends) must keep what was recorded, as the helper's and the shell's input do.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { extract } = require('./helpers/extract');

const SR = 1000, wait = ms => new Promise(r => setTimeout(r, ms));
async function open(mode) {
  const toasts = [], takes = [], ended = [], log = { closed: 0 };
  const track = { getSettings: () => ({ channelCount: 2 }), addEventListener: (k, f) => { if (k === 'ended') ended.push(f); }, stop() {} };
  let node = null;
  // the recorder worklet: what it holds comes back, marked done, when it is told to stop
  class Node { constructor() { node = this; this.held = null; this.port = { onmessage: null, postMessage: m => { if (m === 'stop') setImmediate(() => { const h = this.held; this.held = null;
    this.port.onmessage && this.port.onmessage({ data: { f0: h ? h.f0 : 0, ch: h ? h.ch : [], done: true } }); }); } }; } connect() {} disconnect() {} }
  const ctx = { currentTime: 1, sampleRate: SR, state: 'running', createMediaStreamSource: () => ({ connect() {}, disconnect() {} }), createGain: () => ({ gain: {}, connect() {}, disconnect() {} }) };
  const env = { RCD: { gen: 0, on: false, sync: null, chunks: [], pk: [0, 0], hold: [0, 0] }, rcdSet: { ch: 'stereo', mode, mon: false, nchs: {} }, ctx, S: { bpm: 120 }, tp: { bpm: 120 }, SMP_MAX: 600, IOAPI: null, IOH: {}, aset: {}, master: {},
    AudioWorkletNode: Node, addModuleSrc: async () => {}, RCD_WORKLET: '', navigator: { mediaDevices: { getUserMedia: async () => ({ getAudioTracks: () => [track], getTracks: () => [track] }) } },
    pgWake() {}, audio() {}, wkNote() {}, webNote() {}, tpLog() {}, natIn: () => false, rcdSave() {}, rcdRoute() {}, rcdMeter() {}, rcdCloseIo() {}, rcdClk() {}, rcdUi() {}, rcdMonSet() {}, rcdLat: () => 0,
    rcdGo: m => node.port.postMessage(m), rcdTake: (t, how, beats, pats) => takes.push({ t, how, beats, pats }), toast: m => toasts.push(m), toastErr: m => toasts.push(m), setTimeout, performance, a2p: t => t * 1000 };
  vm.createContext(env);
  vm.runInContext(extract('index.html', ['rcdOpen2', 'rcdClose', 'rcdMsg', 'rcdCollect', 'rcdNowR', 'rcdPerfS', 'rcdEndAt', 'rcdFreeSecs', 'rcdStop', 'rcdAbort']), env);
  assert.equal(await env.rcdOpen2(), true);
  const hold = (f0, n) => { node.held = { f0, ch: [new Float32Array(n).fill(0.5), new Float32Array(n).fill(0.25)] }; };
  return { env, toasts, takes, log, hold, unplug: () => ended.forEach(f => f()) };
}

test('a FREE take is kept when the input is lost, then the input is closed', async () => {
  const { env, toasts, takes, hold, unplug } = await open('free');
  env.RCD.on = true; env.RCD.t0w = 1; env.RCD.node.port.postMessage('go'); hold(1000, 2000);
  env.ctx.currentTime = 3; unplug(); await wait(250);
  assert.equal(takes.length, 1, 'the take was handed over'); assert.equal(takes[0].how, 'free'); assert.equal(takes[0].t.data.length, 2000);
  assert.match(toasts.join('|'), /Audio input lost: the take so far is kept/);
  assert.equal(env.RCD.on, false); assert.equal(env.RCD.stream, null, 'closed once the take was in');
});
test('a PATTERN take that is recording ends where the input was lost and is kept', async () => {
  const { env, takes, hold, unplug } = await open('sync');
  env.RCD.on = true; env.RCD.sync = { phase: 'rec', t0: 1, n: 1, bpm: 120 }; hold(1000, 1500);   // frames 1.0 s to 2.5 s
  env.ctx.currentTime = 2.5; unplug(); env.ctx.currentTime = 3; await wait(300);
  assert.equal(takes.length, 1); assert.equal(takes[0].how, 'sync'); assert.equal(takes[0].t.data.length, 1500);
  assert.equal(env.RCD.sync, null); assert.equal(env.RCD.stream, null);
});
test('an armed PATTERN take (nothing recorded yet) is dropped, and the message claims nothing', async () => {
  const { env, toasts, takes, unplug } = await open('sync');
  env.RCD.on = true; env.RCD.sync = { phase: 'armed' }; unplug(); await wait(150);
  assert.equal(takes.length, 0); assert.equal(env.RCD.sync, null); assert.equal(env.RCD.stream, null);
  assert.deepEqual(toasts, ['Audio input lost']);
});
test('a FREE take already stopping when the input is lost still arrives', async () => {
  const { env, takes, hold, unplug } = await open('free');
  env.RCD.on = true; env.RCD.t0w = 1; hold(1000, 800); env.rcdStop(); unplug(); await wait(250);
  assert.equal(takes.length, 1); assert.equal(takes[0].t.data.length, 800); assert.equal(env.RCD.stream, null);
});
