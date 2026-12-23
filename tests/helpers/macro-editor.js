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

/* …WAVES: the real editor on the real host object (window.thunderWaves over a kit) on the pads' live engine (`live`, what wlEd / wlDoc reach) and, with own: true, the
   editor's own preview engine through its real bridge (`mine`). `edits` is every message the live nodes got, `reloads` how often they were given the whole patch. */
function wavesHost(patch) {
  const f = X.parse('index.html'), st = f.asts.flatMap(a => a.ast.body.flatMap(n => (n.type === 'ExpressionStatement' && n.expression.type === 'CallExpression' && n.expression.callee.body ? n.expression.callee.body.body : [n])).map(n => ({ n, src: a.src })))
    .find(({ n }) => n.type === 'ExpressionStatement' && n.expression.type === 'AssignmentExpression' && n.expression.left.property && n.expression.left.property.name === 'thunderWaves');
  const { E } = C.KINDS.waves.make(), edits = [], native = [], R = { reloads: 0 }; E.handleMessage({ op: 'patch', value: copy(patch) });
  const c = vm.createContext({ window: {}, kit: { waves: copy(patch), voices: [] }, WV: { doc: null }, S: { bpm: 120 }, tp: { nc: {} }, aset: {}, psLive: {}, dirty: [], cache: [], sTimer: 0, undo: {}, steps: [], markChange() {}, nslots: () => 0, usesWaves: () => false, saveKit() {}, setTimeout: () => 0, clearTimeout() {}, idleFadeWake() {}, tpLog(w, e) { throw e; }, performance: { now: () => 1e6 },
    NCON: () => true, NC: () => ({ wavesEdit: (m, d) => native.push([copy(m), d ? copy(d) : null]) }), rt: { pl: { wlEd: m => { edits.push(copy(m)); E.handleMessage(copy(m)); }, wlDoc: d => { R.reloads++; E.handleMessage({ op: 'patch', value: copy(d) }); } } } });
  c.globalThis = c; c.ThunderMacro = C.TM; c.WV.doc = c.kit.waves; vm.runInContext('function undoPush(k, j){ steps.push(j); }', c);
  vm.runInContext(X.closure('index.html', ['wvLiveMod', 'wvLiveDoc', 'wvAudioKey', 'ncWavesEdit', 'wavesChanged', 'patchKey', 'hostTempoNow', 'patchBatch', 'patchApply', 'macroLoad'], { stop: ['S', 'WV', 'kit', 'saveKit', 'markChange', 'NC', 'NCON', 'tp', 'rt', 'undo', 'usesWaves', 'nslots', 'dirty', 'cache', 'sTimer', 'tpLog'] }) + '\n' + st.src.slice(st.n.start, st.n.end), c);
  const TW = c.window.thunderWaves; TW.undo = undefined;
  return { TW, c, live: E, edits, native, R };
}
function wavesRig(patch, o = {}) {
  const h = wavesHost(patch), P = editorPage('waves', { embed: o.alone ? undefined : h.TW, patch: o.alone ? patch : undefined }), mine = o.own || o.alone ? C.KINDS.waves.make().E : null, sent = [];
  if (o.setting !== false) P.ev('settings.macros = true');
  if (mine) { P.ctx.__port = { postMessage: m => { if (m.op === 'telemetry') return; sent.push(copy(m)); mine.handleMessage(copy(m)); } }; P.ev(`{ const b = new WavesBridge({ state: 'running', resume() {}, suspend() { return Promise.resolve(); }, close() {} }, { port: __port }); b._ready = true; wireBridge(b); }`); }
  const flush = () => P.ev('MX.flush(); if (bridge) bridge.flush(); hostEd.flush()'), settle = () => { flush(); h.edits.length = h.native.length = sent.length = 0; h.R.reloads = 0; };
  if (!o.alone) { P.ev('store.dirty = true; store.save()'); } settle();
  return Object.assign(h, { P, ev: P.ev, tick: P.tick, mine, sent, flush, settle, kit: () => copy(h.c.kit.waves), stored: () => JSON.parse(P.ev('JSON.stringify(store.out())')), source: () => JSON.parse(P.ev('JSON.stringify(MX.source())')),
    make(ids, edit = '') { const X = P.ev(`(() => { const P = MX.plan(${JSON.stringify(ids)}); if (P.err) throw new Error(P.err); ${edit}; return MX.create(P); })()`); flush(); return X; }, dup(id) { P.ev(`clearSel(); setSel('${id}', true); copySel(true); pasteClip()`); flush(); return P.ev('[...selected][0]'); },
    box: (i = 0) => P.ev(`doc.modules.filter(m => MX.isMac(m.type))[${i}].id`) });
}
// n blocks of a …waves engine: two notes are held from its first block on (tests/helpers/macro-cases.js)
function hold(E, n) { const out = []; for (let b = 0; b < n; b++) { C.KINDS.waves.block(E); out.push(H.hashFloats([E.bus(1), E.busR(1)])); } return out; }
const wavesEngineOf = patch => { const { E } = C.KINDS.waves.make(); E.handleMessage({ op: 'patch', value: copy(patch) }); return E; };
// a pad's sound as the app renders it when it does not play live (wavesPre, the function the page and the render worker share), and the live pad's rendered twin
function padRender(patch, fn = 'wavesPre') {
  const { ctx } = C.KINDS.waves.make(); ctx.__doc = JSON.stringify(patch); ctx.songBpm = () => 120;
  vm.runInContext('var WV = { doc: JSON.parse(__doc) }; function wavesDoc(){ return WV.doc; }\n' + X.extract('index.html', [fn]) + (fn === 'wavesPre' ? '\n__o = wavesPre({ wBus: 1, tune: 0, fine: 0 }, { tune: 0, gate: 300 }, .8, 0, 1).data;' : '\n__o = wavesLiveRender({ bus: 1, tune: 60 }, 48000, .3, { }, 120);'), ctx);
  return ctx.__o;
}
module.exports = { rig, play, silence, engineOf, wavesRig, hold, wavesEngineOf, padRender, copy, TM: C.TM };
