// THE PAGE AUDIO LOG (build 919, N6 step 1: LOG FIRST): in a native app every sound that still comes out of the page's own AudioContext writes a playback report line, what and why. No sound changes; the web app does nothing.
//   A. the logger, its summary, the context's maker and running time, and the net for a source nobody named.
//   B. the reasons (each asked only after its fallback).
//   C. the call sites, cut out of index.html: keys and pads, the buffer player's sounds, previews, the song, the metronome, the monitor.
//   D. the client hands the reason to `fail`. The rigs are tests/native-dry-note.test.js's and tests/native-player.test.js's own.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), PAGE = H.read('index.html');
const between = (a, b) => { const i = PAGE.indexOf(a), j = PAGE.indexOf(b, i); assert.ok(i > 0 && j > i, a); return PAGE.slice(i, j); };
const BLOCK = between('/* PAGE AUDIO LOG', '/* A PLAIN SOUND THROUGH');
const src = f => H.read('tests/' + f), part = (s, a, b) => s.slice(s.indexOf(a), s.indexOf(b, s.indexOf(a)));
const DN = src('native-dry-note.test.js'), PL = src('native-player.test.js');
const D = new Function('require', '__dirname', part(DN, "const test = require('node:test')", "test('A: note.on with track -1") + part(DN, 'const V = o =>', "test('B: Play on a drum pad") + '\nreturn {up, page, V, flush, notes};')(require, __dirname);
const CLIP = new Function('require', '__dirname', part(PL, "const test = require('node:test')", "test('no cap, a shell with no bin()") + part(PL, 'const between = (a, b)', "test('with the cap all five") + '\nreturn {up, page, ALL, flush};')(require, __dirname);

// A logger on its own: the block in a vm, with what it asks of the page
function log({ native = true, over = {} } = {}) {
  let now = 1000; const lines = [], errs = [];
  const env = Object.assign({ pgWake() {}, window: native ? { thunderCore: {} } : {}, performance: { now: () => now }, pbLog: s => lines.push(s), tpLog: (w, e) => errs.push(w + ': ' + e.message), tp: { on: false }, hx: n => (n & 255).toString(16).toUpperCase().padStart(2, '0'), NT: 8, ROOT: 48,
    NC: () => env.N, NCON: () => !!(env.N && env.N.on), N: null, RCD: {}, pvBase: null, cache: [{ data: [1] }], slotAt: (a, i) => a[i], kit: { voices: [{}] }, isLivePad: () => false, isClV: () => false, isSyn: () => false, dryLiveC: () => null, Error }, over);
  vm.createContext(env); vm.runInContext(BLOCK, env);
  return { env, lines, errs, go: ms => { now += ms; }, run: c => vm.runInContext(c, env) };
}
const NAT = o => Object.assign({ on: true, caps: { noteDry: true, noteOn: true, noteChop: true, dryFont: true, player: true }, why: () => '', dryOk: () => true, noteOnOk: () => true, noteChopOk: () => true, dryFontOk: () => true, clipPlay() {}, noteOn() {}, livePadOk: () => true, noteFull: () => false, padProblem: '' }, o);
function fakeCtx() {
  const made = [], on = [];
  const node = () => { const n = { calls: [], start(...a) { n.calls.push({ self: this, a }); return 'r'; } }; made.push(n); return n; };
  return { made, state: 'suspended', addEventListener: (t, f) => on.push(f), change(s) { this.state = s; on.forEach(f => f()); }, createBufferSource: node, createOscillator: node };
}

// A ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
test('the web app: nothing logged, nothing asked, the context\'s methods are its own, no block in the report', () => {
  const L = log({ native: false }), c = fakeCtx(), a = c.createBufferSource, b = c.createOscillator; let asked = 0;
  L.env.webNote(() => { asked++; return 'x'; }, () => { asked++; return 'y'; }); L.env.webCtx(c);
  assert.deepEqual(L.lines, []); assert.equal(asked, 0); assert.equal(c.createBufferSource, a); assert.equal(c.createOscillator, b); assert.equal(L.env.webReport(), ''); assert.equal(L.env.WEBN, null);
});
test('one line when first seen, then at most one every 10 s per pair, with the count; 40 pairs, the rest under "other"', () => {
  const L = log(); for (let i = 0; i < 100; i++) { L.env.webNote('metronome', 'the page plays the song'); L.go(50); }
  assert.deepEqual(L.lines, ['page audio: metronome · the page plays the song']);
  L.go(5000); L.env.webNote('metronome', 'the page plays the song'); assert.equal(L.lines[1], 'page audio: metronome · the page plays the song ×100 since the last line');
  L.env.webNote('metronome', 'another'); assert.equal(L.lines.length, 3, 'another reason is another pair');
  for (let i = 0; i < 60; i++) L.env.webNote('s' + i, 'w'); assert.equal(L.env.WEBN.m.size, 41); assert.equal(L.env.WEBN.m.get('other').n, 22); assert.equal(L.lines.length, 6, 'six lines in ten seconds over all pairs'); L.go(10001); L.env.webNote('zz', 'w'); assert.equal(L.lines[6], 'page audio: other ×23 since the last line');
});
test('the report: none, or a line per pair with its count and last time; the context\'s maker, running time and starts', () => {
  const L = log(); assert.equal(L.env.webReport(), 'page audio (sounds the native engine did not play): none\npage audio engine: not made');
  const c = fakeCtx(); L.run("webBy = 'the first touch or key press'"); L.go(11300); L.env.webCtx(c);
  c.change('running'); L.go(200000); c.change('suspended'); L.go(100000); c.change('running'); c.change('running'); L.go(40000); c.change('interrupted'); c.change('running'); L.go(100000);
  L.env.webNote('the song', 'why'); L.env.webNote('the song', 'why');
  assert.equal(L.env.webReport(), 'page audio (sounds the native engine did not play):\n  the song · why ×2, last at 452.3 s\npage audio engine: made at 12.3 s by the first touch or key press, running 340 s of 440 s, 3 starts');
});
test('the maker is read from the stack where no caller said (V8 and WebKit)', () => {
  const L = log(); L.env.Error = function () { this.stack = 'Error\n    at webStack (a.js:1:1)\n    at webCtx (a.js:2:2)\n    at audio (a.js:3:3)\n    at rtInit (a.js:4)\n    at preview (a.js:5:5)\n    at HTMLButtonElement.keyPlay [as onclick] (a.js:6)\n    at <anonymous> (a.js:7)\n    at async tStart (a.js:8)\n    at x (a.js:9)'; };
  assert.equal(L.run('webStack().join()'), 'preview,keyPlay,tStart');
  L.env.Error = function () { this.stack = 'webStack@app://a:1:1\naudio@app://a:2:2\nholdNote@app://a:3:3\n@app://a:4:4\nplay@app://a:5:5'; }; assert.equal(L.run('webStack().join()'), 'holdNote,play');
});
test('the net: a source nobody named is caught once it starts; a named one, or one of a page song, is not; start() is passed through untouched', async () => {
  const L = log(), c = fakeCtx(); L.env.webCtx(c); L.go(1000);
  const s = c.createBufferSource(); assert.equal(s.start(1, 2), 'r'); assert.equal(s.calls[0].self, s); assert.deepEqual(s.calls[0].a, [1, 2]); assert.equal(s, c.made[0], 'the same node');
  assert.equal(L.lines.length, 1); assert.match(L.lines[0], /^page audio: unlabelled sound · /);
  L.go(1000); L.env.webNote('test tone', 'w'); L.go(600); c.createBufferSource().start(0); assert.equal(L.lines.length, 2, 'named in this same run, however long the page took to render'); await null; L.env.webNote('test tone', 'w'); await null; L.go(100); const o = c.createOscillator(); o.start(3); assert.equal(o.calls.length, 1); assert.equal(L.lines.length, 2, 'named just before');
  await null; L.go(1000); L.env.tp = { on: true, nc: false }; c.createBufferSource().start(0); assert.equal(L.lines.length, 2, 'a song on the page\'s engine');
  L.env.tp = { on: true, nc: true }; c.createBufferSource().start(0); assert.equal([...L.env.WEBN.m].filter(([k]) => k.startsWith('unlabelled sound · ')).reduce((a, [, v]) => a + v.n, 0), 2, 'a native song: a page source is a gap');
});
test('a logger that fails never reaches the sound', () => {
  const L = log({ over: { pbLog: () => { throw new Error('full'); }, tpLog: () => { throw new Error('too'); } } }), c = fakeCtx(); L.env.webCtx(c);
  assert.doesNotThrow(() => L.env.webNote('a', 'b')); const s = c.createOscillator(); L.go(1000); assert.doesNotThrow(() => s.start(0)); assert.equal(s.calls.length, 1);
  assert.doesNotThrow(() => L.env.webNote(() => { throw new Error('x'); }, () => { throw new Error('y'); })); assert.ok(L.env.WEBN.m.has('unknown · unknown'));
  const bad = { get state() { throw new Error('closed'); } }; assert.doesNotThrow(() => log().env.webCtx(bad));
});

// Kept across restarts (build 921): each log() is an app start on the same storage
function store(init) { const m = new Map(init ? [['thunderplus-page-audio', init]] : []); return { m, sets: 0, getItem(k) { return m.has(k) ? m.get(k) : null; }, setItem(k, v) { this.sets++; m.set(k, String(v)); } }; }
function start(ls, day, over = {}, native = true) { const timers = []; class D2 extends Date { constructor(...a) { super(...(a.length ? a : [day])); } static now() { return day; } }
  const L = log({ native, over: Object.assign({ localStorage: ls, Date: D2, BUILD: 921, setTimeout: (f, ms) => timers.push([f, ms]), clearTimeout() {} }, over) }); L.timers = timers; return L; }
const T0 = new Date(2026, 11, 28, 11, 20).getTime(), DAY = 864e5;
test('kept: two starts add up, saving twice counts nothing twice, a start with no page sound still counts', () => {
  const ls = store(); let L = start(ls, T0), c = fakeCtx(); L.env.webCtx(c); c.change('running'); L.go(60000); c.change('suspended'); L.go(40000);
  for (let i = 0; i < 3; i++) L.env.webNote('the song', 'soundfont'); L.env.webNote('metronome', 'w'); L.env.webKeep(); L.env.webKeep();
  L = start(ls, T0 + DAY, { BUILD: 922 }); L.env.webCtx(fakeCtx()); L.env.webKeep();
  L = start(ls, T0 + 2 * DAY, { BUILD: 922 }); L.env.webNote('the song', 'soundfont');
  const want = '\npage audio, kept since 2026-12-28 11:20 (build 921), 3 app starts, this one included:\n  the song · soundfont ×4, in 2 of 3 starts, last 2026-12-30 11:20 (build 922)\n  metronome · w ×1, in 1 of 3 starts, last 2026-12-28 11:20 (build 921)\npage audio engine, all starts: running 60 s of 100 s, 1 start';
  assert.ok(L.env.webReport().endsWith(want), L.env.webReport()); L.env.webKeep(); assert.ok(L.env.webReport().endsWith(want), 'after a save too');
  assert.match(L.env.webReport(), /^page audio \(sounds the native engine did not play\):\n  the song · soundfont ×1,/, 'this start alone comes first');
});
test('kept: one write for many sounds, ten seconds later; the web app never touches the storage', () => {
  const ls = store(), L = start(ls, T0); for (let i = 0; i < 500; i++) L.env.webNote('s', 'w'); assert.equal(ls.sets, 0); assert.equal(L.timers.length, 1); assert.equal(L.timers[0][1], 10000); L.timers[0][0](); assert.equal(ls.sets, 1);
  L.env.webNote('s', 'w'); assert.equal(L.timers.length, 2, 'the next sound books the next save');
  const no = { getItem() { throw new Error('read'); }, setItem() { throw new Error('write'); } }, W = start(no, T0, {}, false); W.env.webNote('a', 'b'); W.env.webKeep(); assert.equal(W.env.webReport(), ''); assert.deepEqual(W.errs, []); assert.equal(W.timers.length, 0);
});
test('kept: unreadable, full or blocked storage never costs a sound or this start\'s report; old pairs go, and the list is capped', () => {
  for (const bad of ['{', '[]', '{"v":2,"m":[]}', '{"v":1,"m":[null,["a"],["b","x"],[1,2]],"starts":"7","t0":-1}']) { const L = start(store(bad), T0); L.env.webNote('a', 'b'); assert.ok(L.env.webReport().includes('kept since 2026-12-28 11:20 (build 921), 1 app start, this one included:\n  a · b ×1, in 1 of 1 start,'), bad); }
  const L = start({ getItem() { throw new Error('blocked'); }, setItem() { throw new Error('full'); } }, T0); L.env.webNote('a', 'b'); assert.doesNotThrow(() => { L.env.webKeep(); L.env.webKeep(); }); assert.deepEqual(L.errs, ['page audio counts not saved: full'], 'said once'); assert.match(L.env.webReport(), /a · b ×1/);
  const ls = store(); let A = start(ls, T0); A.env.webNote('old', 'w'); A.env.webKeep(); A = start(ls, T0 + 31 * DAY); assert.ok(!A.env.webReport().includes('old'));
  const big = store(); for (let d = 0; d < 3; d++) { const B = start(big, T0 + d * DAY); for (let i = 0; i < 40; i++) B.env.webNote('s' + d + '-' + i, 'w'); B.env.webKeep(); } const m = JSON.parse(big.m.get('thunderplus-page-audio')).m; assert.equal(m.length, 61); assert.equal(m.reduce((a, r) => a + r[1], 0), 120, 'no count is lost');
});
test('kept: saved when the app is hidden or closed', () => { assert.ok(PAGE.includes("document.addEventListener('visibilitychange', () => { if (document.hidden) webKeep(); }); addEventListener('pagehide', webKeep);")); });

// B ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
test('why the dry path is not there', () => {
  const why = (N, over) => { const L = log({ over }); L.env.N = N; return L.run('webWhyOff()'); };
  assert.equal(why(null), 'the native client file is not loaded');
  assert.equal(why(NAT(), { ncWantNative: () => false }), 'Classic picked by hand');
  assert.equal(why(NAT({ on: false, why: () => 'hello not answered' })), 'the native engine is off: hello not answered');
  assert.equal(why(NAT(), { RCD: { sync: {} } }), 'a pattern take needs the page');
  assert.equal(why(NAT(), { RCD: { sync: { nat: 1 } } }), '');
  assert.equal(why(NAT({ caps: {} })), 'the app shell is older (no dry notes)');
  assert.equal(why(NAT({ dryOk: () => false })), 'the native engine is down or has stopped answering');
});
test('why a pad was not sent: empty, range, live engine, a pad problem, no render, not in the engine', () => {
  const L = log(); L.env.N = NAT(); const w = c => L.run(c);
  assert.equal(w('webWhyDry(0, 1)'), 'the pad’s render is not in the engine'); assert.equal(w('webWhyDry(5, 1)'), 'the pad is empty'); assert.equal(w('webWhyDry(0, 1000)'), 'the note is out of range');
  L.env.cache[0] = null; assert.equal(w('webWhyDry(0, 1)'), 'the pad has no render yet');
  L.env.N.padProblem = 'pad memory full'; assert.equal(w('webWhyDry(0, 1)'), 'pad memory full');
  L.env.isLivePad = () => true; L.env.dryLiveC = () => L.env.N; assert.equal(w('webWhyDry(0, 1)'), 'the engine could not play this live pad');
});
test('why a preview with no track went to the page', () => {
  const L = log(); L.env.N = NAT(); const I = o => JSON.stringify(Object.assign({ pad: 0, slc: 0, sync: 0, ofs: 0 }, o)), w = (o, when = 0) => L.run(`webWhyDryPv(${I(o)}, ${when}, 1)`);
  L.env.kit.voices[0] = { engine: 'sf' }; assert.equal(w({ slc: 4 }), 'SoundFont pad with SLICES or SYNC'); L.env.N.dryFontOk = () => false; assert.equal(w({}), 'SoundFont pad: the engine has no preset yet');
  L.env.N.caps.dryFont = false; assert.equal(w({}), 'the app shell is older (no SoundFonts on dry notes)');
  L.env.kit.voices[0] = {}; L.env.isLivePad = () => true; assert.equal(w({ sync: 1 }), 'live engine with SLICES or SYNC'); assert.match(w({}), /^no live engine for this pad on dry notes/);
  L.env.isLivePad = () => false; L.env.N.noteOnOk = () => false; assert.equal(w({ sync: 2 }), 'a stretched SYNC note while the engine does not hold the song');
  assert.equal(w({}, 3), 'timed preview (no engine clock)'); L.env.pvBase = { f: 5 }; assert.equal(w({}, 3), 'the pad’s render is not in the engine');
  L.env.N.dryOk = () => false; assert.equal(w({}), 'the native engine is down or has stopped answering');
});
test('why a key on a track went to the page', () => {
  const L = log(); L.env.N = NAT(); const w = (o = {}, when = 0, hold = false) => L.run(`webWhyTrack(${JSON.stringify(Object.assign({ pad: 0, slc: 0, sync: 0, ofs: 0 }, o))}, ${when}, ${hold}, 2)`);
  assert.equal(w({}, 1), 'timed preview on a track'); assert.equal(w(), 'the engine did not take the note');
  L.env.N.noteChopOk = () => false; assert.match(w({ ofs: 9 }), /^the app shell is older \(no SLICES/);
  L.env.N.noteOnOk = p => p == null; assert.equal(w(), 'the pad’s render is not in the engine'); L.env.N.noteOnOk = () => false; assert.equal(w(), 'the engine does not hold this song');
  L.env.isLivePad = () => true; assert.equal(w({ slc: 4 }), 'live engine with SLICES/SYNC/OFFSET on a track'); L.env.N.livePadOk = () => false; assert.equal(w(), 'the engine is not live on that track');
  L.env.isLivePad = () => false; L.env.N.noteOnOk = () => true; L.env.N.noteChopOk = () => true; L.env.isSyn = () => true; L.env.N.noteFull = () => true; assert.equal(w({}, 0, true), 'no free track voice');
  L.env.N.caps.noteOn = false; assert.equal(w(), 'the app shell is older (no track notes)'); L.env.N.on = false; assert.match(w(), /^the native engine is off/);
});
test('why a plain sound went to the page, and why the song did', () => {
  const L = log(); L.env.N = NAT(); assert.equal(L.run('webWhyClip({})'), 'the engine could not take the sound'); assert.equal(L.run('webWhyClip({buf:{numberOfChannels:6}})'), 'more than two channels');
  L.env.N.caps.player = false; assert.equal(L.run('webWhyClip({})'), 'the app shell is older (no buffer player)');
  L.env.N.pageWhy = () => 'soundfont'; assert.equal(L.run('webWhySong({})'), 'soundfont'); L.env.N.on = false; L.env.N.why = () => 'no hello yet'; assert.equal(L.run('webWhySong({})'), 'no hello yet'); L.env.N = null; assert.equal(L.run('webWhySong({})'), 'the native client file is not loaded');
});

// C ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
const native = (p, r, lines) => Object.assign(p.env, { window: { thunderCore: {} }, pbLog: s => lines.push(s), hx: n => String(n).padStart(2, '0'), performance: { now: () => r.now } });
test('keys and pads: the page plays them the same, with and without the log; each says which pad and why', async () => {
  const run = async on => { const r = await D.up({ caps: { noteOn: true } }), lines = [], p = D.page(r, [D.V(), D.V(), D.V(), D.V()], new Set([3])); if (on) native(p, r, lines); p.P.play(0); p.P.play(3); p.P.playNote(1, 2); p.P.holdNote(3, 4); return { calls: p.log, lines }; };
  const a = await run(false), b = await run(true); assert.ok(a.calls.length > 8); assert.deepEqual(b.calls, a.calls); assert.deepEqual(a.lines, []);
  assert.deepEqual(b.lines, ['00', '03', '01'].map(n => `page audio: Synth page pad ${n} · the app shell is older (no dry notes)`));   // (pad 03 twice: counted, one line)
});
test('the engine did not get the pad in time: the line carries the client\'s reason; a key already let go says nothing; an Audition says so', async () => {
  const r = await D.up(), lines = [], p = D.page(r, [D.V(), D.V(), D.V(), D.V()], new Set([3])); native(p, r, lines); r.tc.put = () => new Promise(() => {}); r.cache[0] = r.mk(0.9); r.cache[3] = r.mk(0.9);
  vm.runInContext('webAud = true', p.env); p.P.play(0); vm.runInContext('webAud = false', p.env); p.P.releaseNote(p.P.holdNote(3, 7)); await r.go(700);
  assert.deepEqual(lines, ['page audio: Audition, pad 00 · its sound did not reach the engine in 600 ms']);
});
test('the five plain sounds: nothing while the engine plays them; refused: each says what it was and why; an older shell: the same calls as ever, five lines', async () => {
  const lines = []; globalThis.window = { thunderCore: {} }; globalThis.pbLog = s => lines.push(s);
  try {
    let r = await CLIP.up(), p = CLIP.page(r); await CLIP.ALL(p, p.P); assert.deepEqual(lines, []);
    for (const h of r.of('play')) r.emit('player.pos', { voice: h.voice, tag: h.tag, st: -1, rc: -5 });
    assert.deepEqual(lines.map(l => l.replace('page audio: ', '')).sort(), ['preset browser', 'sample browser', 'sample editor / take', 'sample editor note key', 'test tone'].map(w => w + ' · player.play: rc -5'));
    lines.length = 0; r = await CLIP.up({ caps: { noteDry: true } }); p = CLIP.page(r); await CLIP.ALL(p, p.P);
    assert.equal(lines.length, 5); for (const l of lines) assert.match(l, / · the app shell is older \(no buffer player\)$/);
    const calls = p.calls.slice(); delete globalThis.window; const q = CLIP.page(await CLIP.up({ caps: { noteDry: true } })); await CLIP.ALL(q, q.P); assert.deepEqual(q.calls, calls);
    lines.length = 0; globalThis.window = { thunderCore: {} }; const n = CLIP.page(null); n.P.audTestTone(); assert.deepEqual(lines, ['page audio: test tone · the native client file is not loaded']);
  } finally { delete globalThis.window; delete globalThis.pbLog; }
});
test('a preview that reaches the page\'s player: what (key, preview, track, instrument, pad) and why, then the same play', () => {
  const L = log(), played = []; L.env.N = NAT({ noteOnOk: () => false });
  Object.assign(L.env, { audioWake: 0, pvHoldN: 0, S: { insts: [{}, { pad: 2, tsp: 0, vol: 255, pan: 128 }] }, ctx: { currentTime: 1 }, rtInit: () => ({ pl: { play: e => played.push(e) } }), curve: () => 1, portOf: () => 0, ncHandNote: () => null, dryPreview: () => null });
  L.env.kit.voices[2] = {}; vm.runInContext(between('function preview(ii,', '// Let a held preview go'), L.env);
  L.env.preview(1, 48, -1, false, 0, false, 3); L.env.preview(1, 48, -1, false, 0, true, undefined, true);
  assert.equal(played.length, 2);
  assert.deepEqual(L.lines, ['page audio: preview on track 4, instrument 01 pad 02 · the engine does not hold this song', 'page audio: key, instrument 01 pad 02 · the pad has no render yet']);
});
test('the song, the metronome, the monitor, the measuring clicks, the …waves editor', () => {
  const line = PAGE.split('\n').find(l => l.startsWith("  if (!(o && o._warm)) webNote('the song'"));
  assert.ok(line); assert.ok(PAGE.indexOf("if (NCON() && NC().can(mode, o))") < PAGE.indexOf(line), 'after the native engine was not used');
  const L = log(); L.env.N = NAT({ pageWhy: o => o && o._nf ? 'soundfont' : 'Classic picked' }); const song = o => { L.env.o = o; L.run(line); };
  song({ _nf: true }); song({ _nf: true, _warm: true }); assert.deepEqual(L.lines, ['page audio: the song · soundfont']);
  const n = () => new Proxy({}, { get: (t, k) => k in t ? t[k] : (t[k] = k === 'gain' || k === 'frequency' ? n() : () => {}) });
  Object.assign(L.env, { ctx: { currentTime: 0, createOscillator: n, createGain: n }, master: {}, recS: { lvl: 50 }, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), met: { nodes: [] }, rcdSet: { mon: 1 } });
  vm.runInContext(between('function click(t, acc){', 'function metRun(s){') + between('function rcdMonSet(v){', '// Settings → MIDI'), L.env);
  L.env.RCD.mon = { gain: { cancelScheduledValues() {}, setValueAtTime() {} } };
  L.env.click(0, true); L.env.rcdMonSet(0); L.env.rcdMonSet();
  assert.deepEqual(L.lines.slice(1), ['page audio: metronome · the page plays the song', 'page audio: recorder monitor · the page plays the monitor']);
  assert.ok(PAGE.includes("  webNote('Measure clicks', 'latency measuring plays on the page');\n  for (let k = 0; k < n; k++){ const tc = t0 + k * MLT.PER,"));
  assert.ok(PAGE.includes("heard: () => webNote('…waves editor key', 'the editor plays its own engine')"));
  assert.match(H.read('waves/index.html'), /function engNote\(on, pitch, vel\)\{\n  if \(on && EMBED\) try \{ if \(TW\.heard\) TW\.heard\(\); \} catch \(e\) \{\}/);
  assert.ok(PAGE.includes('    webCtx(ctx);')); assert.ok(PAGE.includes('return head + nativeClockText() + PB.log.join(') && PAGE.includes('const web = webReport();'));
});

// D ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
test('the client hands its reason to `fail`, says why the page plays the song, and when a track\'s eight held keys are taken', async () => {
  let r = await D.up(); r.tc.put = () => new Promise(() => {}); r.cache[3] = r.mk(0.9); const why = []; r.NC.dryNote({ pad: 3, note: 48, vel: 1, release: 0, dur: 1, fail: w => why.push(w) }, r.api); await r.go(700);
  assert.deepEqual(why, ['its sound did not reach the engine in 600 ms']);
  assert.equal(r.NC.noteFull(0), false);
  assert.equal(r.NC.pageWhy({ page: true }), 'handed over to the page engine'); assert.equal(r.NC.pageWhy({ rz: 1 }), 'resuming on the page engine');
  r.host.aset.core = 'page'; assert.equal(r.NC.pageWhy({}), 'Classic picked (the Sequencer setting)');
});
