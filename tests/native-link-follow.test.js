// ABLETON LINK ON THE NATIVE ENGINE, page side (build 805; native #778, docs/port/LINK-FOLLOW-NOTES.md on `n1/link-engine`): with hello caps.linkFollow the page no longer blocks the native engine for Link, the client sends
// `link.follow {on}` while Link is on and the engine will play the song, and the page's own Link start / drift / stop work stands down while the engine follows. Without the cap: nothing is sent, the block stays.
// No browser: the client runs in a vm with a fake host and core (as native-clock-follow.test.js); the index.html hooks are pinned by source.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig({ caps } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0, linkWish = true, why = '';
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'desktop', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'desktop' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 805, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => why, prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false, linkOn: () => linkWish };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, emit, sent, fire, setLink: v => { linkWish = v; }, setBlocked: v => { why = v; }, setNow: v => { now = v; } };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
const lf = r => r.sent.filter(m => m.t === 'link.follow');
const clk = { f: 0, wallNs: 0, sr: 48000, outLat: 480 };
async function up(o) { const r = rig(o); r.states = []; r.begins = []; const hb = r.host.begin, hs = r.host.stopped; r.host.begin = (m, op, sq) => { r.begins.push({ m, op }); return hb(m, op, sq); }; r.host.stopped = () => { r.states.push('stopped'); hs(); };
  await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); return r; }

test('no caps.linkFollow: nothing is sent, the page keeps its block, linkFollowOk / linkFollowOn are false', async () => {
  const r = await up({ caps: {} });
  assert.equal(r.NC.linkFollowOk(), false); assert.equal(r.NC.linkFollowOn(), false); r.NC.linkFollowSync(); r.fire();
  assert.equal(lf(r).length, 0);
  const q = await up({ caps: { linkFollow: 1 } }); assert.equal(q.NC.linkFollowOk(), false, 'only a true cap');
  assert.equal(lf(q).length, 0);
});
test('caps.linkFollow, Link on, native wanted, the fit ok: on:true goes with the song loaded and STOPPED (no play needed); unchanged is not re-sent', async () => {
  const r = await up({ caps: { linkFollow: true } });
  assert.equal(r.NC.linkFollowOk(), true); assert.equal(r.sent.filter(m => m.t === 'play').length, 0);
  assert.deepEqual(lf(r), [{ t: 'link.follow', on: true }]); assert.equal(r.NC.linkFollowOn(), true);
  r.NC.linkFollowSync(); r.fire(); assert.equal(lf(r).length, 1);
});
test('Link off in Settings: on:false at once (linkFollowSync), on:true when it is switched back on', async () => {
  const r = await up({ caps: { linkFollow: true } });
  r.setLink(false); r.NC.linkFollowSync(); assert.deepEqual(lf(r).map(m => m.on), [true, false]); assert.equal(r.NC.linkFollowOn(), false);
  r.setLink(true); r.NC.linkFollowSync(); assert.deepEqual(lf(r).map(m => m.on), [true, false, true]);
});
test('Link never on: nothing is sent (the shell\'s own state stands)', async () => {
  const r = rig({ caps: { linkFollow: true } }); r.setLink(false); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush();
  assert.equal(lf(r).length, 0);
});
test('on:false when the Sequencer is switched to web, when the page needs the old engine for something else, and when the fit falls back', async () => {
  const r = await up({ caps: { linkFollow: true } });
  r.host.aset.core = 'page'; r.NC.linkFollowSync(); assert.deepEqual(lf(r).map(m => m.on), [true, false]);
  r.host.aset.core = 'native'; r.NC.linkFollowSync(); r.setBlocked('a pattern recording take needs the old engine'); r.NC.linkFollowSync();
  assert.deepEqual(lf(r).map(m => m.on), [true, false, true, false]);
  r.setBlocked(''); r.NC.linkFollowSync(); assert.equal(lf(r).length, 5);
  let ver = 1; r.host.songVer = () => ver; ver = 2; r.sb.thunderCore.ask = m => Promise.resolve(m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: false, reasons: ['notes-from'], warn: [] } : { t: 'reply' });
  r.NC.edit(); r.fire(); await flush(); r.fire(); await flush(); assert.equal(lf(r).pop().on, false);
});
test('engine down: the state is forgotten (on:false goes best effort, as for clock follow); engine up: on:true again with the fit', async () => {
  const r = await up({ caps: { linkFollow: true } });
  r.emit('engine', { up: false }); assert.equal(r.NC.linkFollowOn(), false);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire(); await flush(); r.fire(); await flush();
  assert.deepEqual(lf(r).map(m => m.on), [true, false, true]); assert.equal(r.NC.linkFollowOn(), true);
});
test('PLAY puts link.follow BEFORE play when the wish changed meanwhile', async () => {
  const r = await up({ caps: { linkFollow: true } }); r.setLink(false); r.NC.linkFollowSync(); r.setLink(true);
  r.NC.start('song', { row: 0 }); await flush();
  const iF = r.sent.map(m => m.t + (m.on != null ? ':' + m.on : '')).lastIndexOf('link.follow:true'), iP = r.sent.findIndex(m => m.t === 'play');
  assert.ok(iF >= 0 && iP > iF, 'follow on, then play: ' + r.sent.map(m => m.t).join(' '));
});
test('PLAY while a native run plays (Link follow on): NO stop before the new play (the core would stop the peers)', async () => {
  const r = await up({ caps: { linkFollow: true } }); r.NC.start('song', { row: 0 }); await flush(); assert.equal(r.sent.filter(m => m.t === 'play').length, 1);
  const at = r.sent.length; r.NC.start('song', { row: 0 }); await flush();
  const after = r.sent.slice(at); assert.equal(after.filter(m => m.t === 'stop').length, 0, 'no stop: ' + after.map(m => m.t).join(' ')); assert.equal(after.filter(m => m.t === 'play').length, 1);
});
test('a real STOP still sends stop under Link follow; PLAY from stopped and PLAY while playing WITHOUT follow keep the old hush / stop', async () => {
  const r = await up({ caps: { linkFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  const at = r.sent.length; r.NC.stop(); assert.equal(r.sent.slice(at).filter(m => m.t === 'stop').length, 1);
  const q = await up({ caps: { linkFollow: true } }); q.setLink(false); q.NC.linkFollowSync(); q.NC.start('song', { row: 0 }); await flush();
  const b = q.sent.length; q.NC.start('song', { row: 0 }); await flush(); assert.ok(q.sent.slice(b).filter(m => m.t === 'stop').length >= 1, 'no follow: a restart hushes as before');
  const s = await up({ caps: { linkFollow: true } }); s.NC.start('song', { row: 0 }); await flush(); s.NC.stop(); const c = s.sent.length; s.NC.start('song', { row: 0 }); await flush();
  assert.ok(s.sent.slice(c).filter(m => m.t === 'stop').length >= 1, 'from stopped: the hush for a run the page may not know about stays');
});
test('a PEER starts the core (state playing, no PLAY of ours): the page adopts it at the first pos row; a peer stop stops the page', async () => {
  const r = await up({ caps: { linkFollow: true } });
  r.emit('state', { state: 'playing', arg: 0 }); await flush(); assert.equal(r.begins.length, 0, 'waits for the row');
  r.emit('pos', { row: 0, step: 0 }); await flush(); assert.equal(r.begins.length, 1); assert.equal(r.begins[0].op._adopt, true);
  r.setNow(99999); r.emit('state', { state: 'stopped', arg: 0 }); assert.deepEqual(r.states, ['stopped']);
});
test('our own play / stop answers within 600 ms are not taken as a peer\'s; without follow the state events are ignored', async () => {
  const r = await up({ caps: { linkFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  r.emit('state', { state: 'stopped', arg: 0 }); r.emit('state', { state: 'playing', arg: 0 }); assert.deepEqual(r.states, []); assert.equal(r.begins.length, 1);
  const q = await up({ caps: {} }); q.emit('state', { state: 'playing', arg: 0 }); q.emit('pos', { row: 0, step: 0 }); await flush(); assert.equal(q.begins.length, 0);
});

// ---- the page hooks, by source ----------------------------------------------------------------------------------------------------
test('index.html: the block is lifted with the cap, host.linkOn, the helpers and the Link switch hook', () => {
  assert.match(PAGE, /lk && lk\.on && !ncLinkFollowOk\(\) \? 'Ableton Link needs the old engine'/);
  assert.match(PAGE, /const ncLinkFollowOk = \(\) => \{ try \{ const C = NCON\(\) && NC\(\); return !!\(C && C\.linkFollowOk && C\.linkFollowOk\(\)\); \}/);
  assert.match(PAGE, /const ncLinkFollowOn = \(\) => \{ try \{ const C = NCON\(\) && NC\(\); return !!\(C && C\.linkFollowOn && C\.linkFollowOn\(\)\); \}/);
  assert.match(PAGE, /linkOn:\(\) => !!\(lk && lk\.on\),/);
  assert.match(PAGE, /lkEnable\(aset\.link\); try \{ const C = NCON\(\) && NC\(\); if \(C && C\.linkFollowSync\) C\.linkFollowSync\(\); \}/);
});
test('index.html: while the engine follows the page does no Link start / stop / drift (lkFollows / lkNat); a restart is no STOP for the peers', () => {
  assert.match(PAGE, /const lkFollows = \(\) => !!\(lk && lk\.on && ncLinkFollowOn\(\) && !\(tp\.on && !tp\.nc\)\);/); assert.match(PAGE, /const lkNat = \(\) => lkFollows\(\) && !!tp\.nc;/);
  assert.match(PAGE, /if \(!aset\.linkSync \|\| mx\.slave \|\| !was \|\| lkFollows\(\)\) return;/);
  assert.match(PAGE, /function lkStopped\(\)\{ if \(lk\.on && aset\.linkSync && !lk\.peerStop && !lkNat\(\)\) lkCall/);
  assert.match(PAGE, /!lkLive\(\) \|\| !e \|\| !ctx \|\| lkNat\(\)\) return;/);
  assert.match(PAGE, /if \(lk\) lk\.restart = true; try \{ tStop\(true\); \} catch\(e\)\{ tpLog\('native PLAY: stop', e\); \} finally \{ if \(lk\) lk\.restart = false; \}/);
});
// the page functions themselves, cut out of index.html and run against a fake lk
function pageFns() {
  const grab = (re) => { const m = PAGE.match(re); assert.ok(m, 'found ' + re); return m[0]; };
  const src = [grab(/const lkFollows = [^\n]*/), grab(/const lkNat = [^\n]*/), grab(/function lkStopped\(\)\{[^\n]*/)].join('\n');
  const calls = [];
  const sb = { lk: { on: true, peerStop: false }, aset: { linkSync: true }, tp: { on: true, nc: true }, follow: true, calls, LINKAPI: { stop: () => calls.push('stop') }, ncLinkFollowOn: () => sb.follow, lkCall: (w, f) => f() };
  vm.createContext(sb); vm.runInContext(src, sb); return sb;
}
test('lkStopped: the old engine tells the peers, the native engine under follow does not (the core does)', () => {
  const sb = pageFns(); vm.runInContext('lkStopped()', sb); assert.deepEqual(sb.calls, [], 'native + follow: nothing');
  sb.follow = false; vm.runInContext('lkStopped()', sb); assert.deepEqual(sb.calls, ['stop'], 'follow off: as before');
  sb.follow = true; sb.tp.nc = false; vm.runInContext('lkStopped()', sb); assert.equal(sb.calls.length, 2, 'the page engine plays: it tells them');
});
test('lkFollows: false for a run of the page engine, true when stopped or on a native run (a peer start is the engine\'s)', () => {
  const sb = pageFns(); const f = () => vm.runInContext('lkFollows()', sb);
  assert.equal(f(), true); sb.tp.on = false; assert.equal(f(), true, 'stopped'); sb.tp.on = true; sb.tp.nc = false; assert.equal(f(), false, 'page engine playing'); sb.tp.nc = true; sb.follow = false; assert.equal(f(), false);
});
test('build 805 pins: BUILD, sw cache, CHANGES, client v=44 (since 806)', () => {
  const b = +PAGE.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 805); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.ok(/\[805, '11 Dec', \['Ableton Link can now run on the native engine/.test(PAGE));
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=46'") && H.read('sw.js').includes("'./thunder-core-client.js?v=46'"));
});

// build 809 (Fable review 14 Dec, F3): the page's own engine takes a PLAY while link.follow is on. With start / stop sync the page's own Link start would reach the core as a peer's start and both engines would play.
test('build 809: a PLAY the page\'s own engine takes sends on:false first, keeps it off while that engine plays, and on:true comes back once it has stopped', async () => {
  const r = await up({ caps: { linkFollow: true } }); let pagePlays = false; r.host.pagePlaying = () => pagePlays;
  assert.deepEqual(lf(r).map(m => m.on), [true]);
  assert.equal(r.NC.can('song', { _nf: true }), false); assert.deepEqual(lf(r).map(m => m.on), [true, false], 'off before the page engine starts'); assert.equal(r.NC.linkFollowOn(), false);
  pagePlays = true; r.NC.linkFollowSync(); r.NC.linkFollowSync(); assert.equal(lf(r).length, 2, 'stays off while the page engine plays');
  r.setNow(5000 + 60000); r.NC.linkFollowSync(); assert.equal(lf(r).length, 2, 'however long it plays');
  pagePlays = false; r.NC.linkFollowSync(); assert.deepEqual(lf(r).map(m => m.on), [true, false, true], 'the run ended: the engine follows again');
});
test('build 809: a page PLAY that never starts lets go after 3 s; a PLAY the native engine takes clears the hold at once', async () => {
  const r = await up({ caps: { linkFollow: true } }); r.host.pagePlaying = () => false;
  r.NC.can('song', { page: true }); assert.deepEqual(lf(r).map(m => m.on), [true, false]);
  r.setNow(5000 + 1000); r.NC.linkFollowSync(); assert.equal(lf(r).length, 2, 'inside the hold');
  r.setNow(5000 + 3100); r.NC.linkFollowSync(); assert.deepEqual(lf(r).map(m => m.on), [true, false, true]);
  r.NC.can('song', { page: true }); assert.equal(lf(r).pop().on, false);
  r.emit('clock', clk); assert.equal(r.NC.can('song', {}), true); r.NC.linkFollowSync(); assert.equal(lf(r).pop().on, true, 'a native PLAY: no hold');
});
test('build 809 pins: BUILD, sw cache, CHANGES, the host hook, client v=44', () => {
  const b = +PAGE.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 809); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.match(PAGE, /\[809, '14 Dec', \['Ableton Link in the desktop app/);
  assert.ok(PAGE.includes('pagePlaying:() => !!(tp.on && !tp.nc)'));
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=46'") && H.read('sw.js').includes("'./thunder-core-client.js?v=46'"));
});
