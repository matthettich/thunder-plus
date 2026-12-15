// PASSPORT FOLDABLE LAYOUT (owner, 14 Dec: the Z Fold 8 cover screen, ~476 px). Settings › Screen › PASSPORT LAYOUT, off by default; with it on, the Mobile setup and a screen under 600 px (the whole folded range; was 520, which missed the cover screen),
// <html data-layout="passport">. Off, wide (unfolded 600 px and up, desktop) or on the Desktop setup: no attribute. The block is cut out of index.html and run with a fake page.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const src = require('./helpers').read('index.html');
const i = src.indexOf("const PASSK = "), j = src.indexOf('mqPassport.addEventListener', i); assert.ok(i > 0 && j > i, 'the passport block is in index.html');
const code = src.slice(i, j);
function page({stored = null, mobile = true, width = 476} = {}){
  const toasts = [], root = {dataset:{}}, store = stored == null ? {} : {'thunderplus-passport-v1': stored}, mq = {matches:width <= 599};
  const ctx = {document:{documentElement:root}, localStorage:{getItem:k => k in store ? store[k] : null, setItem:(k, v) => { store[k] = v; }},
    matchMedia:() => mq, isMobile:() => mobile, patFit(){}, fit(){}, draw(){}, tpLog(){}, toast(m){ toasts.push(m); }, innerWidth:width};
  vm.createContext(ctx); vm.runInContext(code + '\nthis.api = {ppActive, applyPassport, setPassport, get on(){ return ppOn; }};', ctx);
  return {root, store, mq, toasts, ...ctx.api};
}
test('default is off, and nothing is stored until it is switched', () => {
  const p = page(); assert.equal(p.on, false); p.applyPassport(); assert.equal(p.root.dataset.layout, undefined); assert.deepEqual(p.store, {});
});
test('on and narrow (Mobile setup): the attribute is set; it is kept in localStorage like the other settings', () => {
  const p = page(); p.setPassport(true); assert.equal(p.root.dataset.layout, 'passport'); assert.equal(p.store['thunderplus-passport-v1'], '1');
  assert.equal(page({stored:'1'}).on, true, 'read back at start-up');
});
test('on but wide (unfolded, desktop window): no attribute', () => {
  for (const width of [600, 1024, 1920]){ const p = page({stored:'1', width}); p.applyPassport(); assert.equal(p.root.dataset.layout, undefined, width + ' px'); }
});
test('on and narrow but off after the switch, or on the Desktop setup: no attribute; widening takes it away', () => {
  const p = page({stored:'1'}); p.applyPassport(); assert.equal(p.root.dataset.layout, 'passport');
  p.mq.matches = false; p.applyPassport(); assert.equal(p.root.dataset.layout, undefined, 'unfolded');
  p.mq.matches = true; p.applyPassport(); p.setPassport(false); assert.equal(p.root.dataset.layout, undefined); assert.equal(p.store['thunderplus-passport-v1'], '0');
  const d = page({stored:'1', mobile:false}); d.applyPassport(); assert.equal(d.root.dataset.layout, undefined, 'Desktop setup');
});
test('wiring and CSS: applyPlatform sets it, the row is in the Screen group, every passport rule sits under the attribute, no colours or radii', () => {
  assert.match(src, /synDesk\(\);[^\n]*\n  applyPassport\(\);/);
  assert.match(src, /\{l:'PASSPORT LAYOUT', ck:'Passport foldable layout', get:\(\) => ppOn \? 1 : 0, set:v => setPassport\(!!v\), min:0, max:1, tog:true, d:0/);
  assert.ok(src.indexOf("l:'PASSPORT LAYOUT'") > src.indexOf("sec:'Screen'") && src.indexOf("l:'PASSPORT LAYOUT'") < src.indexOf("sec:'Song'"));
  const a = src.indexOf('/* PASSPORT FOLDABLE LAYOUT (owner, 14 Dec: passport foldable layout for the Z Fold 8 cover screen; the switch'), b = src.indexOf('/* LOOP on the pad (owner)', a); assert.ok(a > 0 && b > a);
  const rules = src.slice(a, b).split('\n').filter(l => l.trim() && !l.trim().startsWith('/*') && !/^\s+\S.*\*\/\s*$/.test(l) && l.includes('{'));
  assert.ok(rules.length >= 6);
  for (const r of rules) for (const sel of r.slice(0, r.indexOf('{')).split(',')) assert.match(sel.trim(), /^:root\[data-layout="passport"\]/, sel.trim());
  const css = rules.join('\n'); assert.doesNotMatch(css, /#[0-9a-f]{3,8}\b|rgb|hsl|border-radius/i);
  assert.match(src, /pvRoom = \(\) => \(vpW >= 600 \|\| ppActive\(\)(?: \|\| flxActive\(\))?\) && !spOn/);
  assert.match(src, /tight\(\) && !ppActive\(\)\) tb\.classList\.add\('tcompact'\)/);
});
test('switching it on says whether it applies, and why not', () => {
  assert.match((p => (p.setPassport(true), p.toasts[0]))(page()), /on\./);
  assert.match((p => (p.setPassport(true), p.toasts[0]))(page({width:884})), /folded cover screen.*884 px/);
  assert.match((p => (p.setPassport(true), p.toasts[0]))(page({mobile:false})), /Mobile/);
  assert.match((p => (p.setPassport(true), p.toasts[0]))(page({width:560})), /on\./, '560 px cover screen now counts');
});
test('the top line rules (one line, compact switch, 40 px icon buttons) exist under the passport attribute', () => {
  const m = src.match(/:root\[data-layout="passport"\] body\.mob \.top #segView:has\(button:first-child\)\{[^}]*\}/);
  assert.ok(m, 'segView header rule under the attribute');
  assert.ok(/:root\[data-layout="passport"\] body\.mob \.top\{flex-wrap:nowrap/.test(src), 'the top bar does not wrap');
  assert.ok(/:root\[data-layout="passport"\] body\.mob \.top #bFile[^{]*\{width:40px/.test(src), 'icon buttons are 40 px');
});

test('setPassport redraws (build 821: a comment had swallowed patFit / fit / draw)', () => {
  const src = require('fs').readFileSync(require('path').join(__dirname, '..', 'index.html'), 'utf8');
  const fn = src.slice(src.indexOf('function setPassport('), src.indexOf('mqPassport.addEventListener'));
  const code = fn.split('\n').map(l => l.replace(/\/\/.*$/, '')).join('\n');
  assert.match(code, /patFit\(\);\s*fit\(\);\s*draw\(\);/);
});

// BUILD 829 (owner, 15 Dec): Tracker / Synth / Chains as tall as the file, settings, play and CPU buttons beside them
test('build 830 source guard: the segment switch and the top buttons share ONE height variable (--tbh) under the passport attribute', () => {
  assert.match(src, /:root\[data-layout="passport"\] body\.mob \.top #segView:has\(button:first-child\)\{[^}]*height:var\(--tbh, 34px\)/);
  assert.match(src, /:root\[data-layout="passport"\] body\.mob \.top \.tcpu\{[^}]*height:var\(--tbh, 34px\)/);
  assert.match(src, /\.top\{--tbh:40px\}/);
  assert.match(src, /:root\[data-layout="passport"\] body\.mob \.top #segView:has\(button:first-child\) button\{height:100%/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  for (const [w, h, touch] of [[476, 752, false], [560, 800, false], [624, 986, false], [475, 694, true], [560, 800, true]]) {
    test(`in a real page (${w}x${h}${touch ? ' touch, dpr 2.625: the device' : ''}, Passport where it applies): Tracker / Synth / Chains buttons are as tall as the settings button`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }, async () => {
      process.env.PLAYWRIGHT = PW;
      const { boot } = await import('./sweep/ui-lib.mjs');
      const B = await boot({ width: w, height: h, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-passport-v1': '1' }, ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
      try {
        const on = await B.page.evaluate(() => document.documentElement.dataset.layout === 'passport');
        if (!on) return;   // 600 px and wider is the unfolded screen: no Passport there (the owner's screenshot is the cover screen, ~476 CSS px)
        const m = await B.page.evaluate(() => { const hh = s => document.querySelector(s).getBoundingClientRect().height; return { seg: hh('#segView'), btns: [...document.querySelectorAll('#segView button')].filter(b => b.offsetParent).map(b => b.getBoundingClientRect().height), set: hh('#bSet'), file: hh('#bFile'), play: hh('#tSong'), cpu: hh('.tcpu') }; });
        assert.ok(m.btns.length >= 2);
        if (touch) assert.ok(m.set >= 39.5, 'the touch rule makes the top buttons 40 px: ' + m.set);
        for (const x of [m.seg, ...m.btns]) for (const y of [m.set, m.file, m.play, m.cpu]) assert.ok(Math.abs(x - y) <= 1, JSON.stringify(m));
      } finally { await B.close(); }
    });
  }
}
