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
function plan(from, S, keep){
  const c = vm.createContext({ console, Math, Map, Set, Array, Object, Number, String, JSON, S, NT, MT: NT, int: INT, d2: n => String(n).padStart(2, '0'), busPlanVal: null, busPlanH: 0 });
  const re = /let busPlanH = null,? ?(?:busPlanVal = null;|\nlet busPlanVal = null;)?\n?function busPlan\(\)\{[\s\S]*?\n  return P;\n\}\n/;
  const base = cut(/function chainsTracks\(\)\{[\s\S]*?\n\}\n/, 'chainsTracks', from) + cut(/const chainsFeed = [^\n]*\n/, 'chainsFeed', from);
  const m = from.match(/(let busPlanH = null[^\n]*\n(?:let busPlanVal = null;\n)?)?function busPlan\(\)\{[\s\S]*?\n  return P;\n\}\n/); assert.ok(m, 'busPlan');
  vm.runInContext(base + cut(/function srEdges\(mods, cables\)\{[\s\S]*?\n\}\n/, 'srEdges', from) + m[0] + '\nthis.busPlan = busPlan;', c); return keep ? c : c.busPlan();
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

// Extra cases (build the patch directly: Track In t -> Send; Receive -> Chain Out u).
const SD = (id, lab, text) => ({ id, type: 'send', params: { lab }, text }), RV = (id, lab, text) => ({ id, type: 'recv', params: { lab }, text });
function mk(mods, cables, on){
  const S = { chainPatch: { format: 'chains.patch', modules: mods, cables }, chainOn: new Array(NT).fill(false), mix: Array.from({ length: NT }, () => ({ mute: false, solo: false })) };
  for (const t of on) S.chainOn[t - 1] = true; return S;
}
const stereo = (a, b) => [C(a, 'out', b, 'in'), C(a, 'outR', b, 'inR')];
const f = (P, t) => Array.from(P.feeds.get(t - 1) || []).map(x => x + 1).sort((a, b) => a - b);
for (const [name, from] of [['index.html', src], ['core/seq-core.js', coreSrc]]){
  test(name + ': Send / Receive paired by letter label (lab 1-8 = A-H) feeds the bus', () => {
    const S = mk([T('t1', 'trackIn', 1), T('t2', 'trackIn', 2), SD('s', 3), RV('r', 3), T('o', 'chainOut', 5)], [...stereo('t1', 's'), ...stereo('t2', 's'), ...stereo('r', 'o')], [1, 2, 5]);
    assert.deepEqual(f(plan(from, S), 5), [1, 2]);
  });
  test(name + ': text key is trimmed and case-insensitive; a letter label never pairs with text "c"', () => {
    const S = mk([T('t1', 'trackIn', 1), SD('s', 0, '  Verb ∗ K2 '), RV('r', 0, 'verb ∗ k2'), T('o', 'chainOut', 5)], [...stereo('t1', 's'), ...stereo('r', 'o')], [1, 5]);
    assert.deepEqual(f(plan(from, S), 5), [1]);
    const S2 = mk([T('t1', 'trackIn', 1), SD('s', 3), RV('r', 0, 'c'), T('o', 'chainOut', 5)], [...stereo('t1', 's'), ...stereo('r', 'o')], [1, 5]);
    assert.deepEqual(f(plan(from, S2), 5), []);
  });
  test(name + ': one Send, two Receives, two different Chain Outs: both buses are fed', () => {
    const S = mk([T('t1', 'trackIn', 1), SD('s', 1), RV('r1', 1), RV('r2', 1), T('o5', 'chainOut', 5), T('o6', 'chainOut', 6)], [...stereo('t1', 's'), ...stereo('r1', 'o5'), ...stereo('r2', 'o6')], [1, 5, 6]);
    const P = plan(from, S); assert.deepEqual(f(P, 5), [1]); assert.deepEqual(f(P, 6), [1]);
  });
  test(name + ': two Sends on one label each feed the Receive', () => {
    const S = mk([T('t1', 'trackIn', 1), T('t2', 'trackIn', 2), SD('s1', 2), SD('s2', 2), RV('r', 2), T('o', 'chainOut', 5)], [...stereo('t1', 's1'), ...stereo('t2', 's2'), ...stereo('r', 'o')], [1, 2, 5]);
    assert.deepEqual(f(plan(from, S), 5), [1, 2]);
  });
  test(name + ': mismatched labels and empty text make no pair', () => {
    for (const [a, b] of [[SD('s', 1), RV('r', 2)], [SD('s', 0, 'x'), RV('r', 0, 'y')], [SD('s', 0, ''), RV('r', 0, '')], [SD('s', 0, '   '), RV('r', 0, ' ')], [SD('s', 0), RV('r', 0)]]){
      const S = mk([T('t1', 'trackIn', 1), a, b, T('o', 'chainOut', 5)], [...stereo('t1', 's'), ...stereo('r', 'o')], [1, 5]);
      assert.deepEqual(f(plan(from, S), 5), []);
    }
  });
  test(name + ': a pair that closes a loop of buses ends in loopEdges and terminates', () => {
    const S = mk([T('t1', 'trackIn', 1), T('t2', 'trackIn', 2), SD('sa', 0, 'x'), RV('ra', 0, 'x'), SD('sb', 0, 'y'), RV('rb', 0, 'y'), T('o1', 'chainOut', 1), T('o2', 'chainOut', 2)],
      [...stereo('t1', 'sa'), ...stereo('ra', 'o2'), ...stereo('t2', 'sb'), ...stereo('rb', 'o1')], [1, 2]);
    const P = plan(from, S); assert.equal(P.loop, true); assert.equal(JSON.stringify(P.loopEdges), "[[1,0]]"); assert.deepEqual(f(P, 2), [1]); assert.deepEqual(f(P, 1), []);
  });
  test(name + ': a Receive wired back to its own Send does not hang', () => {
    const S = mk([T('t1', 'trackIn', 1), SD('s', 1), RV('r', 1), T('o', 'chainOut', 5)], [...stereo('t1', 's'), ...stereo('r', 's'), ...stereo('r', 'o')], [1, 5]);
    assert.deepEqual(f(plan(from, S), 5), [1]);
  });
  test(name + ': cache: typing / changing a label recomputes the plan', () => {
    const S = mk([T('t1', 'trackIn', 1), SD('s', 0, 'a'), RV('r', 0, 'b'), T('o', 'chainOut', 5)], [...stereo('t1', 's'), ...stereo('r', 'o')], [1, 5]);
    const c = plan(from, S, true); assert.deepEqual(f(c.busPlan(), 5), []);
    S.chainPatch.modules[2].text = 'A'; assert.deepEqual(f(c.busPlan(), 5), [1]);
    S.chainPatch.modules[2].params.lab = 4; assert.deepEqual(f(c.busPlan(), 5), []);
    S.chainPatch.modules[1].params.lab = 4; assert.deepEqual(f(c.busPlan(), 5), [1]);
  });
}

// Owner, 3 Dec 17:37: Track In 1 -> Send (Label A; its text field says "a ∗ k1" but the letter wins); Receive (Label A) -> Stereo mixer In 1; Track In 2, 3 straight into the mixer;
// mixer -> Chain Out 8. The Mixer's CHN row said MS (MISS) for track 1 and track 1 did not reach bus 8. Now BS, and 1 is in bus 8's feeds.
for (const [name, from] of [['index.html', src], ['core/seq-core.js', coreSrc]]){
  test(name + ': Track In -> Send (letter A) ... Receive (A) -> Stereo mixer: track 1 feeds bus 8 and is BS, not MS (MISS)', () => {
    const S = mk([T('t1', 'trackIn', 1), T('t2', 'trackIn', 2), T('t3', 'trackIn', 3), SD('s', 1, 'a ∗ k1'), RV('r', 1, 'a ∗ k1'), T('mx', 'smixer'), T('o', 'chainOut', 8)],
      [...stereo('t1', 's'), C('r', 'out', 'mx', 'in1'), C('r', 'outR', 'mx', 'in1R'), C('t2', 'out', 'mx', 'in2'), C('t2', 'outR', 'mx', 'in2R'), C('t3', 'out', 'mx', 'in3'), C('t3', 'outR', 'mx', 'in3R'), ...stereo('mx', 'o')], [1, 2, 3, 8]);
    const c = plan(from, S, true), P = c.busPlan();
    assert.deepEqual(feeds8(P), [1, 2, 3]);
    const chn = cut(/function chnTx\(t, P, ct\)\{[\s\S]*?\n\}\n/, 'chnTx', src);
    vm.runInContext(chn + '\nthis.chnTx = chnTx;', c);
    const ct = c.chainsTracks();
    assert.deepEqual([0, 1, 2, 7].map(t => c.chnTx(t, P, ct)), ['BS', 'BS', 'BS', 'ON']);
  });
}

// PORTS (CodeRabbit #507): a Receive's Out carries only its Send's In; Out R carries In R (In when In R has no cable), as srResolve runs it.
// And the cache must notice a Send and a Receive trading places (same ids, labels and cables).
for (const [name, from] of [['index.html', src], ['core/seq-core.js', coreSrc]]){
  test(name + ': ports: Send fed only on In R, Receive Out used -> no feed; Receive Out R used -> feed (In R); Send fed on In, Receive Out R -> feed (falls back to In)', () => {
    const mods = [T('t1', 'trackIn', 1), SD('s', 1), RV('r', 1), T('o', 'chainOut', 2)];
    assert.deepEqual(f(plan(from, mk(mods, [C('t1', 'outR', 's', 'inR'), C('r', 'out', 'o', 'in')], [1, 2])), 2), []);
    assert.deepEqual(f(plan(from, mk(mods, [C('t1', 'outR', 's', 'inR'), C('r', 'outR', 'o', 'inR')], [1, 2])), 2), [1]);
    assert.deepEqual(f(plan(from, mk(mods, [C('t1', 'out', 's', 'in'), C('r', 'outR', 'o', 'inR')], [1, 2])), 2), [1]);
  });
  test(name + ': cache: a Send and a Receive trading types with the same ids and cables changes the plan', () => {
    const cab = [C('t1', 'out', 'a', 'in'), C('b', 'out', 'o', 'in')];
    const S = mk([T('t1', 'trackIn', 1), SD('a', 1), RV('b', 1), T('o', 'chainOut', 2)], cab, [1, 2]);
    const c = plan(from, S, true); assert.deepEqual(f(c.busPlan(), 2), [1]);
    S.chainPatch.modules = [T('t1', 'trackIn', 1), RV('a', 1), SD('b', 1), T('o', 'chainOut', 2)];
    assert.deepEqual(f(c.busPlan(), 2), []);
  });
}
