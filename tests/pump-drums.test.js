// Pump drums (core/pump-drums.js): the pump repo's synthesised drum kits as engines. The golden hashes below are renders
// that matched the C source (drums.h, compiled with gcc) bit for bit when the port was made (922 renders: every kit and
// drum, the hit-to-hit variation, random knob settings, basses and accents). A change to the maths changes them.
// The real-page test is opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), crypto = require('crypto');
const ROOT = path.resolve(__dirname, '..'), SR = 48000, src = require('./helpers').read('index.html');
require(path.join(ROOT, 'core/pump-drums.js'));
const C = globalThis.PumpDrumCore;
const linear = (a, from, to) => { const n = Math.max(1, Math.round(a.length * to / from)), o = new Float32Array(n); for (let i = 0; i < n; i++){ const p = i * from / to, j = p | 0; o[i] = (a[j] || 0) + ((j + 1 < a.length ? a[j + 1] : 0) - (a[j] || 0)) * (p - j); } return o; };
const hash = list => { const h = crypto.createHash('sha256'); for (const o of list) for (const a of [o.l, o.r]) if (a) h.update(Buffer.from(a.buffer, a.byteOffset, a.byteLength)); return h.digest('hex').slice(0, 16); };
const FULL = 176400;

test('golden: each kit (four drums, as written and hit 7 accented) is the firmware\u2019s sound, bit for bit', () => {
  const got = C.kitNames.map((_, k) => hash([0, 1, 2, 3].flatMap(n => [C.drumRaw({kit:k, drum:n}, FULL), C.drumRaw({kit:k, drum:n, hit:2, seed:7}, FULL)])));
  assert.deepEqual(got, ['8f0192f893c45d21','d6d3f05b5baf0a27','70b14e89a7ac8bd7','a9546b8ceb53a3cc','e3047729074bddb3','d4d1713db9e64af1','58376a7c76aed981','679f9aa5d6c0ebe1','42b4bdc943b7c75d','d8783a6d1fc0d31c','67fe069f1085858d','ea471a2b205846c5','8e2728aa7f8fe22a','ff730acd26c57e71','9b1fb346090dc6d6','1ed73b393d17a46e']);
});
test('golden: the knobs, and the bass', () => {
  assert.equal(hash([0, 1, 2, 3].flatMap(n => [C.drumRaw({kit:n * 5, drum:n, kTune:30, kDecay:-40, kTone:25, kLevel:40, kSweep:60, kFall:-30, kFm:55, kRatio:-45, kMix:35, kCut:-25, kRes:70, kType:-60, kDrive:45, kCrush:50, kBurst:40, kPan:-55, seed:3}, FULL),
    C.drumRaw({kit:n + 2, drum:n, kSweep:-70, kFm:-50, kMix:-80, kBurst:-60, kPan:100}, FULL)])), 'c389dd993360a56c');
  assert.equal(hash([17, 36, 67].map(p => C.bassRaw({pitch:p}, FULL, 120)).concat(C.bassRaw({pitch:36, hit:2, drv:90, hold:16, punch:100, fall:80, decay:40, lev:20}, FULL, 174))), 'ba5b6a76f7db3186');
});
test('presets: 64 single sounds by drum type, the basses, 16 kits of four; unique names', () => {
  const sets = C.sets(), names = sets.flatMap(s => s[1].map(e => e[0]));
  assert.deepEqual(sets.slice(0, 5).map(s => [s[0], s[1].length]), [['Pump drums · kicks', 16], ['Pump drums · snares', 16], ['Pump drums · hats', 16], ['Pump drums · percussion', 16], ['Pump drums · bass', 6]]);
  assert.deepEqual(sets.slice(5).map(s => s[0]), C.kitNames.map(k => 'Pump kit · ' + k));
  for (const [, l] of sets.slice(5)) assert.deepEqual(l.map(e => e[2].drum), [0, 1, 2, 3]);
  assert.equal(new Set(names).size, names.length); assert.ok(names.every(n => n.length <= 24));
  for (const [k, u] of Object.entries(C.xui())){
    assert.equal(new Set(u.pre.map(p => p[0])).size, u.pre.length, k);
    assert.deepEqual(u.secs.flatMap(s => s[1]).sort(), Object.keys(u.rows).sort(), k + ': every control is on the card once');
    for (const key of Object.keys(u.rows)) assert.ok(!['tune', 'drive', 'level', 'kd', 'oct'].includes(key), key + ' is a name the pad or the card uses');
  }
  assert.equal(C.xui().pmdrum.pre.length, 65);
});
test('every preset renders non-silent, finite, within full scale, a sane length, no DC, the same every time', () => {
  for (const [g, list] of C.sets()) for (const [n, kind, o] of list){
    const P = Object.assign({level:C.presetLevel(kind, o)}, o), y = C.render(kind, P, SR, 0, {len:C.len(kind)}, 120, linear);
    let pk = 0, sum = 0;
    for (const a of [y, y.r]) if (a) for (const v of a){ assert.ok(Number.isFinite(v), n); pk = Math.max(pk, Math.abs(v)); }
    for (const v of y) sum += v;
    assert.ok(pk > 0.1 && pk <= 1, `${g} / ${n}: peak ${pk.toFixed(3)}`);
    assert.ok(y.length / SR > 0.005 && y.length / SR <= 4.05, `${g} / ${n}: ${(y.length / SR).toFixed(3)} s`);
    assert.ok(Math.abs(sum / y.length) < 0.05, `${g} / ${n}: DC`);
    assert.deepEqual(C.render(kind, P, SR, 0, {len:C.len(kind)}, 120, linear), y, n + ' renders the same twice');
  }
});
test('variation, pan, the pad’s Tune, extremes of the knobs', () => {
  const r = P => C.drumRaw(P, FULL);
  assert.notDeepEqual(r({kit:13, drum:3, seed:1}).l, r({kit:13, drum:3, seed:2}).l);
  assert.equal(r({kit:0, drum:0}).r, null, 'a drum in the middle is mono'); assert.ok(r({kit:0, drum:2}).r, 'a panned one is stereo');
  assert.notDeepEqual(r({tune:5}).l, r({}).l);
  const keys = Object.keys(C.xui().pmdrum.rows).filter(k => k[0] === 'k' && k !== 'kit');
  for (const v of [-100, 100]) for (let k = 0; k < 16; k += 3) for (let n = 0; n < 4; n++){
    const o = C.raw('pmdrum', Object.assign({kit:k, drum:n, hit:2, seed:5}, Object.fromEntries(keys.map(x => [x, v]))), 2, null, 120);
    assert.ok([...o.l].every(x => Number.isFinite(x) && Math.abs(x) <= 1), `kit ${k} drum ${n} at ${v}`);
  }
  assert.ok(C.synced({engine:'pmbass', pmbass:{hold:2}})); assert.ok(!C.synced({engine:'pmbass', pmbass:{hold:0}})); assert.ok(!C.synced({engine:'pmdrum', pmdrum:{}}));
});
test('page wiring: loaded by page and Worker, listed in the picker, presets, card and offline cache', () => {
  const sw = fs.readFileSync(path.join(ROOT, 'sw.js'), 'utf8'), v = /core\/pump-drums\.js\?v=(\d+)/;
  assert.equal(src.match(v)[1], sw.match(v)[1]);
  for (const s of ["PumpDrumCore.xeng(resample)", "PumpDrumCore.xui()", "pumpDrumGroups()", "['Pump drums', Object.keys(PumpDrumCore.engines)", "importScripts(${JSON.stringify(new URL(PDRUM_JS", '!(isPmV(v) && !PW.pm)', 'PumpDrumCore.synced(v)']) assert.ok(src.includes(s), s);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: pick the engine, load a kit, play a pad, save and reopen the song; an unknown engine does no harm', { skip, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  for (const [name, width, height, mobile] of [['desktop', 1400, 900, false], ['folded', 476, 1010, true]]){
    const B = await m.boot({ width, height, mobile, dpr: mobile ? 2 : 1, storage: { 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1', ...(mobile ? { 'thunderplus-platform-v1': 'mobile' } : {}) } });
    const p = B.page, A = s => m.app(p, s);
    try {
      await A(`setView('synth'); 0`); await p.waitForTimeout(800);
      await A(`setEngine('pmdrum'); 0`); await p.waitForTimeout(600);
      assert.equal(await A(`V().engine`), 'pmdrum');
      assert.equal(await A(`$('xTtl').textContent`), 'Pump drums');
      // a kit from the pad Presets list, on four pads
      await A(`(() => { const [, l] = factoryVoicePresets().find(g => g[0] === 'Pump kit · SPLINTER'); l.forEach(([n, make], i) => { kit.voices[i] = make(); changed(i); }); refreshAll(); })(); 0`);
      await p.waitForTimeout(1500);
      for (let i = 0; i < 4; i++){
        const got = await A(`(() => { ensureLive(${i}); const c = slotAt(cache, ${i}); let pk = 0; if (c && c.data) for (const x of c.data) pk = Math.max(pk, Math.abs(x)); return [kit.voices[${i}].engine, pk]; })()`);
        assert.equal(got[0], 'pmdrum'); assert.ok(got[1] > 0.1 && got[1] <= 1, name + ' pad ' + i + ': peak ' + got[1]);
      }
      // the Worker renders it (no fallback to the page), the same samples as the page
      assert.equal(await A(`PW.pm && rwCan(kit.voices[2])`), true);
      assert.equal(await p.evaluate(() => window.__seqTest.ev(`renderAsync(kit.voices[2], 48000).then(r => { const a = renderVoice(kit.voices[2], 48000); return a.length === r.data.length && a.every((x, i) => x === r.data[i]) && !!r.data2; })`)), true);
      await A(`trigger(0); 0`).catch(() => {});
      // the song file: every pad comes back with its engine and knobs
      assert.equal(await A(`(() => { kit.voices[0].pmdrum.kTune = 33; const j = JSON.parse(JSON.stringify(kitToJSON())), k = kitFromJSON(j); return JSON.stringify([0, 1, 2, 3].map(i => [k.voices[i].engine, k.voices[i].pmdrum])) === JSON.stringify([0, 1, 2, 3].map(i => [kit.voices[i].engine, kit.voices[i].pmdrum])); })()`), true);
      await A(`saveKit(); 0`); await p.waitForTimeout(1500); p.removeAllListeners('dialog'); p.on('dialog', d => d.accept().catch(() => {})); await p.reload(); await p.waitForTimeout(2500); await m.dismissTour(p);
      assert.deepEqual(await A(`[0, 1, 2, 3].map(i => kit.voices[i].engine + ':' + kit.voices[i].pmdrum.drum)`), ['pmdrum:0', 'pmdrum:1', 'pmdrum:2', 'pmdrum:3']);
      assert.equal(await A(`kit.voices[0].pmdrum.kTune`), 33);
      // what a build without this engine sees: an engine it doesn't know plays the pad's layers
      assert.ok(await A(`(() => { const v = voiceFromJSON(Object.assign(voiceToJSON(kit.voices[0]), {engine:'not-yet-made'})); kit.voices[0] = v; changed(0); refreshAll(); return renderVoice(v, 48000).length; })()`) > 1);
      if (process.env.TP_SHOTS){
        await A(`kit.voices[0] = factoryVoicePresets().find(g => g[0] === 'Pump kit · FAULT')[1][0][1](); cur = 0; changed(0); setView('synth'); refreshAll(); 0`); await p.waitForTimeout(800);
        await p.evaluate(() => document.querySelector('#xWrap').scrollIntoView()); await p.waitForTimeout(300);
        await p.screenshot({ path: path.join(process.env.TP_SHOTS, 'pump-drums-' + name + '.png') });
      }
      assert.deepEqual(m.takeErrors(B.errors), [], name);
    } finally { await B.close(); }
  }
});
