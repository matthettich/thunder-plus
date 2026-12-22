// MACROS M3: the real …chains editor (in the stand-in page) on the real host object of the app (window.thunderChains, over a song and one playing chains node) on the real
// …chains engine. What a test does in the editor is what the engine hears; `edits` is every message the node got.
'use strict';
const vm = require('vm');
const X = require('./extract'), { editorPage } = require('./editor-page'), C = require('./macro-cases');
const copy = v => JSON.parse(JSON.stringify(v));
function host(patch) {
  const f = X.parse('index.html'), st = f.asts.flatMap(a => a.ast.body.flatMap(n => (n.type === 'ExpressionStatement' && n.expression.type === 'CallExpression' && n.expression.callee.body ? n.expression.callee.body.body : [n])).map(n => ({ n, src: a.src })))
    .find(({ n }) => n.type === 'ExpressionStatement' && n.expression.type === 'AssignmentExpression' && n.expression.left.property && n.expression.left.property.name === 'thunderChains');
  const { E } = C.KINDS.chains.make(), edits = []; E.handleMessage({ op: 'patch', value: copy(patch) });
  const chn = { _sent: copy(patch), _send: m => { edits.push(copy(m)); E.handleMessage(copy(m)); } };
  const c = vm.createContext({ window: {}, saves: [], S: { chainPatch: copy(patch), chainOn: [true] }, CH: {}, rt: { pl: { buses: [{ chn }] } }, undoStep() {}, undo: {}, undoQuiet: false, idleFadeWake() {}, chainsAutoOn() {}, NCON: () => false, view: 'chains', draw() {}, toast() {}, performance, dkChnSig: '', deckChains() {} });
  c.globalThis = c; c.ThunderMacro = C.TM;
  // chainsPush as the app does it: what the node was last sent against the song's patch, one edit at a time
  vm.runInContext('function saveSong(){ saves.push(JSON.stringify(S.chainPatch)); } function chainsChanged(){ saveSong(); chainsPush(); } function chainsPush(){ for (const b of rt.pl.buses){ for (const op of chnDiff(b.chn._sent, S.chainPatch)) b.chn._send(Object.assign({target:"chains-host"}, op)); b.chn._sent = chnClone(S.chainPatch); } } function chainsReload(){ for (const b of rt.pl.buses) b.chn._sent = null; chainsPush(); }\n'
    + X.closure('index.html', ['patchOp', 'patchBatch', 'chnDiff', 'chnClone', 'chainsAutoTracks', 'chainsAutoPairs', 'chainsTracks', 'patchKey', 'macroKnob', 'macroBoxes'], { stop: ['S', 'saveSong'] }) + '\n' + st.src.slice(st.n.start, st.n.end), c);
  const TC = c.window.thunderChains; TC.undo = undefined;   // (the editor's own undo list: the song's is tests/macros-m3a-browser.test.js)
  return { TC, c, S: c.S, E, chn, edits };
}
/* An editor open on `patch` in the app. play(n): n blocks of the engine, as one array of hashes. */
function rig(patch, o = {}) {
  const h = host(patch), P = editorPage('chains', { embed: h.TC });
  if (o.setting !== false) P.ev('settings.macros = true');
  const settle = () => { h.edits.length = 0; }; P.ev('store.dirty = true; store.save()'); settle();   // (drawing fills in default values: the song has them from here)
  return Object.assign(h, { P, ev: P.ev, settle, tick: P.tick,
    play(n) { return play(h.E, n); }, song: () => copy(h.S.chainPatch), source: () => JSON.parse(P.ev('JSON.stringify(MX.source())')),
    make(ids, edit = '') { return P.ev(`(() => { const P = MX.plan(${JSON.stringify(ids)}); if (P.err) throw new Error(P.err); ${edit}; return MX.create(P); })()`); },
    box: (i = 0) => P.ev(`doc.modules.filter(m => MX.isMac(m.type))[${i}].id`) });
}
const H = require('../helpers.js');
function play(E, n) { const out = []; for (let b = 0; b < n; b++) { C.KINDS.chains.block(E); out.push(H.hashFloats([E.bus(1), E.busR(1)])); } return out; }
function silence(E, n) { const out = [], z = new Float32Array(128); for (let b = 0; b < n; b++) { E.setTrackInputs(z, z); E.process(128); E.quality = 'full'; out.push(H.hashFloats([E.bus(1), E.busR(1)])); } return out; }
const engineOf = patch => { const { E } = C.KINDS.chains.make(); E.handleMessage({ op: 'patch', value: copy(patch) }); return E; };
module.exports = { rig, play, silence, engineOf, copy, TM: C.TM };
