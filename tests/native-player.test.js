// THE BUFFER PLAYER (N4, build 913; hello caps.player; docs/port/NOTE-ON-BRIDGE.md "The buffer player" on `native`): the client (NC.clipPlay) against a fake shell that answers as the contract says, and the page's preset browser, sample
// browser, sample editor, take and test tone, cut out of index.html: on the engine with the cap, and call for call as in build 912 without it. The rig is tests/native-dry-note.test.js's own.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), PAGE = H.read('index.html');
const SRC = H.read('tests/native-dry-note.test.js');
const cut = (a, b) => SRC.slice(SRC.indexOf(a), SRC.indexOf(b, SRC.indexOf(a)));
const { rig, flush } = new Function('require', '__dirname', cut("const test = require('node:test')", "test('A: note.on with track -1") + '\nreturn {rig, flush};')(require, __dirname);
const CAPS = { noteDry: true, player: true }, CB = 16384;
async function up({ caps = CAPS, bin = true, auto = true } = {}) {
  const r = rig({ caps }); r.bins = []; r.auto = auto;
  if (bin) r.tc.bin = (m, b) => { const c = JSON.parse(JSON.stringify(m)); r.sent.push(c); r.bins.push({ m: c, f: new Float32Array(b.slice(0)) }); if (r.auto) setImmediate(() => r.ack(c)); };
  r.ack = (m, rc = 0) => r.emit('player.clip', { clip: m.clip, key: m.key, rc, o: m.o, n: m.n });
  r.P = () => r.sent.filter(m => /^player\./.test(m.t)); r.of = t => r.sent.filter(m => m.t === 'player.' + t);
  r.pos = (h, st, pos = h.p, inc = 1, f = Math.round(r.now * 48)) => r.emit('player.pos', { voice: h.voice, tag: h.tag, st, f, pos, inc });
  await r.NC.attach(r.host); r.clock(); await flush(); r.sent.length = 0; return r; }
const wave = (n, k = 1) => Float32Array.from({ length: n }, (_, i) => Math.fround(Math.sin(i * k) * 0.5));
const S = o => Object.assign({ L: wave(40000), sr: 48000, voice: 'smb', group: 'smb' }, o);

test('no cap, a shell with no bin(), the engine down, Classic picked: null, nothing sent', async () => {
  let r = await up({ caps: { noteDry: true } }); assert.equal(r.NC.clipPlay(S()), null); r = await up({ bin: false }); assert.equal(r.NC.clipPlay(S()), null); assert.equal(r.NC.clipOk(), false);
  r = await up(); r.host.aset.core = 'page'; assert.equal(r.NC.clipPlay(S()), null); r.host.aset.core = 'native'; r.emit('engine', { up: false }); assert.equal(r.NC.clipPlay(S()), null); assert.deepEqual(r.P(), []); });
test('open, a small first chunk, play, the rest: every sample once, two chunks on their way at most; `t` is the first key', async () => {
  const r = await up({ auto: false }), L = wave(400000), R = wave(400000, 0.3), h = r.NC.clipPlay(S({ L, R, nolim: true })); assert.ok(h);
  assert.deepEqual(r.P().map(m => m.t), ['player.open', 'player.data', 'player.data', 'player.play']); const { key } = r.P()[0];
  assert.deepEqual(r.P()[0], { t: 'player.open', clip: 0, key, ch: 2, frames: 400000, sr: 48000 }); assert.deepEqual(r.P()[1], { t: 'player.data', clip: 0, key, o: 0, n: 2 * CB });
  assert.deepEqual(r.of('play')[0], { t: 'player.play', voice: 1, clip: 0, tag: h.tag, from: 0, to: 400000, pos: 0, rate: 1, gain: 1, flags: 2 }); for (const m of r.P()) assert.match(JSON.stringify(m), /^\{"t":"player\./);
  for (let i = 0; i < r.bins.length; i++) { assert.ok(i + 2 >= r.bins.length); r.ack(r.bins[i].m); }
  const a = new Float32Array(400000), b = new Float32Array(400000); let n = 0; for (const { m, f } of r.bins) { assert.equal(f.length, m.n * 2); assert.equal(m.o % CB, 0); assert.ok(m.n <= 262144); a.set(f.subarray(0, m.n), m.o); b.set(f.subarray(m.n), m.o); n += m.n; }
  assert.equal(n, 400000); assert.deepEqual(a, L); assert.deepEqual(b, R); assert.equal(r.NC.clipStats().fly, 0); });
test('a selection sends only its own blocks, from the play position on; the same sound again sends only the play; a seek takes the voice over', async () => {
  const r = await up(), L = wave(1000000); let e = 0; const h = r.NC.clipPlay(S({ L, voice: 'rcd', from: 500000, to: 700000, pos: 650000, ended: () => e++ })); await flush(); await flush();
  const o = r.bins.map(x => x.m.o); assert.equal(o[0], Math.floor(650000 / CB) * CB); assert.equal(Math.min(...o), Math.floor(500000 / CB) * CB); assert.ok(Math.max(...r.bins.map(x => x.m.o + x.m.n)) < 700000 + CB); r.pos(h, 1); r.sent.length = 0;
  const g = r.NC.clipPlay(S({ L, voice: 'rcd', from: 500000, to: 700000, pos: 510000 })); assert.deepEqual(r.P().map(m => m.t), ['player.play']); assert.equal(e, 1); assert.equal(g.voice, h.voice); r.pos(h, 0); assert.equal(g.over, false, 'an old tag is not this one'); });
test('stop: the voice, once, and nothing more is sent of the sound; ended once', async () => {
  const r = await up({ auto: false }); let e = 0; const h = r.NC.clipPlay(S({ L: wave(2000000), ended: () => e++ })); h.stop(); h.stop(0.03); assert.deepEqual(r.of('stop'), [{ t: 'player.stop', voices: 2, fade: 0.005 }]); assert.equal(e, 1); const n = r.bins.length; for (const x of r.bins.slice()) r.ack(x.m); await flush(); assert.equal(r.bins.length, n); });
test('refused (open, a chunk, the play) or never started: the page plays it, once; busy: the chunk goes again', async () => {
  for (const how of ['open', 'data', 'play', 'late']) { const r = await up({ auto: how !== 'data' }); let f = 0, e = 0; const h = r.NC.clipPlay(S({ fail: () => f++, ended: () => e++ })), k = r.of('open')[0];
    if (how === 'open') r.ack({ clip: k.clip, key: k.key }, -4); if (how === 'data') r.ack(r.bins[0].m, -1); if (how === 'play') r.emit('player.pos', { voice: h.voice, tag: h.tag, st: -1, rc: -1 }); if (how === 'late') await r.go(1100);
    assert.deepEqual([f, e], [1, 0], how); r.pos(h, 0); await r.go(5000); assert.deepEqual([f, e], [1, 0], how); if (how === 'late') assert.equal(r.of('stop').length, 1); }
  const r = await up({ auto: false }); let f = 0; r.NC.clipPlay(S({ fail: () => f++ })); const n = r.bins.length; for (const x of r.bins.slice()) r.ack(x.m, -8); await r.go(50); assert.ok(r.bins.length > n); assert.equal(f, 0); });
test('a chunk that is never answered is sent again', async () => { const r = await up({ auto: false }); const h = r.NC.clipPlay(S({ L: wave(300000) })); r.pos(h, 1); r.pos(h, 2, 60000); const n = r.bins.length; await r.go(4500); assert.ok(r.bins.length > n); assert.equal(r.bins[n].m.o, 3 * CB); });
test('the play line: the frame heard now on the engine\'s clock, output delay in, the song master\'s delay out; waiting holds it; it never leaves the range', async () => {
  const r = await up(), h = r.NC.clipPlay(S({ L: wave(480000), sr: 24000, from: 1000, to: 200000 })); assert.equal(h.pos(), 1000);
  r.emit('clock', { f: Math.round(r.now * 48), wallNs: r.now * 1e6, sr: 48000, outLat: 480, fxLat: 5000 }); const f0 = Math.round(r.now * 48) + 144; r.pos(h, 1, 1000, 0.5, f0); assert.equal(h.pos(), 1000, 'not heard yet');
  await r.go(1000); r.emit('clock', { f: Math.round(r.now * 48), wallNs: r.now * 1e6, sr: 48000, outLat: 480, fxLat: 5000 }); assert.ok(Math.abs(h.pos() - (1000 + 0.5 * (48000 - 144 - 480))) < 1, String(h.pos()));
  r.pos(h, 2, 30000, 0.5); assert.equal(h.pos(), 30000); r.pos(h, 1, 199990, 0.5, 0); assert.equal(h.pos(), 200000); });
test('ended: said by the engine; an end that is never said; a rebuilt engine; and then it all goes again', async () => {
  const r = await up(); let e = 0; const o = S({ ended: () => e++ }); let h = r.NC.clipPlay(o); r.pos(h, 1); r.pos(h, 0); assert.equal(e, 1); h = r.NC.clipPlay(o); r.pos(h, 1); await r.go(5000); assert.equal(e, 2);
  h = r.NC.clipPlay(o); r.pos(h, 1); r.emit('engine', { up: false }); assert.equal(e, 3); assert.equal(h.over, true); r.emit('engine', { up: true, sr: 48000 }); r.clock(); r.sent.length = 0; assert.ok(r.NC.clipPlay(o)); assert.deepEqual(r.P().slice(0, 2).map(m => m.t), ['player.open', 'player.data']); });
test('memory: over the budget goes to the page; the clip used longest ago makes room, never the sounding one; closed with its window, or 30 s after its last sound', async () => {
  const r = await up({ auto: false }), big = n => ({ length: n, subarray: (a, b) => new Float32Array(b - a) }); assert.equal(r.NC.clipPlay(S({ L: big(67108865) })), null); assert.deepEqual(r.P(), []);
  const a = r.NC.clipPlay(S({ L: big(28800000), R: big(28800000), sr: 96000, voice: 'rcd', group: 'rcd' })); a.stop(); await r.go(10); const b = r.NC.clipPlay(S({ L: big(10000000), voice: 'pre', group: 'pre' })); assert.deepEqual(r.of('close').map(m => m.clip), [a.c.i]); assert.ok(b);
  for (let i = 0; i < 9; i++) { await r.go(5); r.NC.clipPlay(S({ L: big(100) })); } assert.ok(r.of('close').every(m => m.clip !== b.c.i || r.of('close').indexOf(m) === 0)); assert.equal(b.over, false); assert.ok(r.NC.clipStats().open <= 8);
  r.NC.clipDrop('smb'); assert.equal(r.NC.clipStats().open, 1); b.stop(); await r.go(70000); assert.equal(r.NC.clipStats().open, 0); });
test('a page that was blocked waits for the engine\'s next clock instead of playing the sound itself; nothing to wait for: null', async () => { const r = await up(); assert.equal(r.NC.clipSoon(), null); const real = r.host.now; r.host.now = () => real() + 3000; assert.equal(r.NC.clipOk(), false); const w = r.NC.clipSoon(); assert.ok(w); r.clock(); let d = false; w.then(() => d = true); await r.go(40); assert.equal(d, true); assert.equal(r.NC.clipOk(), true); r.emit('engine', { up: false }); assert.equal(r.NC.clipSoon(), null); });
test('keys: twelve voices of their own, the oldest gives way', async () => { const r = await up(), L = wave(40000), hs = []; for (let i = 0; i < 13; i++) hs.push(r.NC.clipPlay(S({ L, voice: 'key', rate: 1 + i / 12 }))); assert.deepEqual(hs.map(h => h.voice), [4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 4]); assert.equal(hs[0].over, true); assert.equal(r.of('open').length, 1); });

// the page ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
const between = (a, b) => { const i = PAGE.indexOf(a), j = PAGE.indexOf(b, i); assert.ok(i > 0 && j > i, a); return PAGE.slice(i, j); };
function page(r) {
  const calls = [], node = k => new Proxy({}, { get: (t, p) => p in t ? t[p] : p === 'n' || p === 'clip' ? undefined : p === 'gain' || p === 'playbackRate' || p === 'frequency' ? node(k + '.' + p) : (...a) => { calls.push(k + '.' + p + '(' + a.map(x => typeof x === 'number' ? +x.toFixed(4) : x && x.n || typeof x).join(',') + ')'); }, set: (t, p, v) => { t[p] = v; if (typeof v !== 'function') calls.push(k + '.' + p + '=' + (typeof v === 'number' ? +v.toFixed(4) : v && v.n)); return true; } });
  const ctx = { currentTime: 1, createBufferSource: () => node('src'), createGain: () => node('g'), createOscillator: () => node('osc'), createBuffer: (c, n, sr) => ({ n: `buf${c}x${n}@${sr}`, numberOfChannels: c, length: n, sampleRate: sr, copyToChannel() {} }) };
  const S_ = { limiter: true }, RCD = { take: null, sel: null, cursor: 0, ui: {}, kv: null };
  const env = { audio() {}, ctx, master: { n: 'master' }, S: S_, NC: () => r && r.NC, NCON: () => !!(r && r.NC.on), RCD, tpLog(a, e) { throw e || new Error(a); }, performance: { now: () => 1 }, rcdUi() {}, rcdDrawWave() {}, requestAnimationFrame() {}, setTimeout: () => 0, audStatus() {}, isSyn: () => false, padSR: () => 48000, renderAsync: async () => ({ data: wave(9000), data2: wave(9000, 2) }), renderVoice() {}, cur: 0, toast() {}, toastErr: m => { throw new Error(m); }, clamp: (x, a, b) => Math.min(b, Math.max(a, x)),
    rcdRange: () => RCD.sel || [0, RCD.take.data.length], SMB: { prev: null, sel: 0, ui: {} }, smbRows: () => [{ name: 'a' }], smbOpen: async () => ({ buf: env.sbuf }), $: () => ({ addEventListener() {} }), dryLast: 0, Float32Array, Object, Map, Math, isFinite };
  const L = wave(30000), R = wave(30000, 3); env.sbuf = Object.assign(ctx.createBuffer(2, 30000, 48000), { getChannelData: c => c ? R : L });
  const code = between('function dryC(){', 'function dryLvl(){').replace(/function dryLiveV[^]*?(?=\/\* A PLAIN SOUND)/, '') + between('let pbOpen = null, pbPreview = null;', '/* ENGINE-AWARE PRESETS') + between('let audToneBuf = null;', "$('audLvl').addEventListener('input'") + between('function smbStop(){', 'async function smbLoad(') + between('let rcdPrev = null;', 'function rcdMeter(){') + between('function rcdKeyOn(', 'function rcdKeysOff(){') + between('function stBuf(ac', '\n');
  const P = new Function(...Object.keys(env), code + '\nreturn {previewVoice, stopPreview, smbAudition, smbStop, rcdPlay, rcdKeyOn, rcdKeyOff, audTestTone, audTone, prev:() => rcdPrev, pre:() => pbPreview};')(...Object.values(env)); return { P, env, calls }; }
const ALL = async (p, P) => { p.env.RCD.take = { data: wave(50000), data2: null, sr: 44100 }; await P.previewVoice({}); await P.smbAudition(0); P.rcdPlay(); P.rcdKeyOn('KeyA', 60); P.audTestTone(); };
test('with the cap all five go to the engine and the page starts no source; each on its own voice', async () => {
  const r = await up(), p = page(r); await ALL(p, p.P); assert.deepEqual(p.calls, []); assert.deepEqual(r.of('play').map(m => [m.voice, m.to, m.rate, m.flags]), [[0, 9000, 1, 0], [1, 30000, 1, 0], [2, 50000, 1, 0], [4, 50000, 2, 0], [3, 24000, 1, 0]]); assert.deepEqual(r.of('open').map(m => [m.ch, m.sr]), [[2, 48000], [2, 48000], [1, 44100], [1, 48000]]);
  p.P.rcdKeyOff('KeyA'); assert.deepEqual(r.of('stop').pop(), { t: 'player.stop', voices: 16, fade: 0.03 }); const h = p.P.prev(); r.pos(h, 1); r.pos(h, 0); assert.equal(p.P.prev(), null); p.P.smbStop(); assert.equal(p.env.SMB.prev, null); p.P.stopPreview(); assert.equal(p.P.pre(), null); });
test('the editor plays its selection or from the cursor, inside the whole take: a second play sends no data', async () => {
  const r = await up(), p = page(r); p.env.RCD.take = { data: wave(50000), sr: 48000 }; p.env.RCD.cursor = 1234; p.P.rcdPlay(); p.P.rcdPlay(); assert.equal(p.P.prev(), null); await flush(); const n = r.bins.length; p.env.RCD.sel = [20000, 30000]; p.P.rcdPlay(); await flush(); assert.equal(r.bins.length, n); assert.deepEqual(r.of('play').map(m => [m.from, m.to, m.pos]), [[1234, 50000, 1234], [20000, 30000, 20000]]); });
test('the limiter off in the song: off here too', async () => { const r = await up(), p = page(r); p.env.S.limiter = false; p.P.audTestTone(); assert.equal(r.of('play')[0].flags, 2); });
test('refused: the page plays each once', async () => { const r = await up(), p = page(r); await ALL(p, p.P); assert.deepEqual(p.calls, []); for (const h of r.of('play')) r.emit('player.pos', { voice: h.voice, tag: h.tag, st: -1, rc: -5 }); assert.equal(p.calls.filter(c => /^(src|osc)\.start/.test(c)).length, 5); });
test('the test tone as samples is the oscillator\'s: level, pitch, length', () => { const p = page(null), T = p.P.audTone(48000); assert.equal(T.L.length, 24000); assert.equal(p.P.audTone(48000), T); let pk = 0, z = 0; for (let i = 0; i < T.L.length; i++) { pk = Math.max(pk, Math.abs(T.L[i])); if (i && T.L[i - 1] < 0 && T.L[i] >= 0) z++; } assert.ok(pk > 0.33 && pk <= 0.35); assert.ok(Math.abs(z - 261) <= 1, String(z)); assert.ok(Math.abs(T.L[23999]) < 0.0006); });
test('the web app, and an older shell: the same Web Audio calls as build 912', async () => {
  const W = ['src.buffer=buf2x9000@48000', 'src.connect(master)', 'src.start()', 'src.buffer=buf2x30000@48000', 'src.connect(master)', 'src.start()', 'src.buffer=buf1x50000@44100', 'src.connect(master)', 'src.start()',
    'src.buffer=buf1x50000@44100', 'src.playbackRate.value=2', 'g.gain.setValueAtTime(0,1)', 'g.gain.linearRampToValueAtTime(1,1.003)', 'src.connect(object)', 'g.connect(master)', 'src.start(1)',
    'osc.frequency.value=523.25', 'g.gain.setValueAtTime(0,1.02)', 'g.gain.linearRampToValueAtTime(0.35,1.03)', 'g.gain.exponentialRampToValueAtTime(0.0005,1.47)', 'osc.connect(object)', 'g.connect(master)', 'osc.start(1.02)', 'osc.stop(1.52)'];
  for (const r of [null, await up({ caps: { noteDry: true } })]) { const p = page(r); await ALL(p, p.P); assert.deepEqual(p.calls.filter(c => !/^src\.(t0|a|b)=/.test(c)), W); if (r) assert.deepEqual(r.P(), []); } });
