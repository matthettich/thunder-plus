// MEASURE OUTPUT DELAY, INPUT LOST (audit F2): when the input went away while it ran, the run waited for ever (the recorder it
// waited on had been closed). midiLatRun is cut out of index.html and run in a vm with a fake input and a fake clock.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const { extract } = require('./helpers/extract');

function rig({ clock = true } = {}) {
  let now = 1, wall = 0;
  const log = { aborted: 0, closed: 0, stopped: 0 }, says = [];
  const ctx = { sampleRate: 1000, get currentTime() { return now; }, createBuffer: () => ({ getChannelData: () => new Float32Array(4) }), createBufferSource: () => ({ connect() {}, start() {}, stop() { log.stopped++; } }) };
  const c = { RCD: { on: false, chunks: [], stream: {}, ui: null }, MLT: { GAP: 0.25, PER: 0.6, say: t => says.push(t) }, ctx, master: {}, midiOut: () => true, natIn: () => false, rcdOpen: async () => true,
    rcdMonSet() {}, mapUpd() {}, webNote() {}, msend() {}, rcdLat: () => 0, moFxLat: () => 0, mltOnset: () => null, performance: { now: () => wall },
    setTimeout: f => setImmediate(() => { wall += 50; if (clock) now += 0.05; f(); }),
    rcdGo: m => { if (m === 'stop' && c.answers && c.RCD.stream) setImmediate(() => { const f = c.RCD.onDone; c.RCD.onDone = null; if (f) f(); }); },
    rcdCollect: () => ({ data: new Float32Array(10), data2: null }), rcdClose: () => { log.closed++; c.RCD.stream = null; },
    rcdAbort: () => { log.aborted++; c.RCD.on = false; c.RCD.onDone = null; }, answers: true };
  vm.createContext(c);
  vm.runInContext(extract('index.html', ['midiLatRun']), c);
  const within = p => Promise.race([p, new Promise((_, rej) => setTimeout(() => rej(new Error('still waiting after 3 s')), 3000).unref())]);
  return { c, log, says, run: () => within(c.midiLatRun(0, 0, 60, 4)) };
}
test('a run with the input there finishes (as before)', async () => {
  const r = rig(); const out = await r.run(); assert.ok(Array.isArray(out)); assert.equal(r.log.aborted, 0); assert.equal(r.c.RCD.meas, false);
});
test('the input lost during the hits ends the run at once and says so; the clicks still to come are stopped', async () => {
  const r = rig(); const p = r.run(); await new Promise(res => setImmediate(res)); await new Promise(res => setImmediate(res));
  r.c.RCD.on = false; r.c.RCD.stream = null;   // as the lost handler leaves it
  await assert.rejects(p, /the audio input was lost/); assert.equal(r.log.stopped, 4); assert.equal(r.c.RCD.meas, false);
});
test('a recorder that never answers Stop times out', async () => {
  const r = rig(); r.c.answers = false; await assert.rejects(r.run(), /the audio stopped answering/); assert.equal(r.c.RCD.on, false); assert.equal(r.log.closed, 1);
});
test('audio whose clock has stopped times out', async () => {
  const r = rig({ clock: false }); await assert.rejects(r.run(), /the audio stopped answering/); assert.equal(r.c.RCD.on, false);
});
test('the input-lost handlers drop a measuring run instead of keeping it as a take', () => {
  const src = require('./helpers').read('index.html');
  assert.match(src, /else if \(RCD\.meas\) rcdAbort\(\); else if \(!R && RCD\.on\) rcdStop\(\);/);
  assert.match(src, /else if \(RCD\.meas \|\| \(R && R\.phase === 'armed'\)\) rcdAbort\(\); else if \(!R && RCD\.on\) rcdStop\(\);/);   // (the browser input's ended handler, merged with the helper path's closing rule)
});
