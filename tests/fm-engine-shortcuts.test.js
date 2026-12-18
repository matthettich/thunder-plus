// FM ENGINE SHORTCUTS (build 847, owner 16 Dec): the Synth page's engine picker lists FM 4-op / 6-op / Genesis / SoundBlaster / Arcade / OPL under
// "Digital, FM & wavetable". They are shortcuts to LAYER TYPES (no new engine, no new pad field). Source asserts + real-page checks (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const KEYS = ['L:fm4', 'L:fm6', 'L:genesis', 'L:sb', 'L:arcade', 'L:opl'], TYPES = ['fm4', 'fm6', 'genesis', 'sb', 'arcade', 'opl'];

test('source: one map of shortcuts to layer types; the six chip FM types; 2-op / feedback / metal / cross stay layer-only', () => {
  const a = src.indexOf('const ENGINE_SHORTCUTS = {'), b = src.indexOf('};', a), blk = src.slice(a, b);
  for (const k of KEYS) assert.ok(blk.includes("'" + k + "':{type:'" + k.slice(2) + "'"), k);
  for (const t of ['fm2', 'fmfb', 'fmmetal', 'fmcross']) assert.ok(!blk.includes("type:'" + t + "'"), t);
  assert.match(src, /\.\.\.Object\.keys\(ENGINE_SHORTCUTS\)\]\],\n/, 'in the Digital, FM & wavetable group');
  assert.match(src, /'Digital, FM & wavetable', \['table'/);
});
test('source: current key, stepping and the sheet all use engineKeyOf; setEngine hands shortcuts to engineShortcut', () => {
  assert.equal((src.match(/engineKeyOf\(V\(\)\)/g) || []).length >= 4, true);
  assert.match(src, /function setEngine\(x\)\{\n  if \(ENGINE_SHORTCUTS\[x\]\) return engineShortcut\(x\);/);
  assert.match(src, /function engineStep\(d\)\{[^]*engineKeyOf\(V\(\)\) !== 'layers'/);
  assert.doesNotMatch(src, /isBassV\(V\(\)\) \? 'bass' : isVoxV\(V\(\)\) \? 'vox'/, 'no second copy of the current-engine chain');
});
test('source: no new pad field (a shortcut writes only layers / sel), its CHANGES line is there', () => {
  const a = src.indexOf('function engineShortcut'), b = src.indexOf('function setEngine(x)', a), f = src.slice(a, b);
  assert.doesNotMatch(f.replace(/v\.cl = 1;/, ''), /v\.(?!layers|sel|engine)\w+\s*=[^=]/);   // (build 852: the live shortcuts also set the pad's `cl`)
  assert.match(src, /FM SoundBlaster, FM Arcade, FM OPL and OPL3 \(Nuked\) are now in Digital, FM & wavetable/);
});

const st = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
async function open(w, h, touch, storage) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
  await app(B.page, "setView('synth'); 0"); await B.page.waitForTimeout(800);
  B.ev = s => app(B.page, s); return B;
}
const STATE = "(() => { const v = V(); return JSON.stringify({engine: v.engine || 'layers', on: v.layers.filter(l => l.on).map(l => l.type), key: engineKeyOf(v), btn: document.getElementById('vEngBtn').textContent, tab: secTab}); })()";
async function sheetCur(B) {   // open the sheet, return the current row's name and whether it is in the Digital group
  await B.ev('engineSheet(); 0'); await B.page.waitForTimeout(500);
  const r = await B.page.evaluate(() => { const c = document.querySelector('.pbs .pit.cur .pn'); const g = [...document.querySelectorAll('.pbs .pcat.open')].map(x => x.firstChild.textContent); return { cur: c ? c.firstChild.textContent : null, open: g }; });
  await B.ev("pbOpen && pbOpen(); 0"); return r;
}
for (const [name, w, h, touch, storage] of [['843x543 touch Flat grip', 843, 543, true, st], ['475x694 touch', 475, 694, true, { 'thunderplus-platform-v1': 'mobile' }], ['1280x800 desktop', 1280, 800, false, null]]) {
  test(name + ': each shortcut makes Layers with one layer of its type, is current in the picker; Layers stays Layers', { skip, timeout: 180000 }, async () => {
    const B = await open(w, h, touch, storage);
    try {
      for (let n = 0; n < KEYS.length; n++) {
        await B.ev("setEngine('" + KEYS[n] + "'); 0"); await B.page.waitForTimeout(150);
        const s = JSON.parse(await B.ev(STATE));
        assert.equal(s.engine, 'layers'); assert.deepEqual(s.on, [TYPES[n]]); assert.equal(s.key, KEYS[n]); assert.equal(s.tab, KEYS[n] === 'L:opl' ? 'FM OPL' : 'Source');
        const nm = await B.ev("TYPE['" + TYPES[n] + "'].name"), full = await B.ev("ENGINE_SHORTCUTS['" + KEYS[n] + "'].name || null"), sh = await B.ev("ENGINE_SHORTCUTS['" + KEYS[n] + "'].short || null"); assert.equal(s.btn, (sh || nm) + ' ▾');   // (build 853: FM OPL carries a render label)
        const c = await sheetCur(B); assert.equal(c.cur, full || nm); assert.ok(c.open.includes('Digital, FM & wavetable'), 'opens on its group');
      }
      // the OPL controls are showing for the layer
      await B.ev("setEngine('L:opl'); 0"); await B.page.waitForTimeout(200);
      assert.equal(await B.ev("!oplSec.hidden && oplSec.classList.contains('on')"), true, 'FM OPL section visible');
      // Layers: from a shortcut it stays as it is (one layer); adding a second layer makes it plain Layers again
      await B.ev("setEngine('layers'); 0"); assert.equal(JSON.parse(await B.ev(STATE)).engine, 'layers');
      await B.ev("V().layers[1].on = true; changed(); refreshAll(); 0");
      const s2 = JSON.parse(await B.ev(STATE)); assert.equal(s2.key, 'layers'); assert.equal((await sheetCur(B)).cur, 'Layers');
      const errs = B.errors.filter(e => !/MIDI|AudioContext|favicon|Failed to load/i.test(e)); assert.deepEqual(errs, []);
    } finally { await B.close(); }
  });
}
test('stepping: › through the list reaches every shortcut in order, wraps, a stack is kept (switched off), Layers read as a shortcut is passed over', { skip, timeout: 180000 }, async () => {
  const B = await open(843, 543, true, st);
  try {
    const order = JSON.parse(await B.ev("JSON.stringify(ENGINE_GROUPS.flatMap(([, es]) => es.map(e => e[0])))"));
    const i0 = order.indexOf('L:fm4'); assert.ok(i0 > 0); assert.deepEqual(order.slice(i0, i0 + 6).filter(k => k.startsWith('L:')), KEYS, 'list order');
    await B.ev("setEngine('" + order[i0 - 1] + "'); 0");
    for (let n = 0; n < KEYS.length; n++) { await B.ev('engineStep(1); 0'); const s = JSON.parse(await B.ev(STATE)); assert.equal(s.key, KEYS[n], 'step ' + n); assert.deepEqual(s.on, [TYPES[n]]); }
    await B.ev('engineStep(-1); 0'); assert.equal(JSON.parse(await B.ev(STATE)).key, 'L:arcade');
    // a pad with a stack: stepping onto a shortcut and away keeps the stack's layers (switched off, not deleted), and Layers brings them back on
    await B.ev("setEngine('layers'); const v = V(); v.layers[0] = freshLayer({type:'saw', on:true}); v.layers[1] = freshLayer({type:'sine', on:true}); v.sel = 0; changed(); refreshAll(); 0");
    await B.ev("setEngine('L:genesis'); 0"); const g = JSON.parse(await B.ev("JSON.stringify({on: V().layers.map(l => l.on), t: V().layers.map(l => l.type).slice(0, 3)})"));
    assert.deepEqual(g.t, ['saw', 'sine', 'genesis']); assert.deepEqual(g.on, [false, false, true, ...g.on.slice(3)]);
    // stepping onto 'layers' while the layers read as a shortcut is passed over (so ‹ › never gets stuck on a label that is not Layers)
    await B.ev("setEngine('tone'); 0"); await B.ev('engineStep(-1); 0'); const t = JSON.parse(await B.ev(STATE)); assert.equal(t.engine, 'sf', 'Layers (which would read as FM Genesis) is passed over, on to the last entry');
    await B.ev("setEngine('layers'); V().layers[0].on = V().layers[1].on = true; 0"); await B.ev('engineStep(1); 0'); assert.equal(JSON.parse(await B.ev(STATE)).engine, 'tone', '› from Layers goes to the next entry');
  } finally { await B.close(); }
});
test('a saved song with layer pads loads unchanged; a shortcut adds no pad field', { skip, timeout: 120000 }, async () => {
  const B = await open(1280, 800, false, null);
  try {
    const r = JSON.parse(await B.ev(`(() => {
      const v = V(); v.engine = 'layers'; v.layers[0] = freshLayer({type:'saw', on:true}); v.layers[1] = freshLayer({type:'opl', on:true}); v.layers[2] = freshLayer({type:'genesis', on:true});
      const j0 = JSON.stringify(voiceToJSON(v, false)), back = voiceFromJSON(JSON.parse(j0)), j1 = JSON.stringify(voiceToJSON(back, false));
      const k0 = Object.keys(voiceToJSON(v, false)).sort();
      const one = freshLayer({type:'fm4', on:true}); const w = voiceFromJSON(JSON.parse(j0)); w.layers.forEach(l => l.on = false); w.layers[0] = one;
      return JSON.stringify({same: j0 === j1, key: engineKeyOf(back), keys0: k0, keys1: Object.keys(voiceToJSON(w, false)).sort(), oneKey: engineKeyOf(w)});
    })()`));
    assert.equal(r.same, true, 'round trip unchanged'); assert.equal(r.key, 'layers', 'three layers on = plain Layers'); assert.deepEqual(r.keys0, r.keys1, 'no new voice keys'); assert.equal(r.oneKey, 'L:fm4');
  } finally { await B.close(); }
});
