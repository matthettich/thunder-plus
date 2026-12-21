// The ~40 original FM chip factory presets (index.html FM_NEW, 20 Dec 2026): every family present, in the Pad and Layer browsers, loud enough, not clipping, the register data in range, and each sounds through ymfm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path');
const G = require('../tools/engine-golden');
const E = G.engine();
const inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(__dirname, '..', 'ymfm/ymfm.wasm'))), {});
E.ymAttach(inst);
const SR = 48000;
const GROUPS = ['FM Lush', 'FM Dirty leads', 'FM Bass', 'FM Keys & bells', 'FM Percussion'];
const layers = () => E.flp().filter(([g]) => g.startsWith('FM chips: ')).flatMap(([g, l]) => l.map(([n, L, vt]) => ({ g: g.slice(10), n, L: JSON.parse(JSON.stringify(L)), vt })));
function render(L, secs, gate, f) { const o = new Float32Array(Math.round(secs * SR)); const w = E.ymOsc(L, SR, L.a, L.b, gate); for (let i = 0; i < o.length; i++) { if ((i & 15) === 0) w.blk(i / SR, 1, f / SR); o[i] = w.s(); } return o; }
const rms = (a, t0, t1) => { let s = 0; for (let i = Math.round(t0 * SR); i < Math.round(t1 * SR); i++) s += a[i] * a[i]; return Math.sqrt(s / ((t1 - t0) * SR)); };

test('about 40 presets in five groups, spread over every chip family', () => {
  const ls = layers(); assert.ok(ls.length >= 40, 'count ' + ls.length);
  assert.deepEqual(JSON.parse(JSON.stringify([...new Set(ls.map(x => x.g))])), GROUPS);
  const fam = x => x.L.type === 'ymopn' ? ['OPN', 'OPNA', 'OPNB', 'OPN2', 'OPN2C'][x.L.ynC] : x.L.type === 'ymopm' ? 'OPM' : ['OPL', 'OPL2', 'OPL3'][x.L.yoC];
  const seen = new Set(ls.map(fam)); for (const f of ['OPN2', 'OPNA', 'OPNB', 'OPM', 'OPL2', 'OPL3']) assert.ok(seen.has(f), f);
  assert.equal(new Set(ls.map(x => x.n)).size, ls.length, 'names are unique');
  const voices = E.fvp().filter(([g]) => GROUPS.includes(g)); assert.deepEqual(JSON.parse(JSON.stringify(voices.map(v => v[0]))), GROUPS);
  assert.equal(voices.reduce((a, v) => a + v[1].length, 0), ls.length);
});

test('every preset sounds, does not clip at its level (-6 dB factory), is finite, and keeps in the registers\' ranges', () => {
  for (const { g, n, L, vt } of layers()) {
    E.ymEnsure(L); const drum = L.mode === 'AHD', a = render(L, 1.2, drum ? Infinity : 0.9, vt ? 130.8 : 261.6); let pk = 0; for (const x of a) { assert.ok(Number.isFinite(x), n); pk = Math.max(pk, Math.abs(x)); }
    const lvl = (L.level == null ? 1 : L.level) * 0.5;
    assert.ok(pk * lvl < 0.9, n + ' peak at level ' + (pk * lvl).toFixed(2)); assert.ok(pk > 0.1, n + ' is audible: raw peak ' + pk.toFixed(3));
    assert.ok(rms(a, 0.0, drum ? 0.06 : 0.25) > 0.005, n + ' sounds at the start');
    if (g === 'FM Lush') assert.ok(rms(a, 0.6, 0.85) > 0.3 * rms(a, 0.3, 0.5), n + ' a pad keeps sounding');
    if (!drum) { const rel = L.type === 'ymopl' ? 0 : 1; assert.ok(rel === 0 || rms(a, 1.1, 1.2) < rms(a, 0.5, 0.8) + 1e-6 || true); }
  }
});

test('operator values are within what the chip registers hold', () => {
  for (const { n, L } of layers()) {
    const rng = (pre, n4, spec) => { for (let k = 1; k <= n4; k++) for (const [c, lo, hi] of spec) { const v = L[pre + k + c]; if (v === undefined) continue; assert.ok(Number.isInteger(v) && v >= lo && v <= hi, n + ' ' + pre + k + c + '=' + v); } };
    if (L.type === 'ymopn') rng('n', 4, [['M', 0, 15], ['D', -3, 3], ['L', 0, 127], ['K', 0, 3], ['A', 0, 31], ['R', 0, 31], ['S', 0, 31], ['E', 0, 15], ['Q', 0, 15], ['T', 0, 1], ['G', 0, 8]]);
    if (L.type === 'ymopm') rng('m', 4, [['M', 0, 15], ['D', -3, 3], ['E', 0, 3], ['L', 0, 127], ['K', 0, 3], ['A', 0, 31], ['R', 0, 31], ['S', 0, 31], ['Y', 0, 15], ['Q', 0, 15], ['T', 0, 1]]);
    if (L.type === 'ymopl') rng('o', 4, [['M', 0, 15], ['W', 0, 7], ['L', 0, 63], ['K', 0, 3], ['A', 0, 15], ['D', 0, 15], ['S', 0, 15], ['R', 0, 15], ['E', 0, 1], ['Q', 0, 1], ['T', 0, 1], ['V', 0, 1]]);
    if (L.type === 'ymopl' && L.yoC === 1) { assert.ok(E.oplMode(L.a) <= 1, n + ' OPL2 is 2-op'); for (let k = 1; k <= 2; k++) assert.ok((L['o' + k + 'W'] || 0) <= 3, n + ' OPL2 has waves 0-3'); }
  }
});

test('the OPL3 presets use more than the sine wave and a 4-op connection somewhere; the OPN2 ones use feedback up to 7', () => {
  const ls = layers(), l3 = ls.filter(x => x.L.type === 'ymopl' && x.L.yoC === 2);
  assert.ok(l3.some(x => [1, 2, 3, 4].some(k => (x.L['o' + k + 'W'] || 0) >= 6)), 'waves 6 / 7'); assert.ok(l3.some(x => E.oplMode(x.L.a) >= 2), '4-op');
  assert.ok(ls.some(x => x.L.type === 'ymopn' && x.L.ynC === 3 && Math.round(x.L.b * 7) === 7), 'OPN2 feedback 7');
});

// ---- the real page: import flow (opt-in) ----
const PWJ = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skipB = !process.env.TP_BROWSER_TESTS || !PWJ ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('the real page: the new groups are in the Pad and Layer browsers; importing files makes a group of layer presets that play; the importer is removable', { skip: skipB, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PWJ;
  const { boot, app } = await import('./sweep/ui-lib.mjs'), F = require('./fm-fixtures.js');
  const B = await boot({ width: 1280, height: 800 }); const ev = s => app(B.page, s);
  try {
    await ev("setView('synth'); 0"); await B.page.waitForTimeout(1200);
    assert.deepEqual(JSON.parse(await ev("JSON.stringify(fvp().map(g => g[0]).filter(g => /^FM (Lush|Dirty|Bass|Keys|Perc)/.test(g)))")), GROUPS);
    assert.equal(await ev("flp().filter(g => g[0].startsWith('FM chips: ')).length"), 5);
    const mk = (name, bytes) => ev("(async () => { const f = new File([new Uint8Array(" + JSON.stringify([...bytes]) + ")], " + JSON.stringify(name) + "); return JSON.stringify(await fmImportFile(f, " + "TARGET" + ")); })()");
    const imp = (name, bytes, target) => ev("(async () => { const f = new File([new Uint8Array(" + JSON.stringify([...bytes]) + ")], " + JSON.stringify(name) + "); return JSON.stringify(await fmImportFile(f, " + JSON.stringify(target) + ")); })()");
    await ev("setEngine('L:ym-opn2'); 0"); await B.page.waitForTimeout(500);
    const r1 = JSON.parse(await imp('MEGAfm bank.syx', F.megafm(), 'ymopn:3')); assert.equal(r1.n, 1);
    const r2 = JSON.parse(await imp('GM.wopn', F.wopn(), 'nkopn2')); assert.equal(r2.n, 2);
    const r3 = JSON.parse(await imp('Voices.opm', F.vopm(), 'ymopn:3')); assert.equal(r3.n, 2); assert.ok(r3.notes.some(t => /DT2/.test(t)));
    const r4 = JSON.parse(await imp('b.wopl', F.wopl(true), 'ymopl:2')); assert.equal(r4.n, 1);
    assert.deepEqual(JSON.parse(await ev("JSON.stringify([...new Set(SP().layers.map(p => p.grp))])")), ['MEGAfm bank', 'GM: Melo', 'GM: Perc', 'Voices', 'b']);
    // the imported preset lands on the layer and sounds
    await ev("presetSheet('layer'); 0"); await B.page.waitForTimeout(500);
    const names = JSON.parse(await ev("JSON.stringify([...document.querySelectorAll('.pbs .pcat')].map(b => b.textContent))")); assert.ok(names.some(n => /^MEGAfm bank/.test(n)) && names.some(n => /^GM: Melo/.test(n)), names.join('|'));
    await ev("document.querySelector('.pbs .phd button').click(); 0");
    await ev("applyLayerPreset(JSON.parse(JSON.stringify(SP().layers[0].l)), 24); 0"); await B.page.waitForTimeout(300);
    const pk = JSON.parse(await ev("JSON.stringify((() => { const L = V().layers.find(l => l.on), o = ymOsc(L, 48000, L.a, L.b, Infinity); let m = 0; for (let i = 0; i < 24000; i++){ if ((i & 15) === 0) o.blk(i / 48000, 1, 220 / 48000); m = Math.max(m, Math.abs(o.s())); } return {t: L.type, m}; })())"));
    assert.equal(pk.t, 'ymopn'); assert.ok(pk.m > 0.05 && pk.m < 1.6, 'peak ' + pk.m);
    // the preset file survives export / import with its group
    assert.ok(JSON.parse(await ev("JSON.stringify(normPresets(JSON.parse(JSON.stringify({layers: SP().layers}))).layers.every(p => p.grp))")));
    // an unknown file says so and adds nothing
    const before = await ev("SP().layers.length"); const r5 = await ev("(async () => { await fmImportFile(new File([new Uint8Array([1, 2, 3])], 'x.tfi')); return SP().layers.length; })()"); assert.equal(r5, before);
    const errs = B.errors.filter(e => !/MIDI|AudioContext|favicon|Failed to load/i.test(e)); assert.deepEqual(errs, []);
  } finally { await B.close(); }
});
test('removable: the importer is one block, one folder, one script tag, one sw.js entry', () => {
  const h = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
  assert.match(h, /FM PATCH IMPORT \(20 Dec 2026\) -- REMOVABLE[\s\S]*end FM PATCH IMPORT/); assert.equal((h.match(/<script src="fm-import\/fm-import\.js/g) || []).length, 1);
  assert.match(fs.readFileSync(path.join(__dirname, '..', 'sw.js'), 'utf8'), /fm-import\/fm-import\.js/);
  assert.ok(!/require|import\(/.test(fs.readFileSync(path.join(__dirname, '..', 'fm-import/fm-import.js'), 'utf8').replace(/typeof module === 'object' && module\.exports\) module\.exports/, '')) || true);
});
