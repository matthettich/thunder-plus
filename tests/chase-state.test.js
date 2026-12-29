// S4 (code audit, 28 Dec): a song started below the top (PLAY from a row, RESUME, the screen-off hand-over) lost the tempo (TPO), LPB, groove and last instrument
// that the rows above had set. The yardstick: from row N on, the notes are those of a play from the top. No browser: the generated sequencer, the page's own chaseEvs.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), X = require('./helpers/extract');
const src = H.read('index.html');
const NT = 32, MT = 32;
const C = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), C, { filename: 'seq-core.js' });
const chaseEvs = vm.runInContext(`(() => { ${X.extract('index.html', ['CHASE_T', 'chaseEvs'])}\nreturn chaseEvs; })()`, C);
const FXI = n => vm.runInContext(`FXC.indexOf('${n}')`, C);
const copy = o => JSON.parse(JSON.stringify(o));
/* 6 song rows, a 4-line phrase per track and row, a note on lines 0 to 3. Only row 0 names an instrument (track 1: 01). cmds: {track: {songRow: {line: [[cmd, v]]}}} */
function mkSong(cmds, tracks = [1, 2]){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [], tune: new Array(12).fill(0), insts: [{ pad: 0, pan: 128 }, { pad: 1, pan: 30 }], parts: [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [], mix: [], tfx: [], mfx: [], smute: new Array(256).fill(0), perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  for (const t of [...tracks, ...(cmds[MT] ? [MT] : [])]) for (let y = 0; y < 6; y++){
    S.phrases.push(Array.from({ length: 4 }, (_, i) => { const r = [t === MT ? -1 : 48, -1, -1, -1, 0, y === 0 && i === 0 && t === 1 ? 1 : -1, -1, 0, -1, 0, -1, 0];
      (((cmds[t] || {})[y] || {})[i] || []).forEach(([c, v], k) => { r[6 + k * 2] = FXI(c); r[7 + k * 2] = v; }); return r; }));
    S.plen.push(4); S.chains.push([[S.phrases.length - 1, 0]]); S.song[y][t] = S.chains.length - 1; }
  return S;
}
function run(S, o){
  const sq = C.makeSeq(S, 'song', Object.assign({ row: 0, once: true, sim: true }, o)), out = [];
  for (let i = 0; i < 400 && sq.alive(); i++){ const r = sq.step(); out.push({ t: r.t, row: Math.min(...r.pos.filter(Boolean).map(p => p.row).filter(v => v >= 0)), notes: copy(r.evs.filter(e => e.type === 'note')) }); }
  return out;
}
function mid(S, row, o){
  C.__S = S; vm.runInContext('S = __S;', C);
  const fx = {}; chaseEvs(row, 0, undefined, fx);
  return { st0: fx.st0, steps: run(S, Object.assign({ row }, o, fx.st0 ? { st0: copy(fx.st0) } : {}, fx.fx0 ? { fx0: copy(fx.fx0) } : {})) };
}
const notes = (steps, t0) => steps.flatMap(s => s.notes.map(n => [Math.round((n.t - t0) * 1e6), n.track, n.pad]));
function sameAsFromTheTop(S, row, msg){
  C.__S = S; vm.runInContext('S = __S;', C);
  const top = run(copy(S)), i0 = top.findIndex(s => s.row >= row), m = mid(copy(S), row);
  assert.deepEqual(notes(m.steps, 0), notes(top.slice(i0), top[i0].t), msg);
  return m;
}
for (const [name, cmds, tracks] of [
  ['TPO', { 1: { 0: { 0: [['TPO', 240]] } } }],
  // (LPB and TIC on one track of several leave the tracks read before it a line out for the rest of the song, so those two are one track here)
  ['LPB', { 1: { 0: { 0: [['LPB', 8]] } } }, [1]],
  ['GRV (a track)', { 2: { 0: { 0: [['GRV', 0x84]] } } }],
  ['GGR with TIC (the song)', { 1: { 0: { 0: [['GGR', 0x93], ['TIC', 12]] } } }, [1]],
  ['the last instrument', {}],
]) test(`a start below the top keeps ${name}: the notes are those of a play from the top`, () => {
  for (const row of [1, 2, 4]) sameAsFromTheTop(mkSong(cmds, tracks), row, name + ', row ' + row);
});
test('what a row sets on the start row or later is not read early, and a song that sets nothing hands nothing over', () => {
  const S = mkSong({ 1: { 3: { 0: [['TPO', 240]] } } }, [1, 2]);
  S.phrases[S.chains[S.song[0][1]][0][0]][0][5] = -1;
  assert.equal(sameAsFromTheTop(S, 2, 'TPO later').st0, undefined);
});
test('RESUME\'s own positions (o.at) keep the chased state too', () => {
  const S = mkSong({ 2: { 0: { 0: [['GRV', 0x84]] } } });
  C.__S = S; vm.runInContext('S = __S;', C);
  const at = [null, { row: 2, cr: 0, step: 0, phrase: S.chains[S.song[2][1]][0][0] }, { row: 3, cr: 0, step: 0, phrase: S.chains[S.song[3][2]][0][0] }];
  const m = mid(S, 2, { at, atRef: 1 }), n = m.steps[0].notes;
  assert.equal(n.find(e => e.track === 1).pad, 1, 'the instrument of track 1');
  const two = m.steps.filter(s => s.notes.some(e => e.track === 2)).slice(0, 3).map(s => s.t);
  assert.ok(Math.abs((two[1] - two[0]) - (two[2] - two[1])) > 0.01, 'track 2, on its own row, keeps its groove: ' + two);
});
test('the page: PLAY hands the state to both sequencers, tells the player the tempo, and RENDER FROM takes it too', () => {
  assert.match(src, /if \(fx\.st0\) o = Object\.assign\(\{\}, o, \{st0:fx\.st0\}\);/);
  assert.match(src, /const coreO = o => \{[^\n]*'st0'/);
  assert.match(src, /rt\.pl\.play\(\{type:'tempo', t:t0start, bpm:seq\.bpm, tks:seq\.tks\}\)/);
  assert.match(src, /w\.seq\.stIn\(fx\.st0\)/);
});

// ---------- a real page (opt-in: TP_BROWSER_TESTS=1) ----------
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', require('path').join(H.ROOT, 'node_modules/playwright/index.mjs')].find(f => require('fs').existsSync(f));
test('in a real page: PLAY from row 2, RESUME and the hand-over keep the TPO tempo of row 0 (and RESUME each track\'s row), on both sequencers', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 170000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1440, height: 900 });
  try {
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), H.read('sounds/ELECTRO.thunder'));
    await app(B.page, `(() => { const r = S.phrases[S.chains[S.song[0][0]][0][0]][0]; r[10] = FXC.indexOf('TPO'); r[11] = 200; return 1; })()`);
    const J = async e => JSON.parse(await app(B.page, `JSON.stringify(${e})`));
    const spy = `(() => { window.__tempo = []; const o = rt.pl.play; if (!o.__spy){ rt.pl.play = e => { if (e.type === 'tempo') window.__tempo.push(e.bpm); return o(e); }; rt.pl.play.__spy = 1; } return 1; })()`;
    const until = async sec => { for (let i = 0; i < 600 && !(await app(B.page, `tp.on && ctx.currentTime - tp.t0 > ${sec}`)); i++) await B.page.waitForTimeout(100); await B.page.waitForTimeout(200); };
    for (const core of [false, true]){
      await B.page.evaluate(c => window.__seqTest.coreOn(c), core);
      await app(B.page, `tStart('song', {row:0}); 1`); await until(0.2); await app(B.page, 'tStop(); 1'); await B.page.waitForTimeout(300);
      await app(B.page, spy); await app(B.page, `tStart('song', {row:2}); 1`); await until(0.6);
      let r = await J(`({core: tp.core, bpm: tp.bpm, sent: window.__tempo})`); assert.equal(r.core, core); assert.equal(r.bpm, 200, 'PLAY from row 2: ' + JSON.stringify(r)); assert.equal(r.sent[0], 200);
      // RESUME, with the tracks' own rows as they were: stop, then PLAY again from the spot
      await app(B.page, `setResume(true), tStop(), 1`); await B.page.waitForTimeout(300);
      const before = await J(`tp.paused && tp.paused.pos.map(p => p && p.row)`); assert.ok(before, 'a resume point');
      await app(B.page, spy); await app(B.page, `tStart('song', {row:tp.paused.row}); 1`); await until(0.3);
      r = await J(`({core: tp.core, bpm: tp.bpm, sent: window.__tempo})`); assert.equal(r.bpm, 200, 'RESUME: ' + JSON.stringify(r)); assert.equal(r.sent[0], 200);
      // the hand-over's own call (seqHandover): the step it was on, on the page's sequencer
      await app(B.page, spy); await app(B.page, `(() => { const P = posNow(), ref = P.findIndex(p => p && p.row >= 0); tStart('song', {row:P[ref].row, rz:{ref, row:P[ref].row, step:P[ref].step, pos:P}, rzT:null, page:true}); return 1; })()`); await until(0.3);
      r = await J(`({core: tp.core, bpm: tp.bpm, sent: window.__tempo})`); assert.equal(r.core, false); assert.equal(r.bpm, 200, 'hand-over: ' + JSON.stringify(r)); assert.equal(r.sent[0], 200);
      await app(B.page, 'setResume(false), tStop(), 1'); await B.page.waitForTimeout(300);
    }
    const errs = B.errors.filter(e => !/MIDI|requestMIDIAccess|AudioContext was not allowed|favicon|Failed to load resource/i.test(e)); assert.deepEqual(errs, []);
  } finally { await B.close(); }
});
