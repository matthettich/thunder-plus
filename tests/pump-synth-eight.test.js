// The eight …pump instruments of build 751 (5 Dec 2026): ACID, KIT, MODAL, PHASE, PRISM, VECTOR, ZIP and BREAK as rendered engines
// (p<name>) and live twins (p<name>l) in pump/synth/ (their wasm types 13 to 20). What every pump synth test already covers for all
// of them is in tests/pump-synth.test.js (every preset renders, golden hashes, live = render); this file is what is particular to these.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');

const NAMES = ['acid', 'kit', 'modal', 'phase', 'prism', 'vector', 'zip', 'break'];
const IDS = { acid: 13, kit: 14, modal: 15, phase: 16, prism: 17, vector: 18, zip: 19, break: 20 };
function load() {
  const c = { console: { warn() {}, log() {} }, Math, Float32Array, Uint8Array, WebAssembly, Object, Array, Set, Map, JSON, String, Number, isFinite };
  c.globalThis = c; c.self = c; vm.createContext(c);
  vm.runInContext(H.read('pump/synth/pump-synth-meta.js'), c); vm.runInContext(H.read('pump/synth/pump-synth-engine.js'), c);
  c.PsynCore.attachModule(new WebAssembly.Module(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth.wasm'))));
  return { P: c.PsynCore, M: c.PUMP_SYNTH_META };
}
const { P, M } = load(), XE = P.xeng(), UI = P.xui();
const pad = (k, o) => Object.assign(XE[k].d(), { tune: 0, level: 0, drive: 0 }, o || {});
const pk = d => { let m = 0; for (const v of d) m = Math.max(m, Math.abs(v)); return m; };
const rms = (d, a, b) => { let e = 0; for (let i = a; i < b; i++) e += d[i] * d[i]; return Math.sqrt(e / Math.max(1, b - a)); };
// the share of the energy above 4 kHz (a first difference twice: crude, enough to tell a kick from a hat)
const bright = d => { let hi = 0, all = 1e-12; for (let i = 2; i < d.length; i++) { const x = d[i] - 2 * d[i - 1] + d[i - 2]; hi += x * x; all += d[i] * d[i]; } return hi / all; };

test('eight pump synths: the wasm has 21 types in this order, each engine\'s type id is its place in the meta', () => {
  assert.deepEqual(Array.from(M.types.slice(13)), NAMES, 'the types after WOB');
  const z = () => 0, X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth.wasm'))), { wasi_snapshot_preview1: { fd_close: z, fd_seek: z, fd_write: z, proc_exit: z } }).exports;
  X._initialize(); assert.equal(X.psyn_types(), 21);
  for (const n of NAMES) {
    assert.equal(P.liveSpec('p' + n + 'l').type, IDS[n], n + ': the wasm type id');
    assert.equal(X.psyn_nparams(IDS[n]), M.synth[n].params.length, n + ': the meta has every parameter');
    assert.equal(P.twin('p' + n), 'p' + n + 'l'); assert.equal(P.twin('p' + n + 'l'), 'p' + n); assert.ok(P.isLive('p' + n + 'l') && !P.isLive('p' + n));
  }
  assert.ok(X.psyn_warm_type, 'the warm export');
});

test('eight pump synths: every one makes sound at C-4 (the plugin\'s note 60; a kit\'s first pad, note 48), at the pad\'s Tune', () => {
  for (const n of NAMES) {
    const k = 'p' + n, d = P.render(k, pad(k), 48000, 1, { len: P.len(k) }, 120);
    assert.ok(pk(d) > 0.02 && pk(d) < 1, k + ': peak ' + pk(d));
    assert.ok(rms(d, 0, 4800) > 0.003, k + ': the first 100 ms sound');
  }
  // C-4 = MIDI 60: the live node's note on, and a kit's first pad = 48
  for (const [n, note] of [['acid', 60], ['modal', 60], ['phase', 60], ['prism', 60], ['vector', 60], ['zip', 60], ['kit', 48], ['break', 48]]) {
    const { c, node } = liveNode('p' + n + 'l'); block(node, {}); const log = []; spy(c, 'psyn_midi', log);
    block(node, { t0: [1], g0: [1], v0: [90] });
    assert.deepEqual(log.filter(a => a[2] === 0x90).map(a => [a[3], a[4]]), [[note, 90]], n + ': note on');
  }
});

function liveNode(kind, over) {
  const c = H.workletScope({ Date }); H.load(c, 'pump/synth/pump-synth-worklet.js');
  const Proc = c.__registered['thunder-psyn'], bytes = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth.wasm')));
  return { c, node: new Proc({ processorOptions: Object.assign({ p: pad(kind, over), bytes }, P.liveSpec(kind)) }) };
}
const lanes = over => { const o = {}; for (let j = 0; j < 4; j++) { o['r' + j] = [1]; o['g' + j] = [0]; o['t' + j] = [0]; o['l' + j] = [0]; o['v' + j] = [100]; } for (const k in over) o[k] = over[k]; for (const k in o) o[k] = Float32Array.from(o[k]); return o; };
const block = (node, p) => { const o = [[new Float32Array(128), new Float32Array(128)]]; node.process([], o, lanes(p)); return o[0]; };
function spy(c, name, log) { const X = c.__psynX; c.__psynX = Object.assign({}, X, { [name]: (...a) => { log.push(a); return X[name](...a); } }); }

test('eight pump synths: KIT\'s pads are its drums (Drum picks one, C-4 up the white keys), a kick is low and a closed hat is bright', () => {
  assert.equal(UI.pkit.secs[0][0], 'Drum'); assert.deepEqual(Array.from(UI.pkit.secs.slice(1, 9).map(s => s[0])), ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Tom', 'Perc', 'Cymbal']);
  assert.equal(UI.pkit.rows.kd.f(0), 'Kick'); assert.equal(UI.pkit.rows.kd.f(3), 'Closed Hat'); assert.equal(UI.pkit.rows.kd.max, 7);
  assert.equal(P.drumName('pkit', { kd: 7 }), 'Cymbal');
  const kick = P.render('pkit', pad('pkit', { kd: 0 }), 48000, 0.3), hat = P.render('pkit', pad('pkit', { kd: 3 }), 48000, 0.3);
  assert.ok(bright(hat) > 10 * bright(kick), 'the closed hat is brighter than the kick (' + bright(hat).toExponential(2) + ' vs ' + bright(kick).toExponential(2) + ')');
  // the whole kit on one track: the white keys from C-4 (the plugin's 48), eight pads
  const { c, node } = liveNode('pkitl'); block(node, {}); const log = []; spy(c, 'psyn_midi', log);
  block(node, { t0: [1], g0: [1], t1: [1], g1: [1], r1: [Math.pow(2, 2 / 12)], t2: [1], g2: [1], r2: [Math.pow(2, 4 / 12)] });
  assert.deepEqual(log.filter(a => a[2] === 0x90).map(a => a[3]).sort((a, b) => a - b), [48, 50, 52], 'C-4 D-4 E-4 are pads 1, 2, 3');
});

test('eight pump synths: BREAK\'s pad plays one slice (Slice 1 to 16), ends with the hold, and its sequencer is off', () => {
  assert.equal(UI.pbreak.rows.kd.max, 15); assert.equal(UI.pbreak.rows.kd.f(0), 'Slice 1'); assert.equal(UI.pbreak.rows.kd.f(15), 'Slice 16');
  assert.equal(P.drumName('pbreak', { kd: 9 }), 'Slice 10'); assert.equal(P.drumName('pbreakl', { kd: 9 }), '', 'the live twin plays the whole break: no slice on the pad');
  const a = P.render('pbreak', pad('pbreak', { kd: 0 }), 48000, 0.4, null, 96), b = P.render('pbreak', pad('pbreak', { kd: 8 }), 48000, 0.4, null, 96);
  assert.ok(pk(a) > 0.02 && pk(b) > 0.02, 'both slices sound');
  let diff = 0; for (let i = 0; i < 9600; i++) diff += Math.abs(a[i] - b[i]); assert.ok(diff > 1, 'two slices are two sounds');
  assert.ok(a.length < 48000 * 0.9, 'a slice goes on through the break until another takes over: the hold ends it (' + (a.length / 48000).toFixed(2) + ' s for a 0.4 s hold)');
  assert.ok(pk(P.render('pbreak', pad('pbreak', { kd: 0, fx1_hold: 1 }), 48000, 0.4, null, 96)) > 0.02, 'with STUTTER held');
  assert.equal(P.liveSpec('pbreakl').fixed.seq_mode, undefined); assert.equal(P.liveSpec('pacidl').fixed.seq_mode, undefined, 'the live twins\' step sequencers are the pad\'s (build 788: Off or FREE), not held');
  assert.equal(P.liveSpec('pbreakl').seqFree, 2); assert.equal(P.liveSpec('pacidl').seqFree, 3); assert.equal(P.liveSpec('pkitl').seqFree, 0);
  // live: a gate that drops fades the slice (all notes off), as the hold does
  const { c, node } = liveNode('pbreakl'); block(node, {}); const log = []; spy(c, 'psyn_midi', log);
  block(node, { t0: [1], g0: [1] }); log.length = 0;
  block(node, { t0: [1], g0: [0] });
  assert.deepEqual(log.map(a => [a[2], a[3]]), [[0x80, 48], [0xB0, 123]], 'note off, then all notes off');
  // the tempo: FIT follows the song's
  const slow = P.render('pbreak', pad('pbreak', { kd: 0, fit: 1 }), 48000, 0.6, null, 70), fast = P.render('pbreak', pad('pbreak', { kd: 0, fit: 1 }), 48000, 0.6, null, 140);
  let d2 = 0; for (let i = 0; i < 9600; i++) d2 += Math.abs(slow[i] - fast[i]); assert.ok(d2 > 1, 'FIT: the break at another tempo is another sound');
});

test('eight pump synths: the rendered cards leave the sequencers and the File sources out (the live twins of ACID and BREAK have a Sequencer section), and the rows say so', () => {
  for (const k of ['pacid', 'pbreak']) for (const key of Object.keys(UI[k].rows)) assert.ok(!/^(seq_mode|seq_length|seq_rate|swing|gate_len|rnd_|s\d\d_)/.test(key), k + ': a sequencer row (' + key + ')');
  for (const k of ['pacidl', 'pbreakl']) for (const key of Object.keys(UI[k].rows)) assert.ok(!/^(seq_mode|rnd_|s\d\d_)/.test(key), k + ': the card has no raw plugin mode, random or step row (' + key + '; the page draws the steps)');
  assert.ok(!('seq_mode' in UI.pacid.rows) && 'cutoff' in UI.pacid.rows && 'accent' in UI.pacid.rows && 'slide' in UI.pacid.rows);
  assert.equal(UI.pzip.rows.source.min, 1, 'ZIP: no File'); assert.equal(UI.pprism.rows.source_a.min, 1, 'PRISM: no File A'); assert.equal(UI.pprism.rows.source_b.f(1), 'Off'); assert.equal(UI.pprism.rows.source_b.f(2), 'Sung vowels');
  assert.equal(UI.pbreak.rows.source.max, 13, 'BREAK: the 14 breaks, no File'); assert.ok(!('root' in UI.pzip.rows) && !('file_bars' in UI.pbreak.rows));
  assert.ok('mode' in UI.pprism.rows && 'follow' in UI.pprism.rows, 'PRISM\'s Mode and Follow are shown (the drum machines\' and GLOSS\'s are not)');
  // the pad still carries every value of the plugin (a preset sets them all), and a preset that differs only in the pattern is not offered twice
  assert.ok('s01_note' in XE.pacid.d() && 's16_slice' in XE.pbreak.d(), 'the pattern values are kept');
  for (const k of ['pacid', 'pbreak']) { const sigs = UI[k].pre.map(([, v]) => JSON.stringify(Object.entries(v).sort())); assert.equal(new Set(sigs).size, sigs.length, k + ': presets are all different'); assert.ok(UI[k].pre.length > 8, k + ': presets'); }
  // a File source reads as no sound, as the plugin does with no file loaded (the cards don't offer it)
  assert.ok(pk(P.render('pzip', pad('pzip', { source: 0 }), 48000, 0.5)) < 1e-6 && pk(P.render('pprism', pad('pprism', { source_a: 0 }), 48000, 0.5)) < 1e-6);
});

test('eight pump synths: PRISM, ZIP and BREAK make their sounds without a pause: warm slices, and a first note on a sound not ready still plays', () => {
  const W = [['pprisml', 17, { source_a: 4 }], ['pzipl', 19, { source: 4 }], ['pbreakl', 20, { source: 3 }]];
  for (const [kind, type, over] of W) {
    const { c, node } = liveNode(kind, over), calls = [];
    const tick = () => { c.currentFrame += 128; return block(node, {}); };   // (the worklet warms once per audio block: currentFrame)
    tick(); spy(c, 'psyn_warm_type', calls);
    for (let i = 0; i < 6; i++) tick();
    assert.ok(calls.length >= 1 && calls.every(a => a[0] === type && a[1] === 2), kind + ': warms its type, 2 units a block (' + calls.length + ' calls)');
    assert.ok(calls.length <= 6, kind + ': at most once a block');
    // the sound is made a slice at a time: after enough blocks nothing is left (psyn_warm_type returns 0)
    const X = c.__psynX; let left = 1, blocks = 0; while (left > 0 && blocks < 3000) { tick(); left = X.psyn_warm_type(type, 0); blocks++; }
    assert.equal(left, 0, kind + ': all the sounds it plays are made (ZIP makes all seven of FREEZE\'s, as FREEZE does) after ' + blocks + ' blocks');
    assert.ok(blocks < 3000, kind + ': in about ' + (blocks * 128 / 48000).toFixed(1) + ' s of blocks');
  }
  // a note before its sound is warm finishes it there and then: the first note plays
  for (const [kind, , over] of W) {
    const { node } = liveNode(kind, over); block(node, {}); let pkv = 0;
    for (let i = 0; i < 40; i++) { const o = block(node, { t0: [1], g0: [1] }); for (const v of o[0]) pkv = Math.max(pkv, Math.abs(v)); }
    assert.ok(pkv > 0.01, kind + ': the first note plays at once (peak ' + pkv.toFixed(3) + ')');
  }
  // the other instruments never call it (FREEZE has its own psyn_warm)
  for (const kind of ['pmonol', 'pacidl', 'pmodall', 'pkitl']) { const { c, node } = liveNode(kind); block(node, {}); const calls = []; spy(c, 'psyn_warm_type', calls); for (let i = 0; i < 4; i++) block(node, {}); assert.equal(calls.length, 0, kind + ': no warm'); }
});

test('eight pump synths: the pad carries ACID\'s Hit as velocity (accent from Accent velocity up), PRISM\'s sources differ, ZIP\'s refresh and BREAK\'s fit follow the tempo', () => {
  const soft = P.render('pacid', pad('pacid', { vel: 60, accent_vel: 100 }), 48000, 0.5), hard = P.render('pacid', pad('pacid', { vel: 120, accent_vel: 100 }), 48000, 0.5);
  assert.ok(pk(hard) > pk(soft) * 1.05, 'a hard note is accented (louder: ' + pk(hard).toFixed(3) + ' vs ' + pk(soft).toFixed(3) + ')');
  const a = P.render('pprism', pad('pprism', { source_a: 1 }), 48000, 0.6), b = P.render('pprism', pad('pprism', { source_a: 5 }), 48000, 0.6);
  let d = 0; for (let i = 0; i < 9600; i++) d += Math.abs(a[i] - b[i]); assert.ok(d > 1, 'two sources are two sounds');
  const z1 = P.render('pzip', pad('pzip', { refresh: 2, refresh_note: 5 }), 48000, 0.6, null, 80), z2 = P.render('pzip', pad('pzip', { refresh: 2, refresh_note: 5 }), 48000, 0.6, null, 160);
  let d3 = 0; for (let i = 0; i < 24000; i++) d3 += Math.abs(z1[i] - z2[i]); assert.ok(d3 > 0.1, 'ZIP: refreshing on the beat is another sound at another tempo');
  const src = H.read('index.html');
  assert.match(src, /v\.engine === 'pbreak' \|\| v\.engine === 'pbreakl'\) && v\[v\.engine\] && v\[v\.engine\]\.fit !== 0/, 'padBpm: BREAK\'s FIT');
  assert.match(src, /v\.engine === 'pzip' \|\| v\.engine === 'pzipl'\) && v\[v\.engine\] && v\[v\.engine\]\.refresh === 2/, 'padBpm: ZIP\'s refresh on the beat');
});

test('eight pump synths: the engine list has them (group pump, then each in its category), the cache numbers agree everywhere', () => {
  const src = H.read('index.html'), sw = H.read('sw.js'), keys = NAMES.flatMap(n => ['p' + n, 'p' + n + 'l']);
  assert.deepEqual(Array.from(Object.keys(P.engines).slice(-16)), keys, 'the pump group lists each engine then its live twin');
  const cat = src.match(/const G = \[[\s\S]*?\['SoundFont', \['sf'\]\]\];/)[0];
  for (const k of keys) assert.ok(new RegExp("'" + k + "'").test(cat), k + ' is in a category (not left to More)');
  for (const f of ['pump-synth-meta.js', 'pump-synth-engine.js', 'pump-synth-worklet.js', 'pump-synth.wasm']) {
    const vs = [...(src + sw).matchAll(new RegExp(f.replace('.', '\\.') + '\\?v=(\\d+)', 'g'))].map(m => m[1]);
    assert.ok(vs.length >= 2 && new Set(vs).size === 1, f + ': one ?v= everywhere (' + vs.join(', ') + ')');
  }
  assert.equal(src.match(/const BUILD = (\d+);/)[1], sw.match(/thunderplus-v(\d+)/)[1], 'BUILD and the cache');
  for (const k of keys) assert.ok(new RegExp("\\b" + k + "\\b").test(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth-engine.js'), 'utf8')), k + ' in the glue');
});

/* BUILT-IN SEQUENCERS (build 788): ACID's and BREAK's own step sequencers on the live twins, in the plugin's FREE mode (the wasm has no host transport). */
test('built-in sequencers: the live twins of ACID and BREAK have a Sequencer section; the rendered twins do not, and a render is still one note', () => {
  for (const k of ['pacidl', 'pbreakl']) {
    assert.ok(UI[k].secs.some(([t]) => t === 'Sequencer'), k + ': the section');
    const sec = UI[k].secs.find(([t]) => t === 'Sequencer')[1];
    assert.deepEqual(Array.from(sec.slice(0, 4)), ['seqon', 'seq_length', 'seq_rate', 'swing'], k);
    assert.equal(UI[k].rows.seqon.f(0), 'Off'); assert.equal(UI[k].rows.seqon.f(1), 'On'); assert.equal(XE[k].d().seqon, 0, k + ': off by default');
    assert.ok('s01_note' in XE.pacidl.d() && 's16_slice' in XE.pbreakl.d(), 'the steps are in the pad\'s values, so they save with it');
    const tw = P.twin(k); assert.ok(!('seqon' in UI[tw].rows) && !UI[tw].secs.some(([t]) => t === 'Sequencer'), tw + ': none on the rendered twin'); assert.ok(!('seqon' in XE[tw].d()));
  }
  assert.ok(UI.pacidl.secs.find(([t]) => t === 'Sequencer')[1].includes('gate_len') && UI.pacidl.secs.find(([t]) => t === 'Sequencer')[1].includes('transpose'));
  const a = P.render('pacid', pad('pacid', { seq_mode: 3 }), 48000, 0.4), b = P.render('pacid', pad('pacid'), 48000, 0.4);
  assert.equal(a.length, b.length, 'a rendered note is one note: its sequencer is held off'); let dd = 0; for (let i = 0; i < a.length; i++) dd += Math.abs(a[i] - b[i]); assert.equal(dd, 0);
});

// a block with the clock moving (the worklet warms BREAK's break a slice per block, once per currentFrame)
const tick = (c, node, p) => { c.currentFrame += 128; c.currentTime = c.currentFrame / 48000; return block(node, p); };
test('built-in sequencers: ACID live plays its pattern only while the song plays (sq) and the pad\'s Sequencer is On; stop silences it', () => {
  const run = (over, sq, secs) => { const { c, node } = liveNode('pacidl', over); let m = 0; for (let b = 0; b < secs * 375; b++) m = Math.max(m, pk(tick(c, node, { sq: [sq], sqAt: [0] })[0])); return m; };
  assert.ok(run({ seqon: 1 }, 1, 1) > 0.02, 'playing, On: the pattern sounds with no note at all');
  assert.ok(run({ seqon: 1 }, 0, 1) < 1e-6, 'the song stopped: silent');
  assert.ok(run({ seqon: 0 }, 1, 1) < 1e-6, 'Off: silent');
  const { c, node } = liveNode('pacidl', { seqon: 1 }); for (let b = 0; b < 375; b++) tick(c, node, { sq: [1], sqAt: [0] });
  let late = 0; for (let b = 0; b < 750; b++) { const m = pk(tick(c, node, { sq: [0] })[0]); if (b > 375) late = Math.max(late, m); } assert.ok(late < 1e-3, 'after STOP the pattern is gone (' + late + ')');
});

test('built-in sequencers: BREAK live plays its pattern in FREE mode, ACID live restarts at PLAY, follows the tempo and plays the time it is late', () => {
  const { c: cb, node } = liveNode('pbreakl', { seqon: 1 }); let m = 0; for (let b = 0; b < 4 * 375; b++) m = Math.max(m, pk(tick(cb, node, { sq: [1], sqAt: [0] })[0])); assert.ok(m > 0.02, 'BREAK: the pattern sounds (' + m + ')');
  const off = liveNode('pbreakl', { seqon: 0 }); let m0 = 0; for (let b = 0; b < 4 * 375; b++) m0 = Math.max(m0, pk(tick(off.c, off.node, { sq: [1], sqAt: [0] })[0])); assert.ok(m0 < 1e-6, 'BREAK: Off is silent');
  // restart: sq 0 then 1 makes a fresh instance (psyn_new again), the tempo is sent to it
  const { c, node: n2 } = liveNode('pacidl', { seqon: 1 }); tick(c, n2, { sq: [0], bpm: [90] }); const log = []; spy(c, 'psyn_new', log); spy(c, 'psyn_tempo', log);
  tick(c, n2, { sq: [1], sqAt: [0], bpm: [90] }); assert.ok(log.some(a => a.length === 2 && a[1] === 90), 'the tempo goes to the instance');
  const made = () => log.filter(a => a.length === 2 && a[0] === 13).length, made0 = made();
  tick(c, n2, { sq: [1], sqAt: [0], bpm: [90] }); assert.equal(made(), made0, 'no new instance while it plays');
  tick(c, n2, { sq: [0], bpm: [90] }); tick(c, n2, { sq: [1], sqAt: [0], bpm: [90] });
  assert.equal(made(), made0 + 1, 'PLAY again: a fresh instance, so the pattern starts at its first step');
  assert.ok(log.filter(a => a.length === 2 && a[1] === 90).length >= 2, 'and it gets the tempo too');
  // late: the node began 0.25 s after the song did
  const { c: c3, node: n3 } = liveNode('pacidl', { seqon: 1 }); c3.currentFrame = 12000 - 128; tick(c3, n3, { sq: [0] }); const pr = []; spy(c3, 'psyn_process', pr); c3.currentFrame = 12000 - 128;
  tick(c3, n3, { sq: [1], sqAt: [0] }); let total = pr.reduce((t, a) => t + a[1], 0); assert.ok(total <= 128 + 2048, 'at most 2048 catch-up frames in one block (' + total + ')');
  let blocks = 1, quiet = 0; for (; blocks < 12; blocks++){ const o = tick(c3, n3, { sq: [1], sqAt: [0] }); if (pk(o[0]) === 0) quiet++; }
  total = pr.reduce((t, a) => t + a[1], 0); assert.equal(total, 128 * blocks + 12000, 'the 0.25 s it is late are played into nowhere over the first blocks (' + total + ' frames)');
  assert.ok(quiet >= 4, 'silent while catching up (' + quiet + ')');
  // a node made long after PLAY catches up only its place in the loop (ACID default 16 x 1/16 at 120 = 2 s), not the whole song
  const { c: c4, node: n4 } = liveNode('pacidl', { seqon: 1 }); c4.currentFrame = 48000 * 61 - 128; tick(c4, n4, { sq: [0] }); const pr4 = []; spy(c4, 'psyn_process', pr4); c4.currentFrame = 48000 * 61 - 128;
  for (let b = 0; b < 60; b++) tick(c4, n4, { sq: [1], sqAt: [0], bpm: [120] }); const t4 = pr4.reduce((t, a) => t + a[1], 0); assert.equal(t4, 60 * 128 + 48000, '61 s in, 1 s into a 2 s loop: 1 s caught up (' + t4 + ')');
});

test('built-in sequencers: the page wires them (Steps grid, sq / sqAt on PLAY and STOP, build 788)', () => {
  const html = H.read('index.html'), sw = H.read('sw.js');
  assert.match(html, /const SEQ_STEPS = \{\s*pacidl:/); assert.match(html, /function seqPanel\(\)/); assert.ok(/if \(isFrzV\(v\)\) frzPanel\(\); seqPanel\(\); \}/.test(html), 'bassUI builds the grid');
  assert.match(html, /clk\.at = at; try \{ sqGoAll\(true, at\)/, 'the first beat starts it'); assert.ok((html.match(/sqGoAll\(false, at\)/g) || []).length === 2, 'resetSeq and clkReset stop it');
  assert.match(html, /if \(sp\.seqFree\)\{ b\.sq = P\('sq'\)|if \(sp\.seqFree\)\{ b\.sq = P\('sq'\);/);
  assert.match(html, /const BUILD = \d+;/); assert.match(sw, /thunderplus-v\d+/); assert.match(html, /\[788, '7 Dec'/);   // (the build moves on; this build's changelog entry stays)
  assert.match(html, /pump-synth-engine\.js\?v=12/); assert.match(html, /pump-synth-worklet\.js\?v=19/); assert.ok(sw.includes('pump-synth-worklet.js?v=19') && sw.includes('pump-synth-engine.js?v=12'));
});
