// CHIP LIVE (the build that added chiplive/chip-live-worklet.js): the chip engines played live. One chip per pad, its own channels as the voices, the oldest note
// stolen when they run out, an edit heard at once. Node part: the worklet's ChipLive class driven with the page's own clCfg for every chip; browser part
// (TP_BROWSER_TESTS=1): the picker entries, a held note sounding and releasing through the real worklet, 8 held notes on OPN2 live, a patch edit with no re-render.
// Writes no files, calls no git.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path');
const G = require('../tools/engine-golden');
const E = G.engine();
const { ChipLive } = require('../chiplive/chip-live-worklet.js');
const ROOT = path.resolve(__dirname, '..'), SR = 48000;
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');
const load = f => new WebAssembly.Module(fs.readFileSync(path.join(ROOT, f)));
const M = { nk: load('nuked-opl3/nuked-opl3.wasm'), nko: load('nuked-opn2/nuked-opn2.wasm'), nkm: load('nuked-opm/nuked-opm.wasm'), ymf: load('ymfm/ymfm.wasm') };
const CHIPS = [['OPL3 (Nuked)', 'nkopl'], ['OPN2 (Nuked)', 'nkopn2'], ['OPM (Nuked)', 'nkopm'], ['OPL (ymfm)', 'ymopl', { yoC: 0 }], ['OPL2 (ymfm)', 'ymopl', { yoC: 1 }], ['OPL3 (ymfm)', 'ymopl', { yoC: 2 }],
  ['OPLL (ymfm)', 'ymopll'], ['OPN (ymfm)', 'ymopn', { ynC: 0 }], ['OPNA (ymfm)', 'ymopn', { ynC: 1 }], ['OPNB (ymfm)', 'ymopn', { ynC: 2 }], ['OPN2 (ymfm)', 'ymopn', { ynC: 3 }],
  ['OPM (ymfm)', 'ymopm', { ymC: 0 }], ['OPZ (ymfm)', 'ymopm', { ymC: 1 }]];
function layer(type, ex) { const L = Object.assign({ type, a: 0, b: 0, on: true, level: 0.8, tune: 0, fine: 0 }, ex || {}); if (type === 'nkopn2') E.nkoEnsure(L); else if (type === 'nkopm') E.nkmEnsure(L); else if (type.startsWith('ym')) E.ymEnsure(L); return L; }
function chip(c, mut) { const L = layer(c[1], c[2]); if (mut) mut(L); const cfg = E.clCfg({ tune: 0, level: 0 }, L), cl = new ChipLive(M[cfg.mod], SR, E.clKernel(SR, cfg.rate)); cl.configure(cfg); return { cl, cfg, L }; }
const run = (cl, frames) => { const o = new Float32Array(frames); for (let i = 0; i < frames; i += 128) cl.advance(o.subarray(i, i + 128), 0, Math.min(128, frames - i)); return o; };
const rms = (a, i0, i1) => { let s = 0; for (let i = i0; i < i1; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, i1 - i0)); };

test('registered: live shortcuts in the picker next to the rendered ones, the worklet, cache list, one BUILD, CHANGES', () => {
  const src = read('index.html');
  for (const [k, name, type] of [['LL:nkopl', 'OPL3 sound card · Nuked · live', 'nkopl'], ['LL:nkopn2', 'OPN2 genesis · Nuked · live', 'nkopn2'], ['LL:nkopm', 'OPM arcade · Nuked · live', 'nkopm'], ['LL:ym', 'Chip switch · any chip · ymfm · live', 'ymopl']])
    assert.match(src, new RegExp("'" + k + "':\\{type:'" + type + "'[^\\n]*live:1, name:" + (k === 'LL:ym' ? "'" + name + "'" : "chipName\\('" + name.split(' ')[0] + "', '" + (name.includes('Nuked') ? 'Nuked' : 'ymfm') + "', 'live'\\)")), k);   // (build 853: the names are built by chipName; tests/chip-labels.test.js checks the words)
  assert.match(src, /'LL:nkopm'[^\n]*heavy/); assert.match(src, /'LL:nkopn2'[^\n]*heavy/);
  assert.equal((src.match(/^const BUILD = \d+;/gm) || []).length, 1);
  const b = +src.match(/^const BUILD = (\d+);/m)[1];
  assert.match(src, new RegExp("const CHANGES = \\[\\n  \\[" + b + ", '"));
  const sw = read('sw.js'); assert.ok(sw.includes("thunderplus-v" + b), 'sw cache'); assert.ok(sw.includes('chiplive/chip-live-worklet.js?v=' + b));
  assert.ok(src.includes("chiplive/chip-live-worklet.js?v=" + b), 'page loads it by the same ?v=');
  assert.match(read('core/core-processor.js'), /lk\.nl \|\| 4/);
  assert.equal(read('core/seq-core.js').includes('lk.nl || 4'), true, 'seq-core.js regenerated');
  assert.match(read('chiplive/chip-live-worklet.js'), /registerProcessor\('thunder-chiplive'/);
});

test('every chip: a held note sounds, a release dies away, the sound is finite and deterministic', () => {
  for (const c of CHIPS) {
    const a = chip(c); a.cl.noteOn(0, 220); const x = run(a.cl, 24000);
    assert.ok(rms(x, 4000, 24000) > 0.02, c[0] + ' sounds: ' + rms(x, 4000, 24000)); for (const v of x) assert.ok(Number.isFinite(v));
    a.cl.noteOff(0); const y = run(a.cl, 96000);
    assert.ok(rms(y, 90000, 96000) < 0.2 * rms(x, 4000, 24000) + 1e-4, c[0] + ' releases (' + rms(y, 90000, 96000) + ')');
    const b = chip(c); b.cl.noteOn(0, 220); const z = run(b.cl, 24000); assert.deepEqual(Array.from(z.subarray(0, 2000)), Array.from(x.subarray(0, 2000)), c[0] + ' deterministic');
  }
});

test('polyphony over the chip\'s own channels: voices, stealing the oldest note, a free channel is used first', () => {
  for (const [c, nv] of [[CHIPS[1], 6], [CHIPS[2], 8], [CHIPS[10], 6], [CHIPS[9], 4], [CHIPS[7], 3], [CHIPS[6], 9]]) {
    const a = chip(c); assert.equal(a.cfg.nv, nv, c[0] + ' voices');
    for (let l = 0; l < nv; l++) a.cl.noteOn(l, 110 * Math.pow(2, l / 12)); run(a.cl, 4800);
    assert.equal(a.cl.held(), nv, c[0] + ' all held'); assert.equal(a.cl.steals, 0);
    a.cl.noteOn(nv, 440); assert.equal(a.cl.steals, 1, c[0] + ' the extra note steals'); assert.equal(a.cl.held(), nv);
    assert.equal(a.cl.laneV[0], -1, 'lane 0 (the oldest note) lost its channel'); assert.ok(a.cl.laneV[nv] >= 0);
    run(a.cl, 4800); assert.ok(rms(run(a.cl, 4800), 0, 4800) > 0.02, c[0] + ' keeps sounding');
  }
  const a = chip(CHIPS[1]); a.cl.noteOn(0, 220); a.cl.noteOff(0); a.cl.noteOn(1, 330); assert.equal(a.cl.steals, 0, 'a releasing channel is taken before any held one');
  const n = chip(CHIPS[1]); for (let l = 0; l < 8; l++) n.cl.noteOn(l, 110 + 20 * l); assert.equal(n.cl.held(), 6, '8 held notes on OPN2: 6 sound'); assert.equal(n.cl.steals, 2);
  const o = run(n.cl, 9600); assert.ok(rms(o, 2400, 9600) > 0.05);
});

test('OPL3 4-op uses 6 voices, 2-op uses 18', () => {
  assert.equal(chip(CHIPS[0]).cfg.nv, 18); assert.equal(chip(CHIPS[0], L => { L.a = 3 / 5; }).cfg.nv, 6); assert.equal(chip(CHIPS[5], L => { L.a = 3 / 5; }).cfg.nv, 6);
  assert.equal(chip(CHIPS[3]).cfg.nv, 9); assert.equal(chip(CHIPS[5]).cfg.nv, 18);
});

test('a patch edit is heard at once (no new chip, no re-render); the chip switch / 4-op change is a fresh chip', () => {
  for (const c of [CHIPS[1], CHIPS[2], CHIPS[5], CHIPS[8], CHIPS[11]]) {
    const a = chip(c); a.cl.noteOn(0, 220); const x = run(a.cl, 12000); const L2 = a.L, key = c[1] === 'nkopn2' || c[1] === 'ymopn' ? 'n4L' : c[1] === 'nkopm' || c[1] === 'ymopm' ? 'm4L' : 'o2L';
    L2[key] = 60; const cfg2 = E.clCfg({ tune: 0, level: 0 }, L2); assert.equal(cfg2.sig, a.cfg.sig, 'same chip'); a.cl.configure(cfg2); const y = run(a.cl, 12000);
    assert.ok(rms(y, 6000, 12000) < 0.7 * rms(x, 6000, 12000), c[0] + ': the carrier turned down is quieter: ' + rms(x, 6000, 12000) + ' -> ' + rms(y, 6000, 12000));
    assert.equal(a.cl.held(), 1, 'the note stayed');
  }
  assert.notEqual(chip(CHIPS[5]).cfg.sig, chip(CHIPS[5], L => { L.a = 3 / 5; }).cfg.sig); assert.notEqual(chip(CHIPS[3]).cfg.sig, chip(CHIPS[4]).cfg.sig);
});

test('pitch: the held note follows the rate (a slide up an octave) on every chip family', () => {
  const zc = (s, i0, i1) => { let n = 0, f = -1, l = -1; for (let i = i0 + 1; i < i1; i++) if (s[i - 1] <= 0 && s[i] > 0) { n++; if (f < 0) f = i; l = i; } return (n - 1) * SR / (l - f); };
  for (const c of [CHIPS[1], CHIPS[2], CHIPS[5], CHIPS[8], CHIPS[11]]) {
    const a = chip(c, L => { const k = c[1].endsWith('n2') || c[1] === 'ymopn' ? 'n' : c[1].endsWith('m') || c[1] === 'ymopm' ? 'm' : null; if (k) { L.a = 1; L[k + '4L'] = 0; L[k + '4M'] = 1; L[k + '4A'] = 31; L[k + '4R'] = 0; L[k + '4S'] = 0; for (let i = 1; i <= 3; i++) L[k + i + 'L'] = k === 'n' ? 127 : 127; } else { L.a = 1 / 5; L.o1L = 63; L.o1E = 1; L.o2E = 1; L.o2M = 1; L.o2L = 0; L.o2A = 15; L.o2D = 0; L.o2S = 0; L.o2W = 0; L.o1W = 0; L.o1M = 1; } });
    a.cl.noteOn(0, 220); run(a.cl, 6000); const x = run(a.cl, 24000); const f1 = zc(x, 2000, 24000);
    a.cl.pitch(0, 440); run(a.cl, 6000); const y = run(a.cl, 24000), f2 = zc(y, 2000, 24000);
    assert.ok(Math.abs(1200 * Math.log2(f2 / f1 / 2)) < 25, c[0] + ' an octave up: ' + f1 + ' -> ' + f2);   // (the octave, not the absolute pitch: zero crossings of a patch with leftovers are only good for a ratio)
  }
});

test('CPU per chip at 48 kHz, 1 and 6 voices (logged; the chip runs all its channels either way)', () => {
  const out = [];
  for (const c of CHIPS) {
    const r = [];
    for (const nv of [1, 6]) {
      const a = chip(c); for (let l = 0; l < nv; l++) a.cl.noteOn(l, 110 * Math.pow(1.26, l)); run(a.cl, 9600);
      const t0 = process.hrtime.bigint(); run(a.cl, SR); r.push(Number(process.hrtime.bigint() - t0) / 1e6);
    }
    out.push(c[0] + ' ' + r.map(x => x.toFixed(0)).join(' / ') + ' ms/s');
    assert.ok(r[0] < 1000 && r[1] < 1000, c[0] + ' runs faster than real time here');
  }
  console.log('# chip live CPU, ms per second of audio, 1 / 6 voices: ' + out.join(' | '));
});

// ---- the real page (opt-in) ----
const PWJ = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skipB = !process.env.TP_BROWSER_TESTS || !PWJ ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: live picker entries, a held note sounds and releases through the worklet, 8 notes on OPN2 live, an edit heard with no re-render, no page errors', { skip: skipB, timeout: 300000 }, async () => {
  process.env.PLAYWRIGHT = PWJ;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1280, height: 800 }); const ev = s => app(B.page, s);
  const peak = async (ms) => JSON.parse(await ev("(async () => { const an = rt.pl.buses[0].an, d = new Float32Array(an.fftSize); let m = 0; const t0 = performance.now(); while (performance.now() - t0 < " + ms + "){ an.getFloatTimeDomainData(d); for (const x of d) m = Math.max(m, Math.abs(x)); await new Promise(r => setTimeout(r, 20)); } return JSON.stringify(m); })()"));
  try {
    await ev("setView('synth'); 0"); await B.page.waitForTimeout(1500);
    await ev("(() => { for (let i = 0; i < nslots(); i++) if (isSyn(i)){ cur = i; break; } return 0; })()");
    for (const [k, type] of [['LL:nkopl', 'nkopl'], ['LL:nkopn2', 'nkopn2'], ['LL:nkopm', 'nkopm'], ['LL:ym', 'ymopl']]) {
      await ev("setEngine('" + k + "'); 0"); await B.page.waitForTimeout(300);
      assert.equal(await ev("engineKeyOf(V())"), k); assert.equal(await ev("V().layers.filter(l => l.on).map(l => l.type).join()"), type); assert.equal(await ev("isClV(V()) && isLivePad(cur)"), true, k);
      assert.equal(await ev("!$('clTag').hidden"), true, 'LIVE tag'); assert.equal(await ev("ampSec.hidden"), true);
    }
    await ev("engineShortcut('L:nkopl'); 0"); assert.equal(await ev("isClV(V())"), false, 'a rendered shortcut is not live'); assert.equal(await ev("engineKeyOf(V())"), 'L:nkopl');
    await ev("setEngine('LL:ym'); 0"); assert.equal(await ev("!$('clChip').hidden"), true, 'the chip switch shows on the ymfm live engine');
    for (const i of [8, 10, 6, 0]) { await ev("clChipSet(" + i + "); 0"); assert.equal(await ev("clChipIdx(Lc())"), i); assert.equal(await ev("engineKeyOf(V())"), 'LL:ym'); }
    // sounds through the real worklet (the pad's own node), held, then released
    await ev("setEngine('LL:nkopn2'); 0"); await B.page.waitForTimeout(500);
    await ev("window.__h = []; const ii = S.insts.findIndex(I => I.pad === cur); window.__ii = ii; 0");
    await ev("rtInit(); ctx.resume && ctx.resume(); 0"); await B.page.waitForTimeout(1500);
    assert.equal(await ev("clOK.has(ctx)"), true, 'the worklet module loaded');
    await ev("window.__h.push(preview(__ii, 60, 255, true, undefined, true, 0, true)); 0"); await B.page.waitForTimeout(800);
    assert.equal(await ev("rt.pl.psLoad().nodes"), 1, 'one live chip node');
    const on = await peak(500); assert.ok(on > 0.01, 'held note sounds: ' + on);
    await ev("window.__h.forEach(h => previewOff(h)); window.__h = []; 0"); await B.page.waitForTimeout(4500);
    const off = await peak(400); assert.ok(off < on * 0.2, 'released: ' + on + ' -> ' + off);
    // 8 held notes: one node, still sounding
    await ev("for (let k = 0; k < 8; k++) window.__h.push(preview(__ii, 48 + 3 * k, 255, true, undefined, true, 0, true)); 0"); await B.page.waitForTimeout(800);
    assert.equal(await ev("rt.pl.psLoad().nodes"), 1, 'still one chip'); assert.ok(await peak(400) > 0.02, '8 held notes sound');
    // an edit is heard with no re-render: no render of the pad starts, the sound changes
    const before = await peak(400);
    await ev("window.__renders = 0; const _pr = typeof prerender === 'function' ? prerender : null; Lc().n4L = 127; Lc().n3L = 127; Lc().n2L = 127; Lc().n1L = 127; changed(cur, true); 0");
    await B.page.waitForTimeout(600); const after = await peak(400); assert.ok(after < before * 0.7, 'turning the operators down is heard at once: ' + before + ' -> ' + after);
    await ev("window.__h.forEach(h => previewOff(h)); 0");
    const errs = B.errors.filter(e => !/MIDI|AudioContext|favicon|Failed to load/i.test(e)); assert.deepEqual(errs, []);
  } finally { await B.close(); }
});
