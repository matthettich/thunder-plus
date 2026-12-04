// The 1 Nov PERFORM block (index.html: targets, scenes, macros, LFO shapes, the song fields) and latency compensation's plan,
// cut out of the real file and run in a vm, plus source guards for the sequencer's hooks (CND, NUD, RTV, SLC, XFD, MAC,
// LK1–LK4, PRT, the track LFO).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');

function cut(re, what){ const m = src.match(re); assert.ok(m, `index.html: could not find ${what}; the code moved or changed shape, so this test needs updating`); return m[0]; }

function perfCtx(){
  const blk = cut(/^var PERF_SCENES = [^\n]*PLFO_SHAPES = [^\n]*\n/m, 'the PERFORM sizes, set once above the saved-song load (build 698)')   // the page sets them there, before PERFORM runs
    + cut(/\/\* ===== PERFORM \(owner, 1 Nov[\s\S]*?\n(?=function makeSeq\(S, mode, o\)\{)/, 'the PERFORM block');
  const NT = 4, MT = 4;
  const c = vm.createContext({ Math, JSON, Object, Array, Map, Set, String, Number, isNaN, NT, MT,
    clamp: (v, a, b) => Math.min(b, Math.max(a, v)), int: (v, d) => Number.isFinite(+v) && v !== null && v !== '' ? Math.round(+v) : d,
    d2: n => String(n).padStart(2, '0'), hx: n => n.toString(16).toUpperCase().padStart(2, '0'),
    TFX: { eq: { n: 'EQ', ps: [{ k: 'treble', l: 'TREBLE', min: 0, max: 255 }, { k: 'mid', l: 'MID', min: 0, max: 100 }] } }, isPumpT: () => false,
    ctx: null, rt: null });
  vm.runInContext(blk, c);
  c.S = { mix: Array.from({ length: NT }, () => ({ vol: 224, pan: 128 })), tfx: Array.from({ length: NT }, () => [null]), mfx: [null], insts: [{ pad: 0 }] };
  c.S.tfx[1][0] = { type: 'eq', on: true, treble: 64, mid: 50 };
  c.S.perf = c.freshPerf();
  return c;
}

test('perform: targets, own values, labels and the song fields survive a save and load', () => {
  const c = perfCtx();
  assert.ok(c.tgtOk('vol:3') && c.tgtOk('fx:1:0:1') && c.tgtOk('cut:0') && !c.tgtOk('vol') && !c.tgtOk('fx:1:0') && !c.tgtOk('x:1'));
  assert.equal(c.tgtOwn('vol:0'), 224); assert.equal(c.tgtOwn('pan:2'), 128);
  assert.equal(c.tgtOwn('fx:1:0:0'), 64); assert.equal(c.tgtOwn('fx:1:0:1'), 128, 'MID 50 of 0–100 is 80 hex');
  assert.equal(c.tgtOwn('cut:0'), 255); assert.equal(c.tgtOwn('res:0'), 0);
  assert.match(c.tgtLabel('fx:1:0:1'), /TRACK 02 · FX1 EQ MID/);
  const P = c.S.perf; P.sc[2] = { n: 'drop', v: { 'vol:0': 10, 'bogus': 3 } }; P.mac[1].tg.push({ id: 'pan:1', lo: 20, hi: 300 }); P.lk[2] = ['dec:2', null, 'x', null]; P.lfo[1] = [{ id: 'pan:1', sh: 9, rt: 99, dp: 80 }];
  const back = c.normPerf(JSON.parse(JSON.stringify(P)));
  assert.deepEqual(JSON.parse(JSON.stringify(back.sc[2])), { n: 'drop', v: { 'vol:0': 10 } }, 'an unknown target is dropped');
  assert.equal(back.mac[1].tg[0].hi, 255, 'values clamp to FF');
  assert.deepEqual(JSON.parse(JSON.stringify(back.lk[2])), ['dec:2', null, null, null]);
  assert.equal(back.lfo[1][0].sh, c.PLFO_SHAPES.length - 1); assert.equal(back.lfo[1][0].rt, c.PLFO_RATES.length - 1);
  assert.equal(c.normPerf(null).sc.length, 16); assert.equal(c.normParts('x').length, 16);
});

test('perform: eight LFOs a track, RATE SYNC | LINES (build 734): fields, validation, old songs unchanged, beats a cycle follow the LPB', () => {
  const c = perfCtx(), P = c.S.perf; assert.equal(c.PLFO_MAX, 8);
  P.lfo[0] = Array.from({ length: 12 }, (_, i) => ({ id: 'pan:1', sh: 0, rt: 3, dp: 100 + i }));
  P.lfo[1] = [{ id: 'pan:1', sh: 2, rt: 4, dp: 80 }, { id: 'pan:1', sh: 2, rt: 4, dp: 80, rm: 1, ln: 12 }, { id: 'pan:1', rm: 1 }, { id: 'pan:1', rm: 1, ln: 9999 }, { id: 'pan:1', rm: 0, ln: -5 }, { id: 'pan:1', rm: 7, ln: 'x' }];
  const back = JSON.parse(JSON.stringify(c.normPerf(JSON.parse(JSON.stringify(P)))));
  assert.equal(back.lfo[0].length, 8, 'at most eight');
  const L = back.lfo[1];
  assert.deepEqual(L[0], { id: 'pan:1', sh: 2, rt: 4, dp: 80 }, 'an old LFO gains no fields: SYNC');
  assert.deepEqual([L[1].rm, L[1].ln], [1, 12]);
  assert.deepEqual([L[2].rm, L[2].ln], [1, undefined], 'LINES without ln: the default (16) is applied where it is read');
  assert.deepEqual([L[3].rm, L[3].ln], [1, 256], 'ln clamps to 256');
  assert.deepEqual([L[4].rm, L[4].ln], [undefined, 1], 'rm 0 is SYNC; ln clamps up to 1 (kept for switching back)');
  assert.deepEqual([L[5].rm, L[5].ln], [undefined, 16], 'an rm that is not 1 is SYNC; a junk ln is 16');
  // beats a cycle: SYNC = PLFO_RATES[rt]; LINES = ln / lpb
  assert.equal(c.lfoBpc({ rt: 3 }, 8), 1); assert.equal(c.lfoBpc({ rt: 5 }, 2), 4, 'SYNC ignores the LPB');
  assert.equal(c.lfoBpc({ rm: 1, ln: 16 }, 4), 4); assert.equal(c.lfoBpc({ rm: 1, ln: 16 }, 8), 2, 'LINES: twice the lines a beat, half the beats');
  assert.equal(c.lfoBpc({ rm: 1 }, 4), 4, 'no ln: 16'); assert.equal(c.lfoBpc({ rm: 1, ln: 3 }, 0), 0.75, 'no LPB: 4');
});
test('perform: MOD build 2 fields md / tm / tf / ph are validated and an old LFO gains none', () => {
  const c = perfCtx(), P = c.S.perf;
  P.lfo[0] = [{ id: 'pan:1', sh: 0, rt: 3, dp: 100, md: 1, tm: 2, tf: 1, ph: 1 }, { id: 'pan:1', md: 0, tm: 3, tf: 2, ph: 'x' }, { id: 'pan:1', tm: 1 }, { id: 'pan:1', sh: 1, rt: 3, dp: 9 }];
  const L = JSON.parse(JSON.stringify(c.normPerf(JSON.parse(JSON.stringify(P))))).lfo[0];
  assert.deepEqual([L[0].md, L[0].tm, L[0].tf, L[0].ph], [1, 2, 1, 1]);
  assert.deepEqual([L[1].md, L[1].tm, L[1].tf, L[1].ph], [undefined, undefined, undefined, undefined], 'anything else is the default: loop, no trigger, SYNC');
  assert.deepEqual([L[2].tm, L[2].tf], [1, undefined]);
  assert.deepEqual(L[3], { id: 'pan:1', sh: 1, rt: 3, dp: 9 }, 'an old LFO gains no fields');
});
test('perform: the crossfader morphs A to B (from the song’s own where a scene lacks a target) and macros win', () => {
  const c = perfCtx(), P = c.S.perf;
  P.xa = 0; P.xb = 1; P.sc[0].v = { 'vol:0': 0 }; P.sc[1].v = { 'vol:0': 200, 'pan:1': 0 };
  let m = c.perfResolve({ xf: 0, mac: [] }); assert.equal(m.get('vol:0'), 0); assert.equal(m.get('pan:1'), 128, 'pan:1 at A: the song’s own');
  m = c.perfResolve({ xf: 255, mac: [] }); assert.equal(m.get('vol:0'), 200); assert.equal(m.get('pan:1'), 0);
  m = c.perfResolve({ xf: 128, mac: [] }); assert.equal(m.get('vol:0'), 100); assert.equal(m.get('pan:1'), 64);
  P.mac[0].tg = [{ id: 'vol:0', lo: 255, hi: 55 }];
  m = c.perfResolve({ xf: 255, mac: [255] }); assert.equal(m.get('vol:0'), 55, 'a macro over a scene; HIGH under LOW turns it the other way');
  m = c.perfResolve({ xf: 255, mac: [null] }); assert.equal(m.get('vol:0'), 255, 'no live value: the macro’s start value (0 → LOW)');
});

test('perform: target events, part events and LFO shapes', () => {
  const c = perfCtx(), pno = new Map();
  assert.deepEqual(JSON.parse(JSON.stringify(c.tgtEvs('vol:2', 99, 1, pno))), [{ type: 'tva', t: 1, track: 2, v: 99 }]);
  assert.deepEqual(JSON.parse(JSON.stringify(c.tgtEvs('fx:1:0:1', null, 2, pno))), [{ type: 'fxp', t: 2, track: 1, slot: 0, pi: 1, v: 128 }], 'null: back to the slot’s own');
  assert.deepEqual(c.tgtEvs('fx:2:0:0', 5, 0, pno).length, 0, 'an empty slot gets nothing');
  c.tgtEvs('cut:3', 40, 0, pno); assert.equal(pno.get(3).cut, 40); c.tgtEvs('cut:3', null, 0, pno); assert.equal(pno.get(3).cut, undefined);
  const ev = c.partEvs(c.partSnap(), 0); assert.equal(ev.filter(e => e.type === 'tva').length, 4); assert.equal(ev.filter(e => e.type === 'fxp').length, 2);
  for (let sh = 0; sh < 6; sh++) for (let k = 0; k <= 20; k++){ const v = c.lfoAt(sh, k / 20, 3); assert.ok(v >= -1 && v <= 1, `shape ${sh} in range`); }
  assert.equal(c.lfoAt(5, 0.1, 7), c.lfoAt(5, 0.9, 7), 'random holds its value for a cycle');
});

test('sequencer hooks: conditions, nudge, retrigger curve, slices, perform commands and the LFO', () => {
  for (const n of ['CND', 'NUD', 'RTV', 'SLC', 'XFD', 'MAC', 'LK1', 'LK2', 'LK3', 'LK4', 'PRT']) assert.match(cut(/const FXC = \[[\s\S]*?\];/, 'FXC'), new RegExp(`'${n}'`), n + ' in FXC');
  assert.match(src, /if \(fx\.CND != null\)\{ const ty = Math\.min\(7, fx\.CND & 15\)/, 'CND');
  assert.match(src, /const nud = fx\.NUD != null \? s8\(fx\.NUD\) \* tick : 0;/, 'NUD');
  assert.match(src, /rv = fx\.RTV != null \? s8\(fx\.RTV\) : null/, 'RTV');
  assert.match(src, /k = sl \? ev\.slc % slc :/, 'SLC in applyChop');
  assert.match(src, /if \(fx\.XFD != null\)\{ PF\.xf = fx\.XFD; perfDiff\(evs, at\); \}/, 'XFD');
  assert.match(src, /TRACK LFO \(owner, 1 Nov/, 'track LFO');
  assert.match(src, /else if \(ev\.type === 'tva'\)/, 'the player takes TVA');
  assert.match(src, /S\.perf = normPerf\(j\.perf\); S\.parts = normParts\(j\.parts\);/, 'normSong keeps them');
});

test('latency compensation: the plan lines direct tracks, sends and bus sources up', () => {
  const blk = cut(/function pdcPlan\(sr\)\{[\s\S]*?\n\}\n/, 'pdcPlan');
  const NT = 4, lat = { 0: 0, 1: 0, 2: 0, 3: 100 };   // samples; track 3 is a bus with a latent effect
  const c = vm.createContext({ Math, Map, Set, NT, MT: 32, aset: { pdc: true }, S: { tfx: [[], [], [], []] },
    pumpChainLatency: (A, sr) => lat[c.S.tfx.indexOf(A)] || 0,
    busPlan: () => ({ feeds: new Map([[3, [0, 1]]]), pure: new Set([0]) }) });
  vm.runInContext(blk, c);
  const p = c.pdcPlan(1);
  assert.equal(p.T, 100);
  assert.equal(p.d.get(0), 0, 'a pure source: heard only through its bus');
  assert.equal(p.d.get(1), 100, 'a send: its direct copy waits for the bus');
  assert.equal(p.d.get(2), 100, 'a plain track waits');
  assert.equal(p.d.get(3), 0, 'the latest path waits for nothing');
  c.aset.pdc = false; assert.ok(c.pdcPlan(1).T > 0, 'a setting saved as false before AUTO existed reads as auto: the plan stands');
  c.aset.pdcMode = 'off'; assert.equal(c.pdcPlan(1).T, 0, 'off: nothing moves'); c.aset.pdcMode = 'auto'; assert.ok(c.pdcPlan(1).T > 0);
});

test('bus groups: every source takes its bus’s colour, a send too (5 Nov: sends are striped, not one olive)', () => {
  const fn = cut(/function busGroups\(\)\{[\s\S]*?\n\}\nconst SEND_COLOR = '[^']+';/, 'busGroups');
  const c = vm.createContext({ Map, Set, BUS_COLORS: ['#111111', '#222222'], busPlan: () => ({ feeds: new Map([[3, [0, 1]], [5, [3]]]), pure: new Set([0, 3]) }) });
  vm.runInContext(fn.replace('const SEND_COLOR', 'var SEND_COLOR'), c);
  const g = c.busGroups();
  assert.equal(g.get(3), '#111111'); assert.equal(g.get(5), '#222222');
  assert.equal(g.get(0), '#111111', 'a pure source: its bus’s colour');
  assert.equal(g.get(1), '#111111', 'a send: its bus’s colour (drawn striped)');
});

test('perform: a track holds up to eight LFOs; the old single object still loads', () => {
  const c = perfCtx(), J = o => JSON.parse(JSON.stringify(o)), L = (id, o) => Object.assign({ id, sh: 1, rt: 2, dp: 90 }, o);
  assert.equal(c.PLFO_MAX, 8);
  let b = c.normPerf({ lfo: { 1: { id: 'pan:1', sh: 2, rt: 4, dp: 70 } } });
  assert.deepEqual(J(b.lfo[1]), [{ id: 'pan:1', sh: 2, rt: 4, dp: 70 }], 'the old object is a one-entry array');
  b = c.normPerf({ lfo: { 0: Array.from({ length: 11 }, (_, i) => L('vol:' + (i % 4))) } });
  assert.equal(b.lfo[0].length, 8, 'capped at eight');
  b = c.normPerf({ lfo: { 0: [L('bogus'), null, 5, L('vol:0'), { sh: 1 }, L('cut:1')], 1: [L('bogus')], 2: [], 3: { id: 'x' } } });
  assert.deepEqual(J(b.lfo[0].map(l => l.id)), ['vol:0', 'cut:1'], 'bad entries dropped');
  assert.ok(!(1 in b.lfo) && !(2 in b.lfo) && !(3 in b.lfo), 'no empty array is stored');
  const a = c.normPerf({ lfo: { 2: [L('vol:2'), L('vol:2', { sh: 4, rt: 99, dp: 999 })] } }), again = c.normPerf(J(a));
  assert.deepEqual(J(again.lfo), J(a.lfo), 'round trip'); assert.equal(a.lfo[2][1].rt, c.PLFO_RATES.length - 1); assert.equal(a.lfo[2][1].dp, 255);
});

test('perform: the sequencer (index.html and the audio-thread core) plays every LFO of a track', () => {
  for (const f of ['index.html', 'core/seq-core.js']){
    const t = H.read(f), i = t.indexOf('const La = PFS.lfo[t]'); assert.ok(i > 0, f + ': iterates the LFO array');
    const blk = t.slice(i, i + 1500);
    assert.match(blk, /Array\.isArray\(La\)/); assert.match(blk, /j < La\.length/, f + ': sums every LFO on a target'); assert.match(blk, /v \+= lfoVal\(M, /, f + ': adds, not overwrites');
    assert.doesNotMatch(t, /PFS\.lfo\[t\];\s*if \(L && /, f + ': no single-object reader left');
  }
});

test('MOD screen: sits between FX and PROJECT in the tab order, and the Alt+digit keys reach all eight screens', () => {
  const m = src.match(/VIEWS = (\[[^\]]*\])/); assert.ok(m, 'VIEWS not found');
  const V = JSON.parse(m[1].replace(/'/g, '"'));
  assert.deepEqual(V.slice(-3), ['fx', 'mod', 'project'], 'VIEWS order: …fx, mod, project');
  assert.equal(V.length, 8);
  assert.match(src, /VNAME = \{[^}]*mod:'MOD'/); assert.match(src, /\[data-v="mod"\]\{--tc:#/);
  assert.equal((src.match(/\^Digit\[1-8\]\$\/\.test\(e\.code\)\)[^}]{0,80}go\(VIEWS/g) || []).length, 2, 'the two Alt+digit tests');
  assert.equal((src.match(/\/\^Digit\(\[1-8\]\)\$\//g) || []).length, 1, 'viewKey');
  assert.ok(!/Digit\[1-7\]|Digit\(\[1-7\]\)/.test(src), 'no Alt+digit test still stops at 7');
  assert.match(src, /dir === 'right' && \(tv === 'inst' \|\| tv === 'mixer' \|\| tv === 'fx' \|\| tv === 'mod'\)/, 'SHIFT+▶ walks FX → MOD → PROJECT');
  assert.match(src, /dir === 'left' && \(tv === 'mixer' \|\| tv === 'fx' \|\| tv === 'mod' \|\| tv === 'project'\)/, 'SHIFT+◀ walks back');
});
