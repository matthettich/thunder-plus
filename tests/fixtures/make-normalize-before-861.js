// Writes normalize-before-861.json: what the editors' normalize made of real and old patches BEFORE patchMigrate (build 860), run with the old page's own code.
//   node tests/fixtures/make-normalize-before-861.js 34a10229
'use strict';
const fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
const H = require('../helpers.js'), { editorPage } = require('../helpers/editor-page.js');
const ref = process.argv[2]; if (!ref) throw new Error('give the git ref of the old build');
const song = f => JSON.parse(H.read('sounds/' + f)), clone = o => JSON.parse(JSON.stringify(o)), electro = song('ELECTRO.thunder').song.chainPatch, beta = song('BETA-TESTING-ELECTRO.thunder');
const aged = d => { d = clone(d); delete d.st2; delete d.ti2; delete d.version; if (d.view) delete d.view.ui; return d; };   // the same patch as an old build would have saved it
const m = (id, type, params = {}, x = 0, more = {}) => ({ id, type, scope: 'mono', pos: [x, 20], collapsed: false, params, ...more }), c = (a, p, b, q, more = {}) => ({ from: [a, p], to: [b, q], bend: 0, ...more });
const busDocs = JSON.parse(H.read('tests/fixtures/bus-into-bus-native.json')).slice(0, 2).map(q => { const d = clone(q.S.chainPatch); d.modules.forEach((x, i) => { x.pos = [i * 100, 40]; }); return d; });
const old1 = { format: 'chains.patch', version: 1, modules: [m('a', 'trackIn', { track: 1 }), m('v', 'vcf', {}, 100), m('l', 'lfo', {}, 50), m('s', 'sccomp', {}, 200), m('k', 'scin', { src: 3, snd: 0 }, 210), m('k2', 'scin', { snd: 2 }, 220), m('g', 'ngate', { source: 1 }, 230), m('o', 'chainOut', { track: 1, level: 1 }, 300), m('e', 'expr', {}, 5, { text: 'x'.repeat(300) }), m('w', 'width', {}, 6, { text: 'stray' })],
  cables: [c('a', 'out', 'v', 'in'), c('l', 'out', 'v', 'cut'), c('l', 'out', 'v', 'freq'), c('l', 'out', 'v', 'cutoff'), c('v', 'out', 's', 'in'), c('s', 'out', 'o', 'in'), c('gone', 'out', 'o', 'inR')] };
const loop = { format: 'chains.patch', version: 1, st2: 1, ti2: 1, modules: [m('a', 'delay'), m('b', 'delay'), m('c', 'chainOut', { track: 1, level: 1 })], cables: [c('a', 'out', 'b', 'in'), c('b', 'out', 'a', 'in'), c('b', 'out', 'c', 'in', { fb: true, pts: [[1, 2]] })] };
const wOut = { format: 'waves.patch', version: 1, modules: [m('d', 'delay', {}, 10), m('o', 'out', { slot: 3, level: .5 }, 60)], cables: [c('d', 'out', 'o', 'in')] };   // a waves patch opened in chains
const wOld = { format: 'waves.patch', modules: [m('n', 'hostIn', { transpose: 0 }), m('v', 'vco', {}, 90), m('b', 'blades', {}, 180), m('p', 'phaser', {}, 200), m('l', 'lfo', {}, 20), m('o', 'out', { slot: 1, level: 1 }, 300)], cables: [c('n', 'pitch', 'v', 'pitch'), c('v', 'out', 'b', 'in'), c('b', 'out', 'p', 'in'), c('p', 'out', 'o', 'in'), c('l', 'out', 'v', 'fine')], custom: [{ id: 'u1', name: 'x', graph: { modules: [m('c0', 'expr', {}, 0, { text: 'y'.repeat(250) }), m('c1', 'vco', {}, 0, { text: 'q' })], cables: [] } }] };
const IN = { chains: { electro, 'electro, old': aged(electro), beta: beta.song.chainPatch, 'beta, old': aged(beta.song.chainPatch), 'bus fixture 1': busDocs[0], 'bus fixture 2': busDocs[1], 'old flags': old1, loop, 'waves patch': wOut },
  waves: { 'beta kit': beta.kit.waves, 'beta kit, old': aged(beta.kit.waves), 'old flags': wOld } };
const out = [];
for (const ed in IN) { const E = editorPage(ed, { name: 'old/', text: execFileSync('git', ['show', ref + ':' + ed + '/index.html'], { cwd: H.ROOT, maxBuffer: 1 << 26 }).toString() });
  for (const name in IN[ed]) { E.ctx.__d = JSON.stringify(IN[ed][name]); out.push({ ed, name, in: IN[ed][name], out: JSON.parse(E.ev('JSON.stringify(normalize(JSON.parse(__d)))')) }); } }
fs.writeFileSync(path.join(__dirname, 'normalize-before-861.json'), '[\n' + out.map(o => JSON.stringify(o)).join(',\n') + '\n]\n');
console.log(out.map(o => o.ed + ' ' + o.name + ': ' + o.in.cables.length + ' → ' + o.out.cables.length + ' cables').join('\n'));
