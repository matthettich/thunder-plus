// UNFOLDED LAYOUT: CURRENT / FLAT GRIP (owner, 14 Dec: the Z Fold 8 unfolded, landscape as it opens). Settings › Screen › UNFOLDED LAYOUT right under PASSPORT LAYOUT, CURRENT by default;
// FLAT GRIP + Mobile setup + 600 px or wider + landscape: <html data-unfold="flatgrip">. Anything else: no attribute. The block is cut out of index.html and run with a fake page.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const src = require('./helpers').read('index.html');
const i = src.indexOf("const UFK = "), j = src.indexOf('mqUnfold.addEventListener', i); assert.ok(i > 0 && j > i, 'the unfold block is in index.html');
const code = src.slice(i, j);
function page({stored = null, mobile = true, matches = true} = {}){
  const root = {dataset:{}}, store = stored == null ? {} : {'thunderplus-unfold-v1': stored}, mq = {matches};
  const ctx = {document:{documentElement:root}, localStorage:{getItem:k => k in store ? store[k] : null, setItem:(k, v) => { store[k] = v; }},
    matchMedia:() => mq, isMobile:() => mobile, patFit(){}, fit(){}, draw(){}, tpLog(){}, arrLayout(){}, flxActive:() => false};
  vm.createContext(ctx); vm.runInContext(code + '\nthis.api = {ufActive, applyUnfold, setUnfold, get on(){ return ufOn; }};', ctx);
  return {root, store, mq, ...ctx.api};
}
test('default is CURRENT: off, no attribute, nothing stored', () => {
  const p = page(); assert.equal(p.on, false); assert.equal(p.ufActive(), false); p.applyUnfold(); assert.equal(p.root.dataset.unfold, undefined); assert.deepEqual(p.store, {});
});
test('FLAT GRIP on, Mobile setup, 600 px+ landscape: the attribute is set and kept in localStorage', () => {
  const p = page(); p.setUnfold(true); assert.equal(p.root.dataset.unfold, 'flatgrip'); assert.equal(p.store['thunderplus-unfold-v1'], '1'); assert.equal(page({stored:'1'}).on, true, 'read back at start-up');
  p.setUnfold(false); assert.equal(p.root.dataset.unfold, undefined); assert.equal(p.store['thunderplus-unfold-v1'], '0');
});
test('on but folded / upright (the media query does not match) or on the Desktop setup: no attribute', () => {
  const p = page({stored:'1'}); p.applyUnfold(); assert.equal(p.root.dataset.unfold, 'flatgrip');
  p.mq.matches = false; p.applyUnfold(); assert.equal(p.root.dataset.unfold, undefined, 'folded or upright'); p.mq.matches = true; p.applyUnfold(); assert.equal(p.root.dataset.unfold, 'flatgrip', 'back when it matches');
  const d = page({stored:'1', mobile:false}); d.applyUnfold(); assert.equal(d.root.dataset.unfold, undefined, 'Desktop setup');
});
test('the condition is 600 px or wider AND landscape, and it can never meet the passport layout (under 600 px)', () => {
  assert.match(src, /mqUnfold = matchMedia\('\(min-width:600px\) and \(orientation:landscape\)'\)/);
  assert.match(src, /mqPassport = matchMedia\('\(max-width:599px\)'\)/);
});
test('wiring: applyPlatform sets it, the row is right under PASSPORT LAYOUT (Settings tree too), Arrange always shows', () => {
  assert.match(src, /applyPassport\(\);[^\n]*\n  applyUnfold\(\);/);
  assert.match(src, /\{l:'UNFOLDED LAYOUT', ck:'Unfolded layout: Current \/ Flat grip', get:\(\) => ufOn \? 1 : 0, set:v => setUnfold\(!!v\), min:0, max:1, tog:true, d:0, fmt:v => v \? 'FLAT GRIP' : 'CURRENT'/);
  const a = src.indexOf("l:'PASSPORT LAYOUT'"), b = src.indexOf("l:'UNFOLDED LAYOUT'"), c = src.indexOf("l:'SONG STRIP'"); assert.ok(a > 0 && b > a && c > b, 'between PASSPORT LAYOUT and the next row');
  assert.match(src, /'PASSPORT LAYOUT', 'UNFOLDED LAYOUT', 'FLEX WITH ARRANGE'\]/);
  assert.match(src, /\|\| ufActive\(\), B = document\.body\.classList;/);
});
test('CSS: every flat grip rule sits under the attribute; no colours, no radii; nothing is placed on the crease column', () => {
  const a = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b = src.indexOf('/* END FLAT GRIP */', a); assert.ok(a > 0 && b > a);
  const rules = src.slice(a, b).split('\n').filter(l => l.trim() && !l.trim().startsWith('/*') && !/^\s+\S.*\*\/\s*$/.test(l) && l.includes('{'));
  assert.ok(rules.length >= 30);
  for (const r of rules) for (const sel of r.slice(0, r.indexOf('{')).split(/,(?![^(]*\))/)) assert.match(sel.trim(), /^:root\[data-unfold="flatgrip"\]/, sel.trim());
  const css = rules.join('\n'); assert.doesNotMatch(css, /#[0-9a-f]{3,8}\b|rgb|hsl|border-radius/i);
  // the middle column is 4 of 7 (3 key columns each side): no key is placed in column 4
  assert.match(src.slice(a, b), /grid-template-columns:repeat\(3, var\(--fgk\)\) minmax\(0, 1fr\) repeat\(3, var\(--fgk\)\)/);
  for (const m of css.matchAll(/(button\[data-c[^\]]*\]|\.k\[data-b=\w+\])[^{]*\{[^}]*grid-column:(\d)/g)) assert.notEqual(m[2], '4', m[1]);
  // every pad key is placed
  for (const k of ['shift', 'opt', 'up', 'left', 'down', 'right', 'save', 'solo', 'mute', 'xposeDn', 'xposeUp', 'gen', 'loop', 'edit', 'play']) assert.match(css, new RegExp('#tPad \\.k\\[data-b=' + k + '\\]\\{grid-column'), k);
  for (const k of ['sel', 'clr', 'song']) assert.match(css, new RegExp('data-c=' + k + '\\]'), k);
});
