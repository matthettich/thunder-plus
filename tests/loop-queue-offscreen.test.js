// S9 (code audit, 28 Dec): a queued LOOP was only engaged by draw() (syncLoop, which read the positions frame() had drained), so off the tracker screen, or with the
// screen off, the song played past the row; and the hand-over / a core let go dropped the queue and looped whatever row was playing.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers'), X = require('./helpers/extract');
const src = H.read('index.html');
function scope(){
  const log = [], c = vm.createContext({ performance: { now: () => 100000 }, log });
  vm.runInContext(`let loopPat = true, loopQ = true, loopQY = 5, patRow = -1, patCur = -1, loopSel = false, lsLock = false, loopArm = null, selA = null, tv = 'song';
    const cs = {song:{y:5}}, ctx = {currentTime:10}, posNow = () => null, keyVis = () => {}, patLoopRow = () => patRow, onPset = () => false, lpSelHeld = () => null;
    const tp = {on:true, mode:'song', loopV:'', nc:false, q:[], seq:{setLoop:l => log.push(l)}};
    ${X.extract('index.html', ['loopQReached', 'syncLoop'])}
    this.tp = tp; this.run = () => syncLoop(); this.q = () => loopQ;`, c);
  return c;
}
const step = (t, row) => ({ t, pos: [{ row, phrase: 1, step: 0 }] });
test('off screen the queued loop engages from the rows heard, not before', () => {
  const c = scope();
  c.tp.q.push(step(9.5, 4), step(10.2, 5)); c.run(); assert.equal(c.q(), true, 'row 5 is booked, not heard'); assert.equal(c.log.length, 0);
  c.tp.q.length = 0; c.tp.q.push(step(9.9, 5), step(10.2, 6)); c.run(); assert.equal(c.q(), false);
  assert.deepEqual(JSON.parse(JSON.stringify(c.log)), [{ v: 'pat', y0: 5, y1: 5 }]); assert.equal(c.tp.loopV, 'pat');
});
test('a row heard long ago, or one a track has left since, does not engage it', () => {
  const c = scope();
  c.tp.q.push(step(3, 5)); c.run(); assert.equal(c.q(), true, 'an old row left undrained');
  c.tp.q.length = 0; c.tp.q.push(step(9.4, 5), step(9.9, 6)); c.run(); assert.equal(c.q(), true, 'the track is on row 6 now');
});
test('the sequencer\'s own ticks drive it, and the hand-over and a core let go carry LOOP on', () => {
  assert.match(src, /function pumpRun\(\)\{[\s\S]{0,400}?if \(loopQ\) syncLoop\(\);[\s\S]{0,200}?if \(tp\.core\) return corePump\(\);/, 'page and audio-thread sequencer (a Worker\'s timer)');
  assert.match(src, /row:it => \{ if \(!tp\.nc[^\n]*if \(loopQ\) syncLoop\(\);/, 'native engine');
  for (const f of ['seqHandover', 'coreFail']) assert.match(X.extract('index.html', [f]), /loopCarry\(\)/, f);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', require('path').join(H.ROOT, 'node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
test('in a real page: queued on the Synth screen it engages; a hand-over keeps the queue, and keeps looping the queued row', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 200000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1600, height: 1000, storage: { 'thunderplus-platform-v1': 'desktop' } });
  const J = async e => JSON.parse(await app(B.page, `JSON.stringify(${e})`));
  const on = async () => { for (let i = 0; i < 80 && !(await J(`!!(tp.on && tp.mode === 'song')`)); i++) await B.page.waitForTimeout(250); await B.page.waitForTimeout(400); };   // (a slow CI machine can take seconds to start: the queue needs the song playing)
  const rows = () => J(`(() => { const e = tp.q.filter(e => e.t <= ctx.currentTime).pop(), P = view === 'tracker' ? tp.pos : e && e.pos; return P ? P.filter(q => q && q.phrase >= 0).map(q => q.row) : []; })()`);
  try {
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), H.read('sounds/ELECTRO.thunder')); await B.page.waitForTimeout(500);
    await app(B.page, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, 1)`);
    const [a, b] = await J(`(() => { const r = []; for (let y = 0; y < 256 && r.length < 2; y++) if (S.song[y].some(v => v >= 0)) r.push(y); return r; })()`);
    for (const core of [false, true]){
      await B.page.evaluate(c => window.__seqTest.coreOn(c), core);
      // 1. queued, then off to the Synth screen
      await app(B.page, `tStop(true), loopPat = false, go('song'), cs.song.y = ${b}, tStart('song', {row:${a}}), 1`); await on();
      await app(B.page, `toggleLoopPat(), setView('synth'), 1`); assert.equal(await J(`view !== 'tracker' && loopQ`), true);
      let hit = false; for (let i = 0; i < 120 && !hit; i++){ await B.page.waitForTimeout(250); hit = await J(`!loopQ`); }
      assert.ok(hit, 'engaged off screen, core ' + core); await B.page.waitForTimeout(5000); assert.ok((await rows()).every(y => y === b), 'stays on row ' + b);
      await app(B.page, `tStop(true), setView('tracker'), go('song'), 1`); await B.page.waitForTimeout(300);
      // 2. a hand-over while still queued (what seqHandover and coreFail pass)
      await app(B.page, `loopPat = false, cs.song.y = ${b}, tStart('song', {row:${a}}), 1`); await on();
      await app(B.page, `toggleLoopPat(), (() => { const lc = loopCarry(), P = tp.pos ? posNow() : tp.q[tp.q.length - 1].pos, ref = P.findIndex(p => p && p.row >= 0); tStart('song', Object.assign({row:P[ref].row, rz:{ref, row:P[ref].row, step:P[ref].step, pos:P}, rzT:null, page:true}, lc)); })(), setView('synth'), 1`);
      assert.deepEqual(await J(`[loopQ, loopQY, tp.loopV]`), [true, b, ''], 'still queued for row ' + b);
      hit = false; for (let i = 0; i < 120 && !hit; i++){ await B.page.waitForTimeout(250); hit = await J(`!loopQ`); }
      assert.ok(hit); await B.page.waitForTimeout(5000); assert.ok((await rows()).every(y => y === b), 'loops row ' + b);
      await app(B.page, `toggleLoopPat(), tStop(true), setView('tracker'), go('song'), 1`); await B.page.waitForTimeout(300);
    }
    const errs = B.errors.filter(e => !/MIDI|requestMIDIAccess|AudioContext was not allowed|favicon|Failed to load resource/i.test(e)); assert.deepEqual(errs, []);
  } finally { await B.close(); }
});
