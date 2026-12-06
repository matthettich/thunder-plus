// ML (docs/port/MASTER-LEARN-NATIVE.md): THE REFERENCE FOR THE PUMP WINDOWS ON THE NATIVE ENGINE: pump MASTER in the real ThunderFx worklet (pump-dump.mjs's runner: the TFX_SRC template of index.html
// with the shipped pump/pump.wasm), fed the 'mix' signal, with a window subscribed ({ptel}: the full snapshot and the sample feeds every 12 blocks) and LEARN started, then cancelled ({phold} kind 3, a = 1 / 3).
// Cancel, not finish: the output stays MASTER's pass-through, so the comparison is about the hold and the telemetry, not about a learned plan the fast-math wasm and the strict native build would compute a hair apart.
//   node native/tools/fxhold-dump.mjs <outDir>   writes <outDir>/v_learn_master.json / .in.f32 / .f32 (pump-dump's format; test_fxhold_web reads it)
import fs from 'node:fs';
import path from 'node:path';
import { runCase, pumpEntry } from './pump-dump.mjs';
import { f32b } from './fx-dump.mjs';

const jsonRep = (k, v) => ArrayBuffer.isView(v) ? Array.from(v) : (typeof v === 'number' && !Number.isFinite(v) ? String(v) : v);
export const CASE = { name: 'v_learn_master', sig: 'mix', frames: 96000, chain: [pumpEntry('master', { slot: 0 })],
  msgs: [{ b: 0, msg: { ptel: { key: '0:pmaster', on: true, back: 2048 } } }, { b: 40, msg: { phold: { key: '0:pmaster', kind: 3, a: 1, b: 0, c: 0, d: 0 } } },
    { b: 500, msg: { phold: { key: '0:pmaster', kind: 3, a: 3, b: 0, c: 0, d: 0 } } }, { b: 700, msg: { ptel: { key: '0:pmaster', on: false } } }] };
// ML-3d: LEARN on pump MASTER for 3 s of the 'mix' signal, FINISH, then the worklet's own state read ({pst}: pump_state_get 'analysis' every 192 blocks, a slot with pso) posts the learned text: the bytes the song keeps.
export const CASE2 = { name: 'v_learn_state', sig: 'mix', frames: 1400 * 128, chain: [Object.assign(pumpEntry('master', { slot: 0 }), { pst: { analysis: '' }, pso: ['analysis'] })],
  msgs: [{ b: 40, msg: { phold: { key: '0:pmaster', kind: 3, a: 1, b: 0, c: 0, d: 0 } } }, { b: 1150, msg: { phold: { key: '0:pmaster', kind: 3, a: 2, b: 0, c: 0, d: 0 } } }] };
const out = process.argv[2] || '/tmp/ml/fxhold-ref';
fs.mkdirSync(out, { recursive: true });
for (const c of [CASE, CASE2]) {
  const r = runCase(c), all = new Float32Array(r.n * 2), inn = new Float32Array(r.n * 2);
  all.set(r.outs[0][0], 0); all.set(r.outs[0][1], r.n); inn.set(r.ins[0][0], 0); inn.set(r.ins[0][1], r.n);
  const frames = r.tel.filter(e => e.m.pump && e.m.pump.some(f => f.rings)).length, states = r.tel.filter(e => e.m.pst).length;
  if (c === CASE && !frames) { console.error('fxhold-dump: the worklet posted no window frame'); process.exit(1); }
  if (c === CASE2 && !states) { console.error('fxhold-dump: the worklet posted no state text'); process.exit(1); }
  fs.writeFileSync(path.join(out, c.name + '.json'), JSON.stringify({ name: c.name, n: r.n, chain: c.chain, msgs: c.msgs, posted: r.tel }, jsonRep));
  fs.writeFileSync(path.join(out, c.name + '.in.f32'), f32b(inn)); fs.writeFileSync(path.join(out, c.name + '.f32'), f32b(all));
  console.log(`wrote ${c.name} to ${out} (${frames} window frames, ${states} state posts)`);
}
