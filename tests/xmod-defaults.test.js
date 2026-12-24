// CROSS-MOD DEFAULTS (build 884): a new one starts with both levels at 0.3 (near bypass level); one saved without them keeps the old 0.8.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('node:vm'), H = require('./helpers');
const HTML = H.read('index.html');

test('…chains and …waves: a patch without the levels loads the old ones, saved ones are kept', () => {
  for (const [file, scope, name, Engine] of [['chains/chains-worklet.js', () => H.workletScope(), 'ChainsDSP', 'ChainsEngine'], ['waves/waves-worklet.js', () => H.pageScope(), 'WavesDSP', 'WavesEngine']]) {
    const ctx = scope(); vm.runInContext(H.read(file), ctx);
    const D = ctx[name], E = new D[Engine](48000, {transport:{tempo:120}});
    assert.equal(D.MODULES.xmod.params.clvl[0], 0.3); assert.equal(D.MODULES.xmod.params.mlvl[0], 0.3);
    E.addModule('a', 'xmod', {}); E.addModule('b', 'xmod', {params:{clvl:0.5, mlvl:0}});
    const p = id => E.graph.mods.get(id).inst.params;
    assert.deepEqual([p('a').clvl, p('a').mlvl, p('b').clvl, p('b').mlvl], [0.8, 0.8, 0.5, 0], file);
  }
});

test('tracker slot: the same, and the factory presets that do not name a level keep the old one', () => {
  assert.match(HTML, /P_\('clvl', 'CARRIER LVL', 77, [^\n]*?\{was:204\}/);
  assert.match(HTML, /f\[p\.k\] = clamp\(int\(o\[p\.k\], p\.was \?\? p\.d\)/);
  for (const n of ['Bell ring', 'Grit', 'Ring sine', 'Saw grind', 'Fold tri', 'Vocoder-ish']) assert.match(HTML, new RegExp(`\\['${n}', \\{[^}]*clvl:204, mlvl:204\\}`), n);
});
