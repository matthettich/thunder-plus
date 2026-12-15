// RENDER SEED (build 824; owner, 14 Dec). A render's random choices (HUMAN TIME / VEL, chance CHA, the old stream's RND / NTH / DIR / S&H...) come from one seed:
// the same song and seed give the same events and so the same file, another seed another one; no seed (live play): Math.random as before; a song's own SED wins.
// makeSeq from core/seq-core.js (generated from index.html: tests/core.test.js checks that). The page's side (dialog, wiring) is checked in the source.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx);
const I = n => { const i = vm.runInContext(`FXC.indexOf('${n}')`, ctx); assert.ok(i >= 0, n); return i; };
const LEN = 16;
function song(master){   // one track, 16 notes with CHA 80 on every row, an instrument with HUMAN TIME and VEL
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: LEN, plen: [], tune: new Array(12).fill(0), insts: [{ hut: 40, huv: 60 }], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  for (let b = 0; b < 2; b++){ const ph = Array.from({ length: LEN }, () => new Array(RW).fill(-1));
    for (let y = 0; y < LEN; y++){ ph[y][0] = 48 + (y % 5); ph[y][FX0] = I('CHA'); ph[y][FX0 + 1] = 128; }
    if (master != null && b === 1){ /* the SED goes in a master-column phrase below */ }
    S.phrases[b] = ph; S.plen[b] = LEN; S.chains[b] = [[b, 0]]; S.song[b][0] = b; }
  if (master != null){ const ph = Array.from({ length: LEN }, () => new Array(RW).fill(-1)); ph[0][FX0] = I('SED'); ph[0][FX0 + 1] = master;
    S.phrases[2] = ph; S.plen[2] = LEN; S.chains[2] = [[2, 0]]; S.song[0][MT] = 2; }
  return S;
}
function play(S, o){
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', Object.assign({ row: 0, sim: true, once: true }, o)), evs = [];
  for (let i = 0; i < 4000 && sq.alive(); i++) evs.push(...sq.step().evs);
  return JSON.stringify(evs.filter(e => e.type === 'note'));
}

test('a render seed: the same song and seed give the same notes (chance + HUMAN TIME / VEL); another seed gives others', () => {
  const S = song(), a = play(S, { seed: 123456 }), b = play(S, { seed: 123456 }), c = play(S, { seed: 654321 });
  assert.ok(a.length > 200, 'the song plays notes');
  assert.equal(a, b, 'same seed, same events');
  assert.notEqual(a, c, 'another seed, other events');
  assert.equal(play(S, { seed: 0 }), play(S, { seed: 0 }), 'seed 0 is a seed too');
});
test('without a seed (live play) the notes still differ from play to play', () => {
  const S = song();
  assert.notEqual(play(S, {}), play(S, {}));
  assert.notEqual(play(S, { live: true, once: false, sim: false }), play(S, { live: true, once: false, sim: false }));
});
test('the song’s own SED still wins: HUMAN repeats under the render seed too, and SED 07 gives the same notes whatever the render seed', () => {
  const S = song(7);
  assert.equal(play(S, { seed: 1 }), play(S, { seed: 2 }), 'SED in force: the render seed does not move the old stream');
});
test('source guards: the dialog, the render and the live path', () => {
  const html = H.read('index.html');
  assert.match(html, /id="rsIn"[^>]*max="4294967295"/, 'a SEED number field 0..4294967295');
  assert.match(html, /id="rsNew"/); assert.match(html, /id="rsLast"/);
  assert.match(html, /thunderplus-render-seed-v1/, 'the last seed is kept in localStorage');
  assert.match(html, /if \(open\) rsNew\(\);/, 'a fresh seed each time the menu opens');
  assert.match(html, /makeSeq\(S, 'song', \{row:S\.renderFrom, once:true, seed\}\)/, 'Render song / stems seed the sequencer');
  assert.match(html, /chaseEvs\(S\.renderFrom \| 0, seq\.time, seed\)/, 'and the CHASE pre-run');
  assert.match(html, /rseed:live \? null : rsActive/, 'the waves worklet of a render gets the seed, a live one none');
  assert.match(html, /toast\('Rendered with seed ' \+ seed\)/);
  // live play: makeSeq(S, mode, Object.assign({}, o, {live:true, freeBt})) and chaseFx get no seed
  assert.ok(!/makeSeq\(S, mode, Object\.assign\(\{\}, o, \{live:true, freeBt[^)]*seed/.test(html), 'live makeSeq is unseeded');
  assert.match(html, /function chaseFx\(row, at\)\{ for \(const e of chaseEvs\(row, at\)\)/, 'live chase is unseeded');
  const core = H.read('core/seq-core.js');
  assert.match(core, /const rbase = o && o\.seed != null/); assert.match(core, /seeded = fx\.SED \? \{s:fx\.SED \* 2654435761 >>> 0\} : rbase;/);
  const wv = H.read('waves/waves-worklet.js');
  assert.match(wv, /globalThis\.__wlRseed == null \? Math\.random\(\)/, 'the waves VCO: Math.random without a render seed');
  assert.match(wv, /globalThis\.__wlRseed = o\.rseed == null \? null/);
});
test('in a real page: a fresh seed each time Settings opens, ↻ draws another, Repeat last puts the previous render’s back', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false }, async () => {
  process.env.PLAYWRIGHT = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => require('fs').existsSync(f));
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1200, height: 900 });
  try {
    const r = JSON.parse(await app(B.page, `(gsetToggle(true, 'set'), JSON.stringify((() => { const a = rsGet(); gsetToggle(false); gsetToggle(true, 'set'); const b = rsGet(); $('rsNew').click(); const c = rsGet();
      rsLastPut(777); $('rsLast').click(); const d = rsGet(); $('rsIn').value = '99999999999'; $('rsIn').dispatchEvent(new Event('change')); return {a, b, c, d, e: rsGet(), shown: $('rsIn').value}; })()))`));
    assert.notEqual(r.a, r.b, 'a fresh seed when the menu opens'); assert.notEqual(r.b, r.c, '↻ draws another'); assert.equal(r.d, 777, 'Repeat last');
    assert.equal(r.e, 4294967295, 'clamped to 4294967295'); assert.equal(r.shown, '4294967295');
  } finally { await B.close(); }
});
