// …waves: a module that emits a non-finite sample is zeroed and rebuilt, as in …chains (audit M4). Without it a latched NaN
// kept a waves pad silent until the patch was reloaded.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');

const m = (id, type, params) => ({ id, type, params: params || {} });
const PATCH = (poly) => ({ format: 'waves.patch', version: 1,
  modules: [...(poly ? [m('h', 'hostIn')] : []), m('v', 'vco'), m('f', 'vcf'), m('o', 'out', { slot: 1, level: 1 })],
  cables: [...(poly ? [{ from: ['h', 'pitch'], to: ['v', 'pitch'] }] : []), { from: ['v', 'out'], to: ['f', 'in'] }, { from: ['f', 'out'], to: ['o', 'in'] }] });

for (const poly of [false, true]) test('waves: a ' + (poly ? 'per-voice' : 'mono') + ' module whose state latches NaN is zeroed, rebuilt and heard again', () => {
  const ctx = H.freezeClock(H.pageScope()); H.load(ctx, 'waves/waves-worklet.js');
  const W = ctx.WavesDSP, def = W.MODULES.vcf, real = def.process;
  try {
    // a filter state that latches: once poisoned, this state object emits NaN for good
    def.process = (st, io, c) => { real(st, io, c); if (st.poisoned) for (const k in io.out) io.out[k].fill(NaN); };
    const e = new W.WavesEngine(48000, {}); e.loadPatch(PATCH(poly)); e.noteOn(0, 1);
    const run = n => { let pk = 0, bad = 0; for (let b = 0; b < n; b++){ e.process(128); for (const x of e.bus(1)){ if (x - x !== 0) bad++; else pk = Math.max(pk, Math.abs(x)); } } return { pk, bad }; };
    assert.ok(run(20).pk > .01, 'the patch sounds');
    let n = 0; for (const [k, s] of e._states) if (k.split('#')[0] === 'f'){ s.st.poisoned = true; n++; }
    assert.ok(n > 0);
    assert.equal(run(1).bad, 0, 'the bad block is not passed on');
    const after = run(40); assert.equal(after.bad, 0); assert.ok(after.pk > .01, 'heard again (' + after.pk + ')');
    assert.ok(e.nanScrubs > 0); assert.equal(e.nanLast, 'f');
  } finally { def.process = real; }
});

test('waves: a module that is NaN block after block rests a second at a time, not rebuilt every block', () => {
  const ctx = H.freezeClock(H.pageScope()); H.load(ctx, 'waves/waves-worklet.js');
  const W = ctx.WavesDSP, def = W.MODULES.vcf, real = def.process, create = def.create; let made = 0;
  try {
    def.process = (st, io) => { for (const k in io.out) io.out[k].fill(NaN); };
    def.create = sr => { made++; return create(sr); };
    const e = new W.WavesEngine(48000, {}); e.loadPatch(PATCH(false));
    for (let b = 0; b < 375; b++) e.process(128);   // one second
    assert.ok(made <= 9, made + ' states made in a second');
  } finally { def.process = real; def.create = create; }
});
