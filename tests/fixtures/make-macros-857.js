// Writes macros-857.json: what the REAL build 857 (a build from before macros, commit 9d823b5d) does with patches that hold macros. Run with the old build's own
// code, taken from git: its two worklets render each case, its two editor pages open each case and hand it back to the host, and make the edits of tests 10 C2
// and C3 with their own functions. Kept as recorded answers (the worklets alone are 1.4 MB); the one piece small enough to keep as code is the host's bottom
// panel function, which the test runs itself. tests/macros-m2-old-builds.test.js reads the file. Not run by the tests:
//   node tests/fixtures/make-macros-857.js 9d823b5d
// The cases are the frozen xv 1 goldens (tests/golden/macros-xv1.json), so the file only needs making again if cases are ADDED there.
'use strict';
const fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
const H = require('../helpers.js'), X = require('../helpers/extract.js'), { editorPage } = require('../helpers/editor-page.js'), K = require('../helpers/macro-cases.js');
const ref = process.argv[2]; if (!ref) throw new Error('give the git ref of build 857');
const show = f => execFileSync('git', ['show', ref + ':' + f], { cwd: H.ROOT, maxBuffer: 1 << 27 }).toString();
const GOLD = JSON.parse(H.read('tests/golden/macros-xv1.json')), copy = K.copy;
const old = { chains: { worklet: show('chains/chains-worklet.js'), page: show('chains/index.html') }, waves: { worklet: show('waves/waves-worklet.js'), page: show('waves/index.html') } };
// every case is rendered; these are opened and saved in the old editors (each one a whole patch in the file, so not all of them)
const SAVED = ['chains: plain', 'waves: plain', 'waves: nested to depth 4', 'chains: feedback across the boundary', 'chains: Send and Receive, private', 'waves: knobs with a cable: straight to the slider, a Scale helper, an Expression helper',
  'chains: a knob that follows KN', 'chains: an outer knob on a nested macro', 'waves: bypass', 'random 2'];
const kindOf = key => key.startsWith('waves') ? 'waves' : 'chains';
/* The old editor, embedded as the app embeds it: it loads the patch from the host, draws it, and saves it back. `act` edits with the editor's own functions. */
function through(kind, doc, act){
  const saved = [], E = editorPage(kind, { name: 'old/', text: old[kind].page, embed: { load: () => copy(doc), save: d => saved.push(copy(d)), mod() {}, param() {}, reload() {}, deck() {}, tracks: 32, chainOn: () => [], undo() {}, canUndo: () => false, canRedo: () => false, playing: () => false } });
  if (act) E.ev(act);
  E.ev('store.dirty = true; store.save()'); E.tick(5000);   // (a patch opened and not touched is not saved at all in …waves: the save is forced, to see what a save would write)
  if (!saved.length) throw new Error(kind + ': the old editor saved nothing');
  const d = saved[saved.length - 1]; if (d.meta) delete d.meta.modified;   // (the time of the save)
  return d;
}
const out = { ref, blocks: 50, sound: {}, saved: {}, edits: {}, deckChains: X.extract({ text: show('index.html'), name: 'old/index.html' }, ['deckChains']) };
for (const key of Object.keys(GOLD)){
  const kind = kindOf(key), r = K.render(kind, GOLD[key], out.blocks, { text: old[kind].worklet });
  out.sound[key] = H.hashFloats([r.L, r.R]);
  if (SAVED.includes(key)) out.saved[key] = through(kind, GOLD[key]);
}
// C2: a value changed inside a group. C3: an ordinary module added, and one removed. With the old editor's own setParam / addModule / removeModule.
const EDITS = [['chains: stereo, two in a row', 'xA/c0', 'regen', .9], ['chains: bypass', 'xA/_bL', 'pick', 1], ['waves: stereo, two in a row', 'xB/c0', 'mix', .1], ['chains: nested to depth 4', 'xA/c1/c1/c1/c0', 'freq', 5000]];
for (const [key, id, p, v] of EDITS){
  const kind = kindOf(key);
  out.edits[key] = { id, p, v, inside: through(kind, GOLD[key], `setParam(nodes.get(${JSON.stringify(id)}), ${JSON.stringify(p)}, ${v}, true)`),
    added: through(kind, GOLD[key], `addModule('drive', 40, 400, { drive: .2 })`), removed: through(kind, GOLD[key], `removeModule(${JSON.stringify(kind === 'waves' ? 'h' : 'i')})`) };
}
fs.writeFileSync(path.join(__dirname, 'macros-857.json'), '{' + Object.keys(out).map(k => JSON.stringify(k) + ': ' + (out[k] && typeof out[k] === 'object' ? '{\n' + Object.keys(out[k]).map(q => '  ' + JSON.stringify(q) + ': ' + JSON.stringify(out[k][q])).join(',\n') + '\n}' : JSON.stringify(out[k]))).join(',\n') + '}\n');
console.log(Object.keys(out.sound).length + ' sounds, ' + Object.keys(out.saved).length + ' saved, ' + Object.keys(out.edits).length + ' edit sets, ' + fs.statSync(path.join(__dirname, 'macros-857.json')).size + ' bytes');
