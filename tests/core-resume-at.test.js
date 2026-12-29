// S3 (code audit, 28 Dec): RESUME on the audio-thread sequencer started every track on the reference track's song row. The page hands each track's own position
// (o.at, o.atRef) to makeSeq; coreO, which builds what the core's PLAY / prep messages carry, left both out. The real coreO, core processor and sequencer, no browser.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), X = require('./helpers/extract');
const NT = 32;
const C = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), C, { filename: 'seq-core.js' }); C.__tcNodes = new Map();
const coreO = vm.runInNewContext(`let freeBt = 0; ${X.extract('index.html', ['coreO'])}\ncoreO;`);
const copy = o => JSON.parse(JSON.stringify(o));
// tracks 0 and 1, a 4-line phrase of their own on each of 6 song rows
function mkSong(){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [], tune: new Array(12).fill(0), insts: [{ pad: 0 }], parts: [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [], mix: [], tfx: [], mfx: [], smute: new Array(256).fill(0), perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  for (const t of [0, 1]) for (let y = 0; y < 6; y++){ S.phrases.push(Array.from({ length: 4 }, () => [48, 0, 0, 0, 0, 0, -1, 0, -1, 0, -1, 0])); S.plen.push(4); S.chains.push([[S.phrases.length - 1, 0]]); S.song[y][t] = S.chains.length - 1; }
  return S;
}
const S = mkSong(), pid = (y, t) => S.chains[S.song[y][t]][0][0];
// stopped with track 1 a row ahead of track 0 (the reference)
const at = [{ row: 2, cr: 0, step: 2, phrase: pid(2, 0) }, { row: 3, cr: 0, step: 2, phrase: pid(3, 1) }];
const o = { row: 2, at, atRef: 0 };
const rowsOf = seq => { const r = seq.step(); return [r.pos[0].row, r.pos[1].row]; };

test('coreO carries each track\'s position to the audio thread', () => {
  assert.deepEqual(copy(coreO(o)), { row: 2, at, atRef: 0 });
  assert.equal(coreO({ row: 0, at, atRef: 0 }).atRef, 0, 'a reference track 0 is kept');
});
for (const [name, rs] of [['from a line top (no replay)', undefined], ['mid-row (the silent replay)', { ref: 0, row: 2, step: 2 }]])
  test(`core PLAY, ${name}: each track continues on its own row, as the page's sequencer does`, () => {
    C.__S = copy(S); vm.runInContext('S = __S;', C);
    const page = C.makeSeq(C.__S, 'song', Object.assign({}, o, { live: true }));
    if (rs) for (let i = 0; i < rs.step; i++) page.step();
    const core = new C.__registered['thunder-core']();
    if (rs) core.prep({ op: 'prep', mode: 'song', o: copy(coreO(o)), rs });
    let first; if (rs){ const run = core.chaseRun.bind(core); core.chaseRun = (c, ms) => { run(c, ms); first = c.first; }; }
    core.play({ op: 'play', mode: 'song', o: copy(coreO(o)), rs, t0: 5, gen: 1 });
    const want = rowsOf(page); assert.deepEqual(want, [2, 3], 'the page');
    assert.deepEqual(rs ? [first.pos[0].row, first.pos[1].row] : rowsOf(core.seq), want, 'the core');
    if (rs) assert.deepEqual(rowsOf(core.seq), rowsOf(page), 'and the step after it');
  });
