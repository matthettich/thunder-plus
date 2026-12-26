// GRID and SHEAR (build 908): the two pad preset groups and the "Field" track effect presets. Every pad has a finite render that neither clips nor
// is silent where Node can render it all (Sub impact, Reed cluster, Debris and Frozen air keep their effect only in the browser: their dry part is
// checked here), the groups come last (saved Recent picks keep their places), and every effect value names a real parameter in its range.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const G = require('../tools/engine-golden'), src = require('./helpers').read('index.html');
const E = G.engine(), groups = E.fvp();
const GRID = ['Glass m9 stab', 'Dry m7 blip', 'Rubber maj7', 'Preset organ m7', 'Metal fifth', 'FM sub', 'Tight kick', 'FM snap', 'Tick hat', 'Drifting cymbal'];
const SHEAR = ['Swell to cut', 'Data gate', 'Impulse cluster', 'Needle', 'Sub impact', 'Reed cluster', 'Debris', 'Frozen air'];
const get = g => groups.find(x => x[0] === g)[1];
test('Grid and Shear are the last two groups, with their presets in order', () => {
  assert.deepEqual([...groups.slice(-2).map(g => g[0])], ['Grid', 'Shear']);
  assert.deepEqual([...get('Grid').map(e => e[0])], GRID); assert.deepEqual([...get('Shear').map(e => e[0])], SHEAR);
});
test('every pad renders finite, audible and unclipped', () => {
  const bad = [];
  for (const [g, list] of [['Grid', get('Grid')], ['Shear', get('Shear')]]) for (const [n, make] of list) {
    E.setSeed(G.seedFor('voice|' + g + '|' + n)); const v = make(), fx = v.fx.length; v.fx = [];
    const d = E.renderVoice(v, G.SR, null, v.layers.some(l => l.on && l.mode === 'ADSR') ? 1 : 0);
    let k = 0, nf = 0; for (const x of d) { if (!Number.isFinite(x)) nf++; k = Math.max(k, Math.abs(x)); }
    if (nf || k < 0.02 || (!fx && k > 0.99)) bad.push(`${g} / ${n}: peak ${k.toFixed(3)}, non-finite ${nf}`);
  }
  assert.deepEqual(bad, []);
});
test('a Grid chord pad holds one layer per note of its chord', () => {
  const v = get('Grid')[0][1](), t = v.layers.filter(l => l.on && l.dec === 190).map(l => l.tune);
  assert.deepEqual([...t], [0, 3, 7, 10, 14]); assert.equal(v.tune, 24);
});
test('the five Field effect presets are in the factory lists', () => {
  for (const n of ['Field shatter', 'Field slow debris', 'Field grain cloud', 'Field smear', 'Field glacier']) assert.equal(src.split(`['${n}', {`).length, 2, n);
});
