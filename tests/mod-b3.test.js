// MOD build 3 (4 Dec): drawn LFO shapes. S.lfs = the song's shape library [{id, n, st, sp?}], an LFO's `ls` names one, lfoDraw / lfShape / lfoVal evaluate it (audio-thread code, in core/seq-core.js),
// normSong / normPerf validate both, deleting a used shape sends its LFOs back to Sine. The page functions are cut out of index.html; the sequencer runs in the audio-thread core, like mod-b2.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, 'index.html: could not find ' + what + ' (the code moved: update this test)'); return m[0]; };

function page(){
  const blk = cut(/^var PERF_SCENES = [^\n]*PLFO_SHAPES = [^\n]*\n/m, 'the PERFORM sizes')
    + cut(/\/\* ===== PERFORM \(owner, 1 Nov[\s\S]*?\n(?=function makeSeq\(S, mode, o\)\{)/, 'the PERFORM block')
    + cut(/^const modLib = [^\n]*\n/m, 'modLib') + cut(/^function lfsResample[^\n]*\n/m, 'lfsResample') + cut(/^function lfsEach[^\n]*\n/m, 'lfsEach') + cut(/^const lfsUsers = [^\n]*\n/m, 'lfsUsers')
    + cut(/^function lfsDelete[^\n]*\n/m, 'lfsDelete') + cut(/^const lfsGone = [^\n]*\n/m, 'lfsGone');
  const c = vm.createContext({ Math, JSON, Object, Array, Map, Set, String, Number, isNaN, NT: 4, MT: 4,
    clamp: (v, a, b) => Math.min(b, Math.max(a, v)), int: (v, d) => Number.isFinite(+v) && v !== null && v !== '' ? Math.round(+v) : d,
    d2: n => String(n).padStart(2, '0'), hx: n => n.toString(16).toUpperCase().padStart(2, '0'), TFX: {}, isPumpT: () => false, ctx: null, rt: null });
  vm.runInContext(blk, c); c.S = { perf: c.freshPerf(), lfs: [] }; return c;
}
const J = o => JSON.parse(JSON.stringify(o));
const near = (a, b, m) => assert.ok(Math.abs(a - b) < 1e-12, (m || '') + ' ' + a + ' vs ' + b);
const v2 = v => v / 127.5 - 1;

test('lfoDraw: stepped holds each point from its step; value 0..255 maps to -1..+1', () => {
  const c = page(), st = [0, 255, 51, 153];   // 4 points
  near(c.lfoDraw(st, 1, 0, true), -1); near(c.lfoDraw(st, 1, 0.24, true), -1); near(c.lfoDraw(st, 1, 0.25, true), 1); near(c.lfoDraw(st, 1, 0.5, true), v2(51)); near(c.lfoDraw(st, 1, 0.99, true), v2(153));
  near(c.lfoDraw(st, 1, 1, true), v2(153), 'ph = 1 clamps to the last step'); near(c.lfoDraw(st, 1, 1, false), v2(153));
});
test('lfoDraw: smooth glides to the next point; a loop wraps the last to the first, a one-shot holds its last value', () => {
  const c = page(), st = [0, 255, 51, 153];
  near(c.lfoDraw(st, undefined, 0, true), -1); near(c.lfoDraw(st, undefined, 0.125, true), v2(127.5)); near(c.lfoDraw(st, undefined, 0.25, true), 1); near(c.lfoDraw(st, undefined, 0.375, true), v2(153));
  near(c.lfoDraw(st, undefined, 0.875, true), v2((153 + 0) / 2), 'loop: the last point glides to the first');
  near(c.lfoDraw(st, undefined, 0.875, false), v2(153), 'one-shot: no next point after the last, it holds');
  near(c.lfoDraw(st, undefined, 1, true), -1, 'a loop at ph = 1 is its first point again');
  near(c.lfoDraw(st, undefined, 1, false), v2(153), 'one-shot at ph = 1 holds the last value');
  near(c.lfoDraw(st, undefined, 0.3125, false), v2(255 + (51 - 255) * 0.25));
});
test('lfoVal: a drawn shape is used when one is passed; no allocation, depth and one-shot hold as the stock waves', () => {
  const c = page(), sh = { id: 1, n: 'x', st: Array.from({ length: 16 }, (_, i) => i * 17), sp: 1 };   // 0, 17 ... 255
  const M = { id: 'pan:0', sh: 2, ls: 1, rt: 3, dp: 200 }, S0 = { tb: 0, dp: null, q: [] };
  for (const b of [0, 0.1, 0.5, 0.99, 1, 1.5, 7.3]){ const ph = b - Math.floor(b); near(c.lfoVal(M, S0, b, 4, undefined, sh), c.lfoDraw(sh.st, 1, ph, true) * 200 / 2, 'loop b=' + b); }
  const O = Object.assign({}, M, { md: 1 }); near(c.lfoVal(O, S0, 5, 4, undefined, sh), v2(255) * 100, 'one-shot holds the last point'); near(c.lfoVal(O, S0, 0.5, 4, undefined, sh), v2(sh.st[8]) * 100);
  const sm = Object.assign({}, sh, { sp: undefined }); near(c.lfoVal(M, S0, 0.5, 4, undefined, sm), c.lfoDraw(sm.st, undefined, 0.5, true) * 100);
});
test('lfoVal: ls naming no shape plays Sine; the stock path is unchanged bit for bit (with or without the new argument)', () => {
  const c = page(), S0 = { tb: 0, dp: null, q: [] };
  for (const b of [0, 0.01, 0.3, 0.77, 1, 2.5, 33.3]){
    const sine = c.lfoVal({ id: 'pan:0', sh: 0, rt: 3, dp: 255 }, S0, b, 4);
    assert.equal(c.lfoVal({ id: 'pan:0', sh: 2, ls: 9, rt: 3, dp: 255 }, S0, b, 4, undefined, null), sine, 'missing shape = Sine, b=' + b);
    assert.equal(c.lfoVal({ id: 'pan:0', sh: 5, ls: 9, rt: 3, dp: 255 }, S0, b, 4), sine, 'even with a stale Random sh');
    for (let sh = 0; sh < 6; sh++){ const M = { id: 'pan:0', sh, rt: 3, dp: 177 }, x = b / 1, cyc = Math.floor(x);
      assert.equal(c.lfoVal(M, S0, b, 4), c.lfoAt(sh, x - cyc, cyc) * 177 / 2, 'stock ' + sh); assert.equal(c.lfoVal(M, S0, b, 4, undefined, null), c.lfoVal(M, S0, b, 4)); }
  }
  assert.equal(c.lfShape([{ id: 3, st: [1] }], 3).id, 3); assert.equal(c.lfShape([{ id: 3, st: [1] }], 4), null); assert.equal(c.lfShape(null, 1), null); assert.equal(c.lfShape([{ id: 3, st: [] }], 3), null);
});

test('normLfs: missing -> [], junk dropped, values clamped, short padded to 16, long cut to 64, ids deduped, names cut, at most 64', () => {
  const c = page(), n = x => J(c.normLfs(x));
  assert.deepEqual(n(undefined), []); assert.deepEqual(n('x'), []); assert.deepEqual(n({}), []);
  const out = n([null, 5, 'a', { id: 1 }, { id: 'x', st: [1] }, { id: -2, st: [1] }, { id: 1.5, st: [1] }, { id: 2, st: 'nope' },
    { id: 3, n: '  A very long shape name here  ', st: [300, -5, 'q', null, 7.6], sp: 1 }, { id: 3, n: 'dup', st: [1] }, { id: 4, st: new Array(100).fill(9), sp: 0 }, { id: 5, n: '', st: new Array(16).fill(1) }]);
  assert.deepEqual(out.map(q => q.id), [3, 4, 5]);
  assert.equal(out[0].n.length, 16); assert.equal(out[0].n, 'A very long shap'); assert.equal(out[0].st.length, 16); assert.deepEqual(out[0].st.slice(0, 6), [255, 0, 128, 128, 8, 128]); assert.equal(out[0].sp, 1);
  assert.equal(out[1].st.length, 64); assert.equal('sp' in out[1], false, 'sp is only kept as 1'); assert.equal(out[1].n, 'Shape 4'); assert.equal(out[2].n, 'Shape 5');
  assert.equal(n(Array.from({ length: 80 }, (_, i) => ({ id: i, st: [1] }))).length, 64);
  const again = n(out); assert.deepEqual(again, out, 'normalising twice changes nothing');
  assert.match(src, /S\.lfs = normLfs\(j\.lfs\)/, 'normSong calls it'); assert.match(src, /perf:freshPerf\(\), lfs:\[\]/, 'a fresh song has an empty library');
});
test('normPerf: ls kept only as a whole number >= 0, sh stays', () => {
  const c = page(), L = ls => J(c.normPerf({ lfo: { 0: [{ id: 'pan:0', sh: 3, rt: 3, dp: 100, ls }] } }).lfo[0][0]);
  assert.equal(L(7).ls, 7); assert.equal(L(7).sh, 3); assert.equal(L(0).ls, 0);
  for (const bad of [undefined, null, -1, 1.5, '3', 'x', true, [], {}, NaN]) assert.equal('ls' in L(bad), false, 'junk ls ' + String(bad));
});
test('deleting a used shape sends its LFOs back to Sine (no ls, sh 0) and counts them; the others are left alone', () => {
  const c = page(); c.S.lfs = [{ id: 1, n: 'a', st: [1] }, { id: 2, n: 'b', st: [1] }];
  c.S.perf.lfo = { 0: [{ id: 'pan:0', sh: 2, ls: 1, rt: 3, dp: 9 }, { id: 'vol:0', sh: 4, ls: 2, rt: 3, dp: 9 }], 3: [{ id: 'pan:3', sh: 3, ls: 1, rt: 3, dp: 9 }, { id: 'vol:3', sh: 1, rt: 3, dp: 9 }] };
  assert.equal(vm.runInContext('lfsUsers(1)', c), 2);
  const n = c.lfsDelete(1); assert.equal(n, 2);
  assert.deepEqual(J(c.S.lfs.map(q => q.id)), [2]);
  assert.deepEqual(J(c.S.perf.lfo[0][0]), { id: 'pan:0', sh: 0, rt: 3, dp: 9 }); assert.equal(c.S.perf.lfo[0][1].ls, 2); assert.equal(c.S.perf.lfo[3][0].sh, 0); assert.equal(c.S.perf.lfo[3][1].sh, 1);
  assert.equal(vm.runInContext('lfsGone', c)(2), '2 LFOs went back to Sine'); assert.equal(vm.runInContext('lfsGone', c)(1), '1 LFO went back to Sine'); assert.equal(vm.runInContext('lfsGone', c)(0), '');
  assert.equal(c.lfsDelete(99), 0);
});
test('lfsResample: 16 -> 32 -> 16 keeps a stepped shape; smooth interpolates', () => {
  const c = page(), a = Array.from({ length: 16 }, (_, i) => i * 16);
  const up = vm.runInContext('lfsResample', c)(a, 32, true); assert.equal(up.length, 32); assert.deepEqual(J(vm.runInContext('lfsResample', c)(up, 16, true)), a);
  const sm = vm.runInContext('lfsResample', c)([0, 200], 4, false); assert.deepEqual(J(sm), [0, 100, 200, 100]);
});

// ---- the audio-thread sequencer ----
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' });
vm.runInContext("TFX = {eq:{ps:[{k:'treble',min:0,max:255},{k:'mid',min:0,max:100}]}};", ctx);
const NT = 32;
function mkSong(lfo, lfs){
  const ph = [0, 1, 2, 3].map(y => [y % 2 ? -1 : 48, 0, 0, 0, 0, 0, -1, 0, -1, 0, -1, 0]);
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [4], tune: new Array(12).fill(0), insts: [{}], parts: [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [[[0, 0]]], phrases: [ph],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [{ type: 'eq', treble: 128, mid: 50 }],
    smute: new Array(256).fill(0), perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo }, lfs };
  for (let y = 0; y < 4; y++) S.song[y][0] = 0; return S;
}
function run(S, steps = 64, between){
  ctx.__S = S; vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(S, 'song', { row: 0, once: true, sim: true }), evs = [];
  for (let i = 0; i < steps && sq.alive(); i++){ if (between) between(i, S); evs.push(...sq.step().evs); }
  return J(evs).filter(e => e.type === 'tpn' && e.track === 0);
}
const clamp = v => Math.max(0, Math.min(255, v));
const LD = { id: 'pan:0', sh: 0, rt: 3, dp: 200 };   // 1 beat (0.5 s) a cycle
test('sequencer: a drawn shape (smooth, stepped) is what the audio thread plays; one-shot holds the last value', () => {
  const st = Array.from({ length: 16 }, (_, i) => (i * 37) % 256);
  for (const sp of [undefined, 1]){
    const lib = [{ id: 5, n: 'd', st, ...(sp ? { sp } : {}) }];
    const a = run(mkSong({ 0: [{ ...LD, ls: 5 }] }, lib)); assert.ok(a.length > 20);
    a.forEach(e => { const x = e.t * 2, ph = x - Math.floor(x); assert.equal(e.v, clamp(Math.round(128 + ctx.lfoDraw(st, sp, ph, true) * 200 / 2)), 'loop t=' + e.t); });
    const o = run(mkSong({ 0: [{ ...LD, ls: 5, md: 1 }] }, lib));
    o.forEach(e => { const x = Math.min(e.t * 2, 1); assert.equal(e.v, clamp(Math.round(128 + ctx.lfoDraw(st, sp, x, false) * 200 / 2)), 'one-shot t=' + e.t); });
    assert.ok(o.filter(e => e.t > 0.6).every(e => e.v === clamp(Math.round(128 + v2(st[15]) * 100))), 'held the last value');
  }
});
test('sequencer: missing shape plays Sine; a song with no drawn shapes is unchanged (stock waves, S.lfs absent or empty)', () => {
  const sine = run(mkSong({ 0: [{ ...LD }] }, []));
  assert.deepEqual(run(mkSong({ 0: [{ ...LD, sh: 2, ls: 9 }] }, [{ id: 1, n: 'x', st: new Array(16).fill(0) }])), sine, 'ls 9 does not exist: Sine');
  assert.deepEqual(run(mkSong({ 0: [{ ...LD, sh: 2, ls: 9 }] }, undefined)), sine, 'no library at all: Sine');
  assert.deepEqual(run(mkSong({ 0: [{ ...LD }] }, undefined)), sine, 'S.lfs absent = today');
  const saw = run(mkSong({ 0: [{ ...LD, sh: 2 }] }, [{ id: 1, n: 'x', st: new Array(16).fill(0) }]));
  saw.forEach(e => { const x = e.t * 2; assert.equal(e.v, clamp(Math.round(128 + ((x - Math.floor(x)) * 2 - 1) * 100))); });
});
test('sequencer: an edit of the library while playing is heard at the next step (no new PLAY)', () => {
  const lib = [{ id: 5, n: 'd', st: new Array(16).fill(255), sp: 1 }], S = mkSong({ 0: [{ ...LD, ls: 5 }] }, lib);
  const evs = run(S, 64, (i, s) => { if (i === 4) s.lfs[0].st = new Array(16).fill(0); if (i === 10) s.lfs.length = 0; });   // a step is a line (0.125 s): redrawn at 0.5 s, deleted at 1.25 s (Sine)
  const at = t => evs.filter(e => e.t >= t && e.t < t + 0.1).map(e => e.v);
  assert.ok(at(0.2).every(v => v === 228), 'the drawn top'); assert.ok(at(0.7).every(v => v === 28), 'redrawn flat at the bottom');
  const late = evs.filter(e => e.t > 1.4); assert.ok(late.length > 4 && new Set(late.map(e => e.v)).size > 3 && late.every(e => e.v >= 28 && e.v <= 228), 'deleted: Sine again');
});
test('the core is built from index.html (lfoDraw, lfShape, the dr argument)', () => {
  const core = H.read('core/seq-core.js'); for (const s of ['function lfoDraw(st, sp, ph, loop)', 'function lfShape(A, id)', 'function lfoVal(M, st, b, lpb, f, dr, A)', 'lfShape(S.lfs, M.ls)']) assert.ok(core.includes(s), s);
});

// ---- a real page (opt-in: TP_BROWSER_TESTS=1 PLAYWRIGHT=...) ----
const fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1 (needs Chrome and playwright)' : !PW ? 'playwright not found' : false;
async function openMod(B, nLfo){
  const { app } = await import('./sweep/ui-lib.mjs');
  await B.page.waitForTimeout(1500);   // the start-up song has loaded
  await app(B.page, `(() => { S.lfs = [{id:1,n:'Wobble',st:Array.from({length:16},(_,i)=>i*17)}]; const a = []; for (let i = 0; i < ${nLfo}; i++) a.push({id:'pan:0',sh:i%6,rt:3,dp:128+i, ...(i===1?{ls:1}:{}), ...(i===2?{ls:99}:{})}); S.perf.lfo = {0:a}; go('mod'); cFxT = 0; cs.mod.x = 1; cs.mod.y = 0; draw(); })()`);
  await B.page.waitForTimeout(400); return app;
}
test('browser: folded 380 x 800: 8 rows fit with drawn / missing shapes, the SHAPE heading opens the editor, it fits, a drag draws and is ONE undo step', { skip, timeout: 90000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 380, height: 800, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } });
  try {
    const app = await openMod(B, 8), P = B.page;
    const g = await app(P, `(() => { const l = [...grid.querySelectorAll(':scope > .ln')]; return {sw:grid.scrollWidth, cw:grid.clientWidth, n:l.length, bot:l[8].getBoundingClientRect().bottom, txt:l.map(x => x.textContent).join('|')}; })()`);
    assert.ok(g.n >= 9 && g.bot < 800 && g.sw <= g.cw + 1, '8 rows fit: ' + JSON.stringify(g)); assert.match(g.txt, /Wobble/); assert.match(g.txt, /MISSING/);
    const st = await app(P, `modShLong(S.perf.lfo[0][2])`); assert.match(st, /shape missing/);
    const hb = await (await P.$('.mshb')).boundingBox(); await P.touchscreen.tap(hb.x + 5, hb.y + 5); await P.waitForTimeout(300);
    const box = await app(P, `(() => { const b = document.querySelector('.lfe .askbox'); if (!b) return null; const r = b.getBoundingClientRect(); return {l:r.left, r:r.right, t:r.top, b:r.bottom, over:b.scrollWidth > b.clientWidth + 1}; })()`);
    assert.ok(box && box.l >= 0 && box.r <= 380 && box.t >= 0 && box.b <= 800 && !box.over, 'the editor fits the folded screen ' + JSON.stringify(box));
    const u0 = await app(P, `undo.past.length`), cv = await (await P.$('.lfe canvas')).boundingBox();
    await P.mouse.move(cv.x + 5, cv.y + cv.height * .2); await P.mouse.down(); await P.mouse.move(cv.x + cv.width * .5, cv.y + cv.height * .9, { steps: 6 }); await P.mouse.move(cv.x + cv.width - 3, cv.y + 10, { steps: 6 }); await P.mouse.up(); await P.waitForTimeout(300);
    const st2 = J(await app(P, `S.lfs[0].st`)); assert.equal(st2.length, 16); assert.ok(st2[0] > 190 && st2[15] > 220 && Math.min(...st2) < 40, 'the drag drew across the bars: ' + st2);
    assert.equal(await app(P, `undo.past.length`), u0 + 1, 'one undo step for the drag');
    assert.deepEqual(B.errors, []);
  } finally { await B.close(); }
});
test('browser: desktop: Shift+Enter opens the editor; Add, Use, keys (Shift fine, Ctrl big), steps resample, STEPPED, Duplicate, Undo, Rename, Delete sends the LFOs back to Sine and says so', { skip, timeout: 90000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1200, height: 900 });
  try {
    const P = B.page; await P.waitForTimeout(1500); const { app } = await import('./sweep/ui-lib.mjs');
    await app(P, `(() => { S.lfs = []; S.perf.lfo = {0:[{id:'pan:0',sh:2,rt:3,dp:128},{id:'vol:0',sh:4,rt:3,dp:128}]}; go('mod'); cFxT = 0; cs.mod.x = 1; cs.mod.y = 0; draw(); })()`); await P.waitForTimeout(300);
    await P.keyboard.press('Shift+Enter'); await P.waitForTimeout(500);   // (the sheet ignores clicks for 0.35 s: the tap that opened it)
    assert.equal(await app(P, `!!document.querySelector('.lfe')`), true);
    await P.click('.lfe [data-lf=add]'); const a = J(await app(P, `S.lfs`)); assert.equal(a.length, 1); assert.equal(a[0].st.length, 16); assert.equal(a[0].st[0], 128 - 128 + 0, 'a copy of Saw up: starts at the bottom');
    await P.click('.lfe [data-lf=use]'); assert.equal(await app(P, `S.perf.lfo[0][0].ls`), a[0].id); assert.equal(await app(P, `S.perf.lfo[0][0].sh`), 2, 'sh stays');
    for (const k of ['ArrowRight', 'ArrowUp', 'Shift+ArrowUp', 'Control+ArrowUp', 'ArrowLeft', 'ArrowDown']) await P.keyboard.press(k);
    // ArrowRight (step 2), Up +4, Shift+Up +1, Ctrl+Up +32, then Left (step 1) and Down -4 (clamped at 0)
    assert.deepEqual(J(await app(P, `S.lfs[0].st.slice(0, 3)`)), [0, a[0].st[1] + 4 + 1 + 32, a[0].st[2]]);
    await P.click('.lfe [data-lf=s32]'); assert.equal(await app(P, `S.lfs[0].st.length`), 32);
    await P.click('.lfe [data-lf=sp]'); assert.equal(await app(P, `S.lfs[0].sp`), 1); await P.click('.lfe [data-lf=sm]'); assert.equal(await app(P, `S.lfs[0].sp`), undefined);
    await P.click('.lfe [data-lf=dup]'); assert.equal(await app(P, `S.lfs.length`), 2);
    await P.keyboard.press('Control+z'); await P.waitForTimeout(100); assert.equal(await app(P, `S.lfs.length`), 1, 'the app\'s Undo works inside the editor');
    await P.keyboard.press('Control+Shift+z'); await P.waitForTimeout(100); assert.equal(await app(P, `S.lfs.length`), 2);
    await P.click('.lfe [data-lf=ren]'); await P.waitForTimeout(200); await P.keyboard.type('Zig'); await P.keyboard.press('Enter'); await P.waitForTimeout(200);
    assert.ok((J(await app(P, `S.lfs.map(q => q.n)`))).includes('Zig'));
    await P.click('.lfe .lfel button:first-child'); await P.click('.lfe [data-lf=del]'); await P.waitForTimeout(200);
    assert.match(await app(P, `document.querySelector('.ask:not(.lfe) .askmsg').textContent`), /1 LFO uses it/);
    await P.click('.ask:not(.lfe) .ok'); await P.waitForTimeout(200);
    assert.deepEqual(J(await app(P, `S.perf.lfo[0][0]`)), { id: 'pan:0', sh: 0, rt: 3, dp: 128 }); assert.match(await app(P, `document.getElementById('toast').textContent`), /1 LFO went back to Sine/);
    await P.keyboard.press('Escape'); await P.waitForTimeout(200); assert.equal(await app(P, `!document.querySelector('.lfe')`), true);
    assert.deepEqual(B.errors, []);
  } finally { await B.close(); }
});
