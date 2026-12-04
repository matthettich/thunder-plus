// Send / Receive and the bus plan (3 Dec, owner): Track In 1-6, 9 -> Stereo mixer -> Send "a * k2"; Receive "a * k2" -> Chain Out 8.
// The chains graph's compile step (srResolve) makes that pair a cable, but busPlan (the page's and core/seq-core.js's) and native bus_plan walk the DRAWN cables,
// so the Send is a dead end: no track feeds bus 8 (no BS, no feed into track 8's chain). Same plan expected as with a plain cable Stereo mixer -> Chain Out 8.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), coreSrc = H.read('core/seq-core.js');
const cut = (re, what, from) => { const m = from.match(re); assert.ok(m, 'could not find ' + what); return m[0]; };
const NT = 16, INT = (v, d) => { const n = parseInt(v, 10); return Number.isFinite(n) ? n : d; };
const T = (id, type, track, params) => ({ id, type, params: Object.assign(track == null ? {} : { track }, params || {}) });
const C = (a, pa, b, pb) => ({ from: [a, pa], to: [b, pb] });
const SRC = [1, 2, 3, 4, 5, 6, 9];
function song(viaPair, text1, text2){
  const mods = [...SRC.map(t => T('ti' + t, 'trackIn', t)), T('mx', 'smixer'), T('co8', 'chainOut', 8)];
  const cables = [];
  SRC.forEach((t, i) => cables.push(C('ti' + t, 'out', 'mx', 'in' + (i + 1)), C('ti' + t, 'outR', 'mx', 'in' + (i + 1) + 'R')));
  if (!viaPair) cables.push(C('mx', 'out', 'co8', 'in'), C('mx', 'outR', 'co8', 'inR'));
  else { mods.push({ id: 's', type: 'send', params: { lab: 0 }, text: text1 }, { id: 'r', type: 'recv', params: { lab: 0 }, text: text2 });
    cables.push(C('mx', 'out', 's', 'in'), C('mx', 'outR', 's', 'inR'), C('r', 'out', 'co8', 'in'), C('r', 'outR', 'co8', 'inR')); }
  const S = { chainPatch: { format: 'chains.patch', modules: mods, cables }, chainOn: new Array(NT).fill(false), mix: Array.from({ length: NT }, () => ({ mute: false, solo: false })) };
  for (const t of [...SRC, 8]) S.chainOn[t - 1] = true;
  return S;
}
function plan(from, S){
  const c = vm.createContext({ console, Math, Map, Set, Array, Object, Number, String, JSON, S, NT, MT: NT, int: INT, d2: n => String(n).padStart(2, '0'), busPlanVal: null, busPlanH: 0 });
  const re = /let busPlanH = null,? ?(?:busPlanVal = null;|\nlet busPlanVal = null;)?\n?function busPlan\(\)\{[\s\S]*?\n  return P;\n\}\n/;
  const base = cut(/function chainsTracks\(\)\{[\s\S]*?\n\}\n/, 'chainsTracks', from) + cut(/const chainsFeed = [^\n]*\n/, 'chainsFeed', from);
  const m = from.match(/(let busPlanH = null[^\n]*\n(?:let busPlanVal = null;\n)?)?function busPlan\(\)\{[\s\S]*?\n  return P;\n\}\n/); assert.ok(m, 'busPlan');
  vm.runInContext(base + m[0] + '\nthis.busPlan = busPlan;', c); return c.busPlan();
}
const feeds8 = P => Array.from(P.feeds.get(7) || []).map(x => x + 1).sort((a, b) => a - b);
for (const [name, from] of [['index.html', src], ['core/seq-core.js', coreSrc]]){
  test(name + ': control, a plain cable Stereo mixer -> Chain Out 8 makes tracks 1-6, 9 feed bus 8', () => {
    assert.deepEqual(feeds8(plan(from, song(false))), SRC);
  });
  test(name + ': the same through a Send / Receive pair (custom text with spaces and a non-ASCII star) gives the same bus plan', () => {
    assert.deepEqual(feeds8(plan(from, song(true, 'a ∗ k2', 'a ∗ k2'))), SRC);
  });
}
