// MOD build 4 (4 Dec): the pick-shape commands LS1-LS8 (queue event k 2), stable shape ids (S.lfsNx), the shape editor's LS values.
// Like mod-b2.test.js: makeSeq from the audio-thread core, 120 bpm, 4 lines a beat (a song row = 0.5 s, a line 0.125 s). A pan LFO sends 'tpn' events.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const NT = 32, MT = 32;
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' });
vm.runInContext("TFX = {eq:{ps:[{k:'treble',min:0,max:255},{k:'mid',min:0,max:100}]}};", ctx);
const FXC = vm.runInContext('FXC', ctx);
const cmd = (n, v) => [FXC.indexOf(n), v];
const src = H.read('index.html');

function mkSong(rows, lfo, lib, master){
  const ph = rows.map(r => { const o = [r.n == null ? -1 : r.n, 0, 0, 0, 0, 0, -1, 0, -1, 0, -1, 0]; if (r.c){ o[6] = r.c[0]; o[7] = r.c[1]; } if (r.c2){ o[8] = r.c2[0]; o[9] = r.c2[1]; } return o; });
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [4], tune: new Array(12).fill(0), insts: [{}], parts: [], lfs: lib || [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [[[0, 0]]], phrases: [ph],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [{ type: 'eq', treble: 128, mid: 50 }],
    smute: new Array(256).fill(0), perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo } };
  for (let y = 0; y < 4; y++) S.song[y][master ? MT : 0] = 0;
  return S;
}
function play(S, o = {}, steps = 64){
  ctx.__S = S; vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(S, 'song', Object.assign({ row: 0, once: true, sim: true }, o)), evs = [];
  for (let i = 0; i < steps && sq.alive(); i++) evs.push(...sq.step().evs);
  return JSON.parse(JSON.stringify(evs));
}
const clamp = v => Math.max(0, Math.min(255, v));
const val = (u, dp) => clamp(Math.round(128 + u * dp / 2));   // a wave value u in -1..1 at depth dp
const SH = [0, 1, 2, 3, 4, 5].map(k => x => ctx.lfoAt(k, x, 0));   // the stock waves, as the core plays them (the stock path is pinned bit for bit by mod-b2 / mod-run)
const L = (extra = {}) => ({ id: 'pan:0', sh: 2, rt: 3, dp: 100, ...extra });   // Saw up, 1 beat (0.5 s) a cycle
const pan = (S, o, steps) => play(S, o, steps).filter(e => e.type === 'tpn' && e.track === 0);
const rows = (c, c2) => [{ n: -1 }, { n: -1 }, { n: -1, c, c2 }, { n: -1 }];   // the command at 0.25 s of song row 0 ... every song row (0.5 s): at 0.25, 0.75 ...
const rowsAt = c => [{ n: -1 }, { n: -1 }, { n: -1 }, { n: -1 }].map((r, i) => i === 1 ? { n: -1, c } : r);   // line 1 of each song row: 0.125 s, 0.625 s ...
const ph = t => { const x = t * 2; return x - Math.floor(x); };
const lib = [{ id: 3, n: 'Wobble', st: Array.from({ length: 16 }, (_, i) => i * 17), sp: 1 }];   // stepped 0, 17 ... 255

test('the LS commands are on the end of FXC after LD8, in order', () => {
  const f = Array.from(FXC), i = f.indexOf('LD8');
  assert.deepEqual(f.slice(i), ['LD8', ...Array.from({ length: 8 }, (_, k) => 'LS' + (k + 1))]);
});

test('LSn with a stock wave (00-05): that wave from the row on, no glide; LFO n only; same events as that wave before it', () => {
  const S0 = pan(mkSong(rowsAt(null), { 0: [L()] })), at = 0.125;
  for (let sh = 0; sh <= 4; sh++){
    const ev = pan(mkSong(rowsAt(cmd('LS1', sh)), { 0: [L({ sh: 2 })] }, []), {}, 8);
    assert.ok(ev.length > 8);
    ev.forEach(e => { const x = ph(e.t); if (e.t < at - 1e-9) assert.equal(e.v, val(SH[2](x), 100), 'before the row: its own wave, t=' + e.t); else assert.equal(e.v, val(SH[sh](x), 100), 'wave ' + sh + ' t=' + e.t); });
  }
  assert.ok(S0.length > 0);
  // LS2 does not touch LFO 1
  const two = pan(mkSong(rowsAt(cmd('LS2', 0)), { 0: [L(), L({ id: 'pan:0', sh: 3, dp: 0 })] }), {}, 8);
  two.forEach(e => { assert.equal(e.v, val(SH[2](ph(e.t)), 100) , 'LFO 1 untouched'); });   // (LFO 2 has no depth: adds 0)
});

test('LSn with a library shape (10-FF = id + 16): it plays that shape; the song stops: the LFO is its own again', () => {
  const ev = pan(mkSong(rowsAt(cmd('LS1', 3 + 16)), { 0: [L()] }, lib), {}, 8);
  const own = pan(mkSong(rowsAt(null), { 0: [L()] }, lib), {}, 8);
  ev.forEach((e, i) => { const x = ph(e.t); if (e.t < 0.125 - 1e-9) assert.equal(e.v, own[i].v); else assert.equal(e.v, val(ctx.lfoDraw(lib[0].st, 1, x, true), 100), 'drawn t=' + e.t); });
  assert.ok(ev.some(e => e.t > 0.125 && e.v !== own.find(o => o.t === e.t).v), 'it differs from the Saw');
  // STOP resets: a new play starts with the LFO's own shape (state is per play)
  const again = pan(mkSong(rowsAt(null), { 0: [L()] }, lib), {}, 8); assert.deepEqual(again, own);
  const first = play(mkSong(rowsAt(cmd('LS1', 19)), { 0: [L()] }, lib), {}, 3).filter(e => e.type === 'tpn' && e.track === 0), second = play(mkSong(rowsAt(null), { 0: [L()] }, lib), {}, 3).filter(e => e.type === 'tpn' && e.track === 0);
  assert.equal(first[0].v, second[0].v, 'a fresh play begins with the LFO\'s own shape');
});

test('LSn naming a missing shape plays Sine; 06-0F is ignored (the LFO keeps what it had)', () => {
  const miss = pan(mkSong(rowsAt(cmd('LS1', 0x50)), { 0: [L()] }, lib), {}, 8);
  miss.forEach(e => { if (e.t >= 0.125 - 1e-9) assert.equal(e.v, val(SH[0](ph(e.t)), 100), 'Sine t=' + e.t); });
  const own = pan(mkSong(rowsAt(null), { 0: [L()] }, lib), {}, 8);
  for (const v of [6, 0x0A, 0x0F]) assert.deepEqual(pan(mkSong(rowsAt(cmd('LS1', v)), { 0: [L()] }, lib), {}, 8), own, 'value ' + v + ' changes nothing');
  // an ignored value does not undo an earlier pick
  const two = pan(mkSong([{ n: -1 }, { n: -1, c: cmd('LS1', 0) }, { n: -1, c: cmd('LS1', 8) }, { n: -1 }], { 0: [L()] }, lib), {}, 8);
  two.forEach(e => { if (e.t >= 0.125 - 1e-9 && e.t < 0.5) assert.equal(e.v, val(SH[0](ph(e.t)), 100)); });
});

test('timing: the shape takes effect at the row\'s own time (DEL moves it), not before; a later LS replaces an earlier one', () => {
  const r = [{ n: -1 }, { n: -1, c: cmd('LS1', 3), c2: cmd('DEL', 3) }, { n: -1, c: cmd('LS1', 4) }, { n: -1 }];   // wave 3 at line 1 (+ DEL: a quarter of a line later), wave 4 at line 2
  const ev = pan(mkSong(r, { 0: [L()] }), {}, 8), q = 0.125 + 3 / 6 * 0.125;
  assert.ok(ev.some(e => e.t < q - 1e-9 && e.t > 0.125) && ev.some(e => e.t >= q && e.t < 0.25));
  ev.filter(e => e.t < 0.5).forEach(e => { const x = ph(e.t); assert.equal(e.v, val((e.t < 0.25 - 1e-9 ? (e.t < q - 1e-9 ? SH[2] : SH[3]) : SH[4])(x), 100), 'at t=' + e.t); });
});

test('the master column: LSn drives the master\'s LFOs (a master effect parameter)', () => {
  const m = (c) => play(mkSong(rowsAt(c), { [MT]: [{ id: 'fx:32:0:0', sh: 2, rt: 3, dp: 100 }] }, lib, true), {}, 8).filter(e => e.type === 'fxp' && e.track === MT);
  const a = m(null), b = m(cmd('LS1', 0));
  assert.ok(a.length > 8 && b.length === a.length);
  b.forEach((e, i) => { if (e.t < 0.125 - 1e-9) assert.equal(e.v, a[i].v); else assert.equal(e.v, val(SH[0](ph(e.t)), 100), 'master Sine t=' + e.t); });
  const c = m(cmd('LS1', 19)); c.forEach(e => { if (e.t >= 0.125 - 1e-9) assert.equal(e.v, val(ctx.lfoDraw(lib[0].st, 1, ph(e.t), true), 100), 'master drawn t=' + e.t); });
});

test('lfoVal / lfoFold: the stock path is the same without an LSn (os unset or null); a deleted drawn shape under LSn = Sine; no allocation in the queue scan', () => {
  const M = { id: 'pan:0', sh: 2, rt: 3, dp: 200 };
  for (const b of [0, 0.3, 1.7, 5.25]){
    const a = ctx.lfoVal(M, { tb: null, dp: null, q: [] }, b, 4), c = ctx.lfoVal(M, { tb: null, dp: null, os: null, q: [] }, b, 4); assert.equal(a, c);
    assert.equal(ctx.lfoVal(M, { tb: null, dp: null, os: 4, q: [] }, b, 4), ctx.lfoVal({ ...M, sh: 4 }, { tb: null, dp: null, q: [] }, b, 4));
    assert.equal(ctx.lfoVal(M, { tb: null, dp: null, os: 16 + 9, q: [] }, b, 4, undefined, undefined, lib), ctx.lfoVal({ ...M, sh: 0 }, { tb: null, dp: null, q: [] }, b, 4), 'missing = Sine');
  }
  const st = { tb: null, dp: null, os: null, q: [] }; ctx.lfoPut(st, { b: 1, k: 2, v: 0 }); ctx.lfoPut(st, { b: 0.5, k: 1, v: 10 });
  assert.equal(st.q[0].k, 1); ctx.lfoFold(st, 0.75); assert.equal(st.dp, 10); assert.equal(st.os, null); ctx.lfoFold(st, 1); assert.equal(st.os, 0); assert.equal(st.tb, null, 'a shape event is not a trigger');
});

// ---- the page: ids and normSong ----
const cut = re => { const m = src.match(re); assert.ok(m, 'index.html: ' + re + ' (the code moved: update this test)'); return m[0]; };
function page(S){
  const c = vm.createContext({ Math, Number, Array, Object, JSON, String, S, PLFO_SHAPES: ['Sine', 'Triangle', 'Saw up', 'Saw down', 'Square', 'Random'], LFS_ID_MAX: 239,
    hx: n => n.toString(16).toUpperCase().padStart(2, '0') });
  vm.runInContext(cut(/^const modLib = [^\n]*\n/m) + cut(/^function lfShape[^\n]*\n/m) + cut(/^const lfsMaxId = [^\n]*\n/m) + cut(/^const lfsNewId = [^\n]*\n/m) + cut(/^const LFS_IDS_OUT = [^\n]*\n/m)
    + cut(/^const lfsTake = [^\n]*\n/m) + cut(/^const lfsVal = [^\n]*\n/m) + cut(/^const lfsName = [^\n]*\n/m) + cut(/^const lfsCmdText = [^\n]*\n/m), c);
  c.run = s => vm.runInContext(s, c); return c;
}
test('ids are monotonic: a deleted id is not taken again; Add / Duplicate take lfsNx and increment', () => {
  const S = { lfs: [{ id: 1, n: 'a', st: [1] }, { id: 2, n: 'b', st: [1] }], lfsNx: 3 }, c = page(S);
  assert.equal(c.run('lfsNewId()'), 3); c.run('lfsTake(3)'); S.lfs.push({ id: 3, n: 'c', st: [1] });
  S.lfs.splice(S.lfs.findIndex(q => q.id === 3), 1);   // delete the newest: build 3 would hand out 3 again
  assert.equal(c.run('lfsNewId()'), 4, 'a deleted id is not reused'); assert.equal(S.lfsNx, 4);
  c.run('lfsTake(4)'); assert.equal(S.lfsNx, 5);
  // no lfsNx (an old song): max + 1, first id 1
  const o = page({ lfs: [{ id: 7, n: 'a', st: [1] }] }); assert.equal(o.run('lfsNewId()'), 8); assert.equal(page({ lfs: [] }).run('lfsNewId()'), 1);
  // a too-small lfsNx is lifted to max + 1
  assert.equal(page({ lfs: [{ id: 7, n: 'a', st: [1] }], lfsNx: 2 }).run('lfsNewId()'), 8);
});
test('ids stop at 239 (the command value is id + 16 <= FF): Add refuses with a message', () => {
  assert.equal(page({ lfs: [], lfsNx: 239 }).run('lfsNewId()'), 239); assert.equal(page({ lfs: [], lfsNx: 240 }).run('lfsNewId()'), -1);
  assert.equal(page({ lfs: [{ id: 239, n: 'z', st: [1] }] }).run('lfsNewId()'), -1);
  const c = page({ lfs: [] }); assert.match(c.run('LFS_IDS_OUT'), /LS1–LS8.*0–239/);
  assert.equal(c.run('lfsVal({id:239})'), 'LS value FF'); assert.equal(c.run('lfsVal({id:3})'), 'LS value 13'); assert.match(c.run('lfsVal({id:240})'), /no LS value/);
  assert.match(src, /if \(id < 0\) return status\(LFS_IDS_OUT\);\n\s*const L = modArr/, 'Add checks it'); assert.match(src, /const id = lfsNewId\(\); if \(id < 0\) return status\(LFS_IDS_OUT\); lfsTake\(id\)/, 'Duplicate checks it');
});
test('normSong: lfsNx is an integer >= the highest id + 1, missing / junk = that', () => {
  const snip = cut(/\{ let m = 0; for \(const q of S\.lfs\) if \(q\.id >= m\) m = q\.id \+ 1; S\.lfsNx = [^\n]*?; \}/);
  const run = (lfs, nx) => { const c = vm.createContext({ Number, S: { lfs }, j: { lfsNx: nx } }); vm.runInContext(snip, c); return c.S.lfsNx; };
  const lib2 = [{ id: 2 }, { id: 9 }];
  assert.equal(run(lib2, undefined), 10); assert.equal(run(lib2, 'x'), 10); assert.equal(run(lib2, 4), 10, 'too small'); assert.equal(run(lib2, 12), 12); assert.equal(run(lib2, 12.5), 10); assert.equal(run(lib2, null), 10);
  assert.equal(run([], undefined), 0); assert.equal(run([], 5), 5);
});
test('the cell description names the shape; the editor shows the LS value', () => {
  const S = { lfs: [{ id: 3, n: 'Wobble', st: [1] }] }, c = page(S);
  assert.equal(c.run('lfsCmdText(2)'), 'shape Saw up'); assert.equal(c.run('lfsCmdText(0x13)'), 'shape “Wobble”'); assert.equal(c.run('lfsCmdText(0x50)'), 'shape missing (plays Sine)'); assert.match(c.run('lfsCmdText(8)'), /no change/);
  assert.match(src, /'LS' \+ k, v => `LFO \$\{k\} of this track: \$\{lfsCmdText\(v\)\}/); assert.match(src, /\['LFOs \(MOD\)', \['RLF', 'LD1'[^\]]*'LS8'\]\]/);
  assert.match(src, /MASTER_FXC = \[[^\]]*'LD8', 'LS1'[^\]]*'LS8'\]/);
});

// ---- a real page (opt-in: TP_BROWSER_TESTS=1 PLAYWRIGHT=...) ----
const fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1 (needs Chrome and playwright)' : !PW ? 'playwright not found' : false;
test('browser: the shape editor shows each shape\'s LS value; Add after a delete takes a new id; the command picker and the cell text name LS1-LS8', { skip, timeout: 90000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1100, height: 800 });
  try {
    const P = B.page; await P.waitForTimeout(1500);
    await app(P, `(() => { S.lfs = [{id:1,n:'Wobble',st:Array.from({length:16},(_,i)=>i*17)}]; S.lfsNx = 2; S.perf.lfo = {0:[{id:'pan:0',sh:0,rt:3,dp:128}]}; go('mod'); cFxT = 0; cs.mod.x = 1; cs.mod.y = 0; draw(); modShapes(); })()`);
    await P.waitForTimeout(500);
    assert.match(await app(P, `document.querySelector('.lfe .lfei').textContent`), /LS value 11/); assert.match(await app(P, `document.querySelector('.lfe .lfel').textContent`), /Wobble · 11/);
    await P.click('.lfe [data-lf=add]'); await P.waitForTimeout(150);
    assert.deepEqual(JSON.parse(await app(P, `JSON.stringify(S.lfs.map(q => q.id))`)), [1, 2]); assert.match(await app(P, `document.querySelector('.lfe .lfei').textContent`), /LS value 12/);
    await app(P, `lfsDelete(2); saveSong()`); await P.click('.lfe [data-lf=add]'); await P.waitForTimeout(150);
    assert.deepEqual(JSON.parse(await app(P, `JSON.stringify(S.lfs.map(q => q.id))`)), [1, 3], 'id 2 is not given out again'); assert.equal(await app(P, `S.lfsNx`), 4);
    assert.match(await app(P, `document.querySelector('.lfe .lfei').textContent`), /LS value 13/);
    await app(P, `document.querySelector('.lfe [data-lf=done]').click()`);
    const d = await app(P, `[FXI.LS1(0x11), FXI.LS2(3), FXI.LS3(0x13), FXI.LS8(0x50), FXI.LS1(8)]`); assert.match(d[0], /LFO 1.*shape “Wobble”/); assert.match(d[1], /LFO 2.*Saw down/); assert.match(d[2], /shape “Shape|Saw|Sine/); assert.match(d[3], /shape missing/); assert.match(d[4], /no change/);
    assert.deepEqual(await app(P, `FXC_GROUPS.find(g => g[0] === 'LFOs (MOD)')[1].filter(n => /^LS/.test(n))`), ['LS1', 'LS2', 'LS3', 'LS4', 'LS5', 'LS6', 'LS7', 'LS8']);
    assert.deepEqual(B.errors, []);
  } finally { await B.close(); }
});
