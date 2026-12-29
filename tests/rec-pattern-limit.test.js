// A4: a PATTERN take (LENGTH Until Stop) on a looping song grew without limit: the 5-minute cap skipped pattern takes. It now ends at
// SMP_MAX from where it started, keeps that much, and says so.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { extract } = require('./helpers/extract');

const SR = 100, MAX = 300, wait = ms => new Promise(r => setTimeout(r, ms));
function make(sync){
  const toasts = [], takes = [], cmds = [];
  const env = { RCD:{on:true, sync, chunks:[], pk:[0, 0], hold:[0, 0]}, rcdSet:{ch:'left'}, ctx:{currentTime:0, sampleRate:SR}, S:{bpm:120}, SMP_MAX:MAX,
    rcdMeter(){}, rcdUi(){}, rcdLat:() => 0, toast:m => toasts.push(m), toastErr:m => toasts.push(m), tpLog(){}, setTimeout, performance, a2p:t => t * 1000,
    rcdGo:m => { cmds.push(m); setImmediate(() => env.rcdMsg({done:true})); }, rcdTake:(t, how, beats, pats) => takes.push({t, how, beats, pats}) };
  vm.createContext(env);
  vm.runInContext(extract('index.html', ['rcdMsg', 'rcdCollect', 'rcdNowR', 'rcdPerfS', 'rcdEndAt', 'rcdStop', 'rcdFreeSecs']), env);
  // one second of input as the worklet hands it over
  const sec = s => { env.ctx.currentTime = s + 1; env.rcdMsg({f0:s * SR, ch:[new Float32Array(SR).fill(0.5), new Float32Array(SR)]}); };
  return { env, toasts, takes, cmds, sec };
}

test('an Until Stop take ends by itself at the longest sample there can be, and keeps it', async () => {
  const { env, toasts, takes, cmds, sec } = make({phase:'rec', t0:10, n:1, pats:0, bpm:120});
  for (let s = 0; s < 10 + MAX + 20 && env.RCD.sync; s++){ sec(s); await wait(0); }
  await wait(200);
  assert.equal(takes.length, 1, 'ended without Stop'); assert.equal(takes[0].how, 'sync');
  assert.equal(takes[0].t.data.length, MAX * SR, 'exactly the limit, from where the take started');
  assert.deepEqual(toasts, [`Stopped at ${MAX} s, the longest a sample can be.`]); assert.deepEqual(cmds, ['stop']);
});
test('a take under the limit is left running', () => {
  const { env, takes, toasts, sec } = make({phase:'rec', t0:10, n:1, pats:0, bpm:120});
  for (let s = 0; s < 10 + MAX - 1; s++) sec(s);
  assert.equal(env.RCD.sync.phase, 'rec'); assert.equal(takes.length, 0); assert.equal(toasts.length, 0);
});
test('a pattern edge past the limit cuts at the limit (the input that hands the take over only at the end)', async () => {
  const { env, takes } = make({phase:'rec', t0:0, n:4, pats:0, bpm:120});
  env.RCD.chunks = [{f0:0, ch:[new Float32Array((MAX + 8) * SR), new Float32Array((MAX + 8) * SR)]}]; env.ctx.currentTime = MAX + 9;
  env.rcdEndAt(MAX + 8); await wait(100);
  assert.equal(takes[0].t.data.length, MAX * SR); assert.equal(takes[0].beats, MAX * 2);
});
