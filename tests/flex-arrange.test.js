// FLEX WITH ARRANGE (owner, 14 Dec: Z Fold 8 half-open, hinge across the middle). Settings > Screen > FLEX WITH ARRANGE, off by default; on + Mobile setup + a horizontal half-open hinge
// from window.tpSetFold (native Android) or the web (viewport segments / Device Posture): <html data-flex="arrange">. The block is cut out of index.html and run with a fake page.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const src = require('./helpers').read('index.html');
const i = src.indexOf("const FLXK = "), j = src.indexOf('// The mute / solo row in the bottom half', i); assert.ok(i > 0 && j > i, 'the flex block is in index.html');
const code = src.slice(i, j);
function page({stored = null, mobile = true, segments = null, posture = null} = {}){
  const style = {}, root = {dataset:{}, style:{setProperty:(k, v) => { style[k] = v; }, removeProperty:k => { delete style[k]; }}}, store = stored == null ? {} : {'thunderplus-flexarr-v1': stored};
  const win = {}; if (segments) win.viewport = {segments};
  const ctx = {document:{documentElement:root, body:null, querySelector:() => null}, localStorage:{getItem:k => k in store ? store[k] : null, setItem:(k, v) => { store[k] = v; }},
    matchMedia:() => ({matches:!!segments, addEventListener(){}}), navigator:posture ? {devicePosture:{type:posture, addEventListener(){}}} : {}, window:win,
    isMobile:() => mobile, $:() => null, arrLayout(){}, patFit(){}, tpLog(){}};
  vm.createContext(ctx); vm.runInContext(code + '\nthis.api = {flxActive, flxApply, setFlexArr, flxSyncWeb, get on(){ return flxOn; }};', ctx);
  return {root, style, store, win, ctx, ...ctx.api};
}
const HALF = {posture:'half', orientation:'horizontal', top:490, bottom:510};
test('default is off: nothing is stored, no attribute, even half-open', () => {
  const p = page(); assert.equal(p.on, false); p.ctx.window.tpSetFold(HALF); assert.equal(p.flxActive(), false); assert.equal(p.root.dataset.flex, undefined); assert.deepEqual(p.store, {});
});
test('native: on + Mobile + half + horizontal sets the attribute and the hinge variables; flat, vertical, null or Desktop take it away', () => {
  const p = page({stored:'1'}); assert.equal(p.on, true, 'read back at start-up'); assert.equal(p.flxActive(), false, 'no fold state yet');
  p.ctx.window.tpSetFold(HALF); assert.equal(p.root.dataset.flex, 'arrange'); assert.equal(p.style['--hinge-top'], '490px'); assert.equal(p.style['--hinge-h'], '20px');
  p.ctx.window.tpSetFold({...HALF, posture:'flat'}); assert.equal(p.root.dataset.flex, undefined); assert.equal(p.style['--hinge-top'], undefined);
  p.ctx.window.tpSetFold({...HALF, orientation:'vertical'}); assert.equal(p.flxActive(), false);
  p.ctx.window.tpSetFold(HALF); assert.equal(p.flxActive(), true); p.ctx.window.tpSetFold(null); assert.equal(p.flxActive(), false);
  const d = page({stored:'1', mobile:false}); d.ctx.window.tpSetFold(HALF); assert.equal(d.root.dataset.flex, undefined, 'Desktop setup');
});
test('the setting is kept in localStorage and switches the layout', () => {
  const p = page(); p.ctx.window.tpSetFold(HALF); p.setFlexArr(true); assert.equal(p.root.dataset.flex, 'arrange'); assert.equal(p.store['thunderplus-flexarr-v1'], '1');
  p.setFlexArr(false); assert.equal(p.root.dataset.flex, undefined); assert.equal(p.store['thunderplus-flexarr-v1'], '0');
});
test('web: two vertical viewport segments give the band; Device Posture continuous means flat', () => {
  const seg = [{top:0, bottom:490}, {top:510, bottom:1000}];
  const p = page({stored:'1', segments:seg}); p.flxSyncWeb(); assert.equal(p.root.dataset.flex, 'arrange'); assert.equal(p.style['--hinge-top'], '490px'); assert.equal(p.style['--hinge-h'], '20px');
  const f = page({stored:'1', segments:seg, posture:'continuous'}); f.flxSyncWeb(); assert.equal(f.root.dataset.flex, undefined);
  const h = page({stored:'1', segments:seg, posture:'folded'}); h.flxSyncWeb(); assert.equal(h.root.dataset.flex, 'arrange');
  const one = page({stored:'1'}); one.flxSyncWeb(); assert.equal(one.root.dataset.flex, undefined, 'one segment: no fold');
  p.ctx.window.tpSetFold({...HALF, posture:'flat'}); assert.equal(p.flxActive(), false, 'the native state wins while it is set');
});
test('wiring and CSS: Settings row after PASSPORT LAYOUT in Screen, the hooks, every flex rule under the attribute, no colours or radii', () => {
  assert.match(src, /\{l:'FLEX WITH ARRANGE', ck:'[^']+', get:\(\) => flxOn \? 1 : 0, set:v => setFlexArr\(!!v\), min:0, max:1, tog:true, d:0/);
  assert.ok(src.indexOf("l:'FLEX WITH ARRANGE'") > src.indexOf("l:'PASSPORT LAYOUT'") && src.indexOf("l:'FLEX WITH ARRANGE'") < src.indexOf("sec:'Song'"));
  assert.match(src, /'PASSPORT LAYOUT', 'UNFOLDED LAYOUT', 'ARRANGE DOCK', 'FLEX WITH ARRANGE'\]/);
  assert.match(src, /pvRoom = \(\) => \(vpW >= 600 \|\| ppActive\(\) \|\| flxActive\(\)\) && !spOn/);
  assert.match(src, /id="tFlexMS"/); assert.match(src, /\n  flxSync\(\);/);
  const a = src.indexOf('/* FLEX WITH ARRANGE (owner, 14 Dec: Z Fold 8 half-open; the switch'), b = [src.indexOf('/* FLAT GRIP (owner, 14 Dec', a), src.indexOf('/* PASSPORT FOLDABLE LAYOUT (owner, 14 Dec: passport foldable layout for the Z Fold 8 cover screen; the switch', a)].filter(x => x > 0).reduce((x, y) => Math.min(x, y)); assert.ok(a > 0 && b > a);
  const rules = src.slice(a, b).split('\n').filter(l => l.trim() && !l.trim().startsWith('/*') && !/^\s+\S.*\*\/\s*$/.test(l) && l.includes('{') && !l.startsWith('.tflexms{'));
  assert.ok(rules.length >= 5);
  for (const r of rules) for (const sel of r.slice(0, r.indexOf('{')).split(/,(?![^()]*\))/)) assert.match(sel.trim(), /^:root\[data-flex="arrange"\]/, sel.trim());
  assert.doesNotMatch(rules.join('\n'), /#[0-9a-f]{3,8}\b|rgb|hsl|border-radius:\s*[1-9]/i);
});
