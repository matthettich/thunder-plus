// LXR presets (build 854): every new single preset and kit sound renders through the firmware engine the way a pad does:
// not silent, finite, no clipping, a usable length; names unique; the pad Presets list gets the groups. The values were
// set by reasoning about the parameters, so this checks the safety of the sound, not its taste.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path');
const ROOT = path.resolve(__dirname, '..'), SR = 48000;
globalThis.self = globalThis;
require(path.join(ROOT, 'lxr/lxr-engine.js'));
const L = globalThis.LxrCore;
L.attachModule(new WebAssembly.Module(fs.readFileSync(path.join(ROOT, 'lxr/lxr.wasm'))));
const sets = L.sets(), items = sets.flatMap(([g, l]) => l.map(([n, k, o]) => ({g, n, k, o})));

test('groups: five single-sound groups, then five kits of seven', () => {
  assert.deepEqual(sets.map(s => s[0]), ['LXR kicks', 'LXR toms & perc', 'LXR snares & claps', 'LXR hats', 'LXR cymbals',
    'LXR kit \u00b7 Electro', 'LXR kit \u00b7 IDM glitch', 'LXR kit \u00b7 Dark techno', 'LXR kit \u00b7 Lo-fi', 'LXR kit \u00b7 Minimal']);
  for (const [g, l] of sets.slice(0, 5)) assert.ok(l.length >= 6 && l.length <= 10, g + ' has ' + l.length);
  for (const [g, l] of sets.slice(5)) assert.deepEqual(l.map(x => x[1]), ['lxdrum', 'lxdrum', 'lxdrum', 'lxsnare', 'lxcym', 'lxhat', 'lxhat'], g + ' voices');
});
test('names are unique, short, and do not repeat the older presets of their engine', () => {
  const names = items.map(i => i.n); assert.equal(new Set(names).size, names.length, 'duplicate names');
  for (const n of names) assert.ok(n.length <= 24, n + ' is too long');
  const x = L.xui();
  for (const k of Object.keys(L.engines)){ const pre = x[k].pre.map(p => p[0]); assert.equal(new Set(pre).size, pre.length, k + ' card list has duplicate names'); }
});
test('every preset renders non-silent, finite, below full scale, with a sane length and no DC drift', () => {
  const E = L.xeng();
  for (const { g, n, k, o } of items){
    const P = Object.assign(E[k].d(), o), y = L.render(k, P, SR, 0, { len: L.len(k) }, 120);
    let pk = 0, s2 = 0, sum = 0;
    for (const v of y){ assert.ok(Number.isFinite(v), n + ' has a non-finite sample'); pk = Math.max(pk, Math.abs(v)); s2 += v * v; sum += v; }
    const rms = Math.sqrt(s2 / y.length), dur = y.length / SR;
    assert.ok(pk > 0.1, `${g} / ${n}: too quiet (peak ${pk.toFixed(3)})`);
    assert.ok(pk <= 1, `${g} / ${n}: clips (peak ${pk.toFixed(3)})`);
    assert.ok(rms > 0.005, `${g} / ${n}: rms ${rms}`);
    assert.ok(dur >= 0.02 && dur <= 4.05, `${g} / ${n}: length ${dur.toFixed(2)} s`);
    assert.ok(Math.abs(sum / y.length) < 0.05, `${g} / ${n}: DC offset`);
  }
});
test('the single presets are in each engine card list too, and render the same as the pad group', () => {
  const x = L.xui();
  for (const { n, k, o } of items.filter(i => !/ · /.test(i.n))){
    const e = x[k].pre.find(p => p[0] === n); assert.ok(e, n + ' missing from the ' + k + ' card');
    for (const key in e[1]) assert.equal(o[key], e[1][key], n + ' ' + key);
  }
});
test('presets differ from each other (no two single sounds with identical values)', () => {
  const seen = new Map();
  for (const { n, k, o } of items){ const key = k + JSON.stringify(Object.entries(o).sort()); if (seen.has(key) && !/ · /.test(n) && !/ · /.test(seen.get(key))) assert.fail(n + ' = ' + seen.get(key)); seen.set(key, n); }
});
test('page wiring: the pad Presets list adds the LXR groups after the init kit; build 854 or later everywhere', () => {
  const h = fs.readFileSync(path.join(ROOT, 'index.html'), 'utf8'), sw = fs.readFileSync(path.join(ROOT, 'sw.js'), 'utf8');
  assert.match(h, /\[lxrPresetGroup\(\), \.\.\.lxrMoreGroups\(\)\]/);
  const b = +(h.match(/const BUILD = (\d+);/) || [])[1]; assert.ok(b >= 854);   // (any later build: the cache and CHANGES follow BUILD)
  assert.match(sw, new RegExp('thunderplus-v' + b));
  assert.match(h, /\[854, '17 Dec'/);
  const v = /lxr-engine\.js\?v=(\d+)/;
  assert.equal(h.match(v)[1], sw.match(v)[1]);
});
