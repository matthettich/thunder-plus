// PC5 of the native page client (docs/port/N2-PAGE-CLIENT.md 4.7): the playhead on the native engine. No browser: the client runs in a vm with a fake host and a fake core;
// the page's own pieces (ncSongHost.row, frame()'s drain of tp.q) are cut out of index.html as it ships and run against a fake tp.
// Covers: rows events become tp.q items with due times from the clock map (wall(f) + offset + output latency); a pair with wallNs 0 is ignored (rows wait for the first good pair);
// an event due in the future is not shown early; duplicates and out-of-order steps; stop clears; a page run (no native PLAY) is untouched.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), src = H.read('index.html');

// ---- the page's pieces, as shipped -----------------------------------------------------------------------------------------------------
const ROW = (src.match(/\n  row:it => \{[^\n]*\n/) || [])[0]; assert.ok(ROW, 'ncSongHost.row not found');
const i0 = src.indexOf('    while (tp.q.length && tp.q[0].t <= hear){'), i1 = src.indexOf('\n    if (!tp.nc && !tp.seq.alive()', i0);
assert.ok(i0 > 0 && i1 > i0, 'the drain loop not found');
const DRAIN = src.slice(i0, i1);
function page() {   // a fake page: tp, the row hook as shipped, the drain as shipped (hear given by the test)
  const sb = { performance: { now: () => 0 }, document: { hidden: false }, view: 'tracker', NT: 32, MT: 32, Array, rec: { on: false }, RCD: { sync: null }, rcdStep() { throw new Error('rcdStep with no PATTERN take') }, recHistNat() { throw new Error('REC is off: not called'); }, tp: { on: true, nc: true, q: [], pos: null, mode: 'song', hiRow: null, loopV: '', row0: 0, t0: 0, lenTot: null }, sndKeep() {}, noteStep() {}, hear: 0 };
  vm.createContext(sb);
  vm.runInContext('const host = {' + ROW.replace(/,\s*$/, '') + '};\nfunction drain(){ let ch = false;\n' + DRAIN + '\nreturn ch; }', sb);
  return sb;
}

// ---- the client against a fake core ----------------------------------------------------------------------------------------------------
function rig({ S } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true }, sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = S || { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  const pg = page(), rows = [], tp = pg.tp;
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 708, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o, seq) => { tp.on = true; tp.nc = true; tp.q = []; tp.pos = null; tp.seq = seq; return o || {}; }, fallback() {}, stopped() { tp.on = false; tp.nc = false; tp.q = []; tp.pos = null; },
    row: it => { rows.push(it); vm.runInContext('host.row(it)', Object.assign(pg, { it })); } };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  return { sb, NC: sb.__thunderClient, host, emit, sent, rows, pg, tp, song, handlers, setNow: v => { now = v; }, get now() { return now; } };
}
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await new Promise(x => setImmediate(x)); return r; }
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
async function playing(o) { const r = await up(o); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); r.NC.start('song', { row: 0 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); return r; }
const ev = (f, evs) => ({ f, evs });
const E = (tr, row, step, phrase = 0, cr = 0) => ({ tr, row, cr, step, phrase });

test('a rows event becomes a tp.q item {t, pos[], bpm, tks, line}: t = wall(f) + offset + output latency, in seconds on the page clock', async () => {
  const r = await playing();
  // clock pair (48000, 100e9 ns) arrived at page time 5000 ms: offset = 5000 - 100000 = -95000 ms. Step f = 48000 + 4800 (0.1 s later): wall 100.1 s; heard 480 frames (10 ms) after
  r.emit('pos', { f: 50000, row: 0, step: 0, cr: 0, bpm: 90 });
  r.emit('rows', ev(52800, [E(0, 0, 4, 2), E(2, 0, 4, 7, 1), E(32, 0, 0, -1)]));
  assert.equal(r.rows.length, 1); const it = r.rows[0];
  assert.ok(Math.abs(it.t - (5000 + 100 + 10) / 1000) < 1e-9, 'due ' + it.t);
  assert.equal(it.bpm, 90); assert.equal(it.tks, 6); assert.ok(Math.abs(it.line - 60 / 90 / 4) < 1e-12);
  assert.equal(it.pos.length, 33); assert.equal(it.pos[1], null);
  assert.deepEqual(JSON.parse(JSON.stringify(it.pos[0])), { row: 0, cr: 0, step: 4, sect: 3, phrase: 2 });
  assert.deepEqual(JSON.parse(JSON.stringify(it.pos[2])), { row: 0, cr: 1, step: 4, sect: 5, phrase: 7 }, 'sect comes from the song grid');
  assert.equal(it.pos[32].phrase, -1); assert.equal(it.pos[32].sect, -1, 'master column: its grid cell is empty');
  assert.deepEqual(r.pg.tp.q.map(x => x.t), [it.t], 'the page queue holds it');
});
test('t = wall + offset + (outLat + fxLat) / sr: the core\'s own delay (master chain + PDC) moves rows and note flashes together; an older shell without fxLat is unchanged', async () => {
  const r = await playing();
  r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480, fxLat: 2400 });   // 50 ms of master look-ahead
  r.emit('rows', ev(52800, [E(0, 0, 4)]));
  assert.ok(Math.abs(r.rows[0].t - (5000 + 100 + 10 + 50) / 1000) < 1e-9, 'due ' + r.rows[0].t);
  r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 });   // no fxLat: 0
  r.emit('rows', ev(57600, [E(0, 0, 8)]));
  assert.ok(Math.abs(r.rows[1].t - (5000 + 200 + 10) / 1000) < 1e-9, 'due ' + r.rows[1].t);
});
test('nowNs (the shell clock at the event) sets the offset when present: a wallNs ahead of now by the ring depth does not make the rows early', async () => {
  const r = await playing();   // first pairs: wallNs 100e9 at page time 5000
  r.setNow(5100); r.emit('clock', { f: 60000, wallNs: 100.3e9, sr: 48000, outLat: 480, nowNs: 100.1e9 });   // wallNs is 200 ms ahead of the shell's now
  // offset from nowNs: 5100 - 100100 = -95000 (same as before); from wallNs it would be -95200 and every row 200 ms early
  r.emit('rows', ev(60000, [E(0, 0, 0)]));
  assert.ok(Math.abs(r.rows[0].t - (100300 - 95000 + 10) / 1000) < 1e-9, 'due ' + r.rows[0].t);
});
test('the offset is a lower envelope: a late clock event does not move it, a quicker one does', async () => {
  const r = await playing();
  r.setNow(6600); r.emit('clock', { f: 96000, wallNs: 101e9, sr: 48000, outLat: 480 });   // this one arrived 600 ms later than the first pair's spacing says: the offset stays (it lets up 0.16 ms in 1.6 s)
  r.emit('rows', ev(96000, [E(0, 0, 0)])); assert.ok(Math.abs(r.rows[0].t - (101000 - 95000 + 10) / 1000) < 1e-3, 'due ' + r.rows[0].t);
  r.setNow(6900); r.emit('clock', { f: 144000, wallNs: 102e9, sr: 48000, outLat: 480 });   // 6900 - 102000 = -95100 < -95000: the offset drops 100 ms at once
  r.emit('rows', ev(144000, [E(0, 0, 0)])); assert.ok(Math.abs(r.rows[1].t - (102000 - 95100 + 10) / 1000) < 1e-9);
});
test('a clock pair with wallNs 0 is ignored; rows before the first good pair wait for it, then go out with their frames', async () => {
  const r = await up();   // the only clock so far has wallNs 0
  r.NC.start('song', { row: 0 }); await flush();
  r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 });
  r.emit('rows', ev(1000, [E(0, 0, 0)])); r.emit('rows', ev(5800, [E(0, 0, 1)]));
  assert.equal(r.rows.length, 0, 'no map yet: nothing is shown');
  r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); assert.equal(r.rows.length, 0);
  r.emit('clock', { f: 4800, wallNs: 50e9, sr: 48000, outLat: 480 });   // arrived at 5000: offset -45000
  assert.equal(r.rows.length, 2);
  assert.ok(Math.abs(r.rows[0].t - (50000 + (1000 - 4800) / 48 + (-45000) + 10) / 1000) < 1e-9, 'a frame before the pair is extrapolated back');
  assert.ok(Math.abs(r.rows[1].t - (50000 + (5800 - 4800) / 48 - 45000 + 10) / 1000) < 1e-9);
  assert.ok(r.rows[1].t > r.rows[0].t);
});
test('an event due in the future is not shown early: the page drains it only when the page clock passes its t', async () => {
  const r = await playing();
  r.emit('rows', ev(48000 + 24000, [E(0, 0, 8)]));   // half a second ahead of the pair
  const t = r.rows[0].t, pg = r.pg;
  assert.ok(t * 1000 > r.now, 'due after now');
  vm.runInContext('hear = ' + (r.now / 1000) + '; drain()', pg);
  assert.equal(pg.tp.q.length, 1); assert.equal(pg.tp.pos, null, 'not shown at arrival');
  vm.runInContext('hear = ' + (t - 0.001) + '; drain()', pg); assert.equal(pg.tp.q.length, 1);
  assert.equal(vm.runInContext('hear = ' + t + '; drain()', pg), true); assert.equal(pg.tp.q.length, 0);
  assert.equal(pg.tp.pos[0].step, 8); assert.equal(pg.tp.st, t); assert.equal(pg.tp.bpm, 120);
});
test('the drain on a native run does not touch row0 / t0 (the header countdown owns them); a page run still does', async () => {
  const r = await playing(); const pg = r.pg;
  r.emit('rows', ev(48000, [E(0, 2, 0)])); r.emit('rows', ev(49000, [E(0, 3, 0)]));
  vm.runInContext('hear = 1e9; drain()', pg); assert.equal(pg.tp.row0, 0); assert.equal(pg.tp.hiRow, 3);
  pg.tp.nc = false; pg.tp.q.push({ t: 0, pos: [{ row: 5, step: 0, phrase: 0, cr: 0, sect: 0 }], bpm: 120, tks: 6, line: 0.125 }); vm.runInContext('hear = 1e9; drain()', pg); assert.equal(pg.tp.row0, 5, 'the page engines: unchanged');
});
test('duplicates are dropped and out-of-order steps are kept in time order', async () => {
  const r = await playing();
  r.emit('rows', ev(60000, [E(0, 0, 2)])); r.emit('rows', ev(60000, [E(0, 0, 2)])); assert.equal(r.rows.length, 1, 'the same frame twice: once');
  r.emit('rows', ev(54000, [E(0, 0, 1)])); r.emit('rows', ev(57000, [E(0, 0, 1)]));
  assert.deepEqual(r.pg.tp.q.map(x => x.t).slice(), r.pg.tp.q.map(x => x.t).slice().sort((a, b) => a - b), 'sorted by due time');
  assert.equal(r.pg.tp.q.length, 3);
});
test('PLAY, stop and a stopped engine: rows are not handed over outside a native PLAY; stop and the page clearing tp.q leave nothing', async () => {
  const r = await up(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 });
  r.emit('rows', ev(50000, [E(0, 0, 0)])); assert.equal(r.rows.length, 0, 'no PLAY sent: no item');
  r.NC.start('song', { row: 0 }); await flush(); r.emit('rows', ev(50000, [E(0, 0, 0)])); assert.equal(r.rows.length, 1);
  r.NC.stop(); r.host.stopped(); assert.equal(r.pg.tp.q.length, 0); assert.equal(r.pg.tp.pos, null);
  r.emit('rows', ev(52000, [E(0, 0, 1)])); assert.equal(r.rows.length, 1, 'after STOP a late rows event is dropped');
  r.NC.start('song', { row: 0 }); await flush(); r.emit('rows', ev(50000, [E(0, 0, 0)])); assert.equal(r.rows.length, 2, 'a new PLAY starts the repeat list again');
});
test('the shell stopping (song ran out), an engine restart and a lost device end the items; the page hook ignores items with tp.nc off', async () => {
  const r = await playing(); r.emit('rows', ev(50000, [E(0, 0, 0)])); assert.equal(r.rows.length, 1);
  r.emit('state', { state: 'stopped', arg: 1, f: 60000 }); r.emit('rows', ev(52000, [E(0, 0, 1)])); assert.equal(r.rows.length, 1);
  const r2 = await playing(); r2.emit('engine', { up: false }); r2.emit('rows', ev(50000, [E(0, 0, 0)])); assert.equal(r2.rows.length, 0);
  const pg = page(); pg.tp.nc = false; vm.runInContext('host.row({t: 1, pos: []})', pg); assert.equal(pg.tp.q.length, 0, 'tp.nc off: the hook does nothing');
});
test('a page run is untouched: without a native engine the client registers nothing and the hook, drain and queue are the page engines\'', async () => {
  const r = rig(); const tc = r.sb.thunderCore;
  tc.ask = () => Promise.reject(new Error('no shell')); await r.NC.attach(r.host); await flush();
  assert.equal(r.NC.on, false); for (const k of ['rows', 'clock', 'pos']) assert.equal((r.handlers[k] || []).length, 0, 'switched off: no ' + k + ' handler');
  r.emit('rows', ev(1, [E(0, 0, 0)])); assert.equal(r.rows.length, 0);
  assert.match(src, /if \(tp\.on && \(ctx \|\| tp\.nc\)\)\{/); assert.match(src, /const hear = tp\.nc \? performance\.now\(\) \/ 1000 - phOff \/ 1000 : ctx\.currentTime \+ 0\.01 - heardLat\(\) - moFxLat\(\) - phOff \/ 1000;/);
  assert.match(src, /if \(!tp\.nc && !tp\.seq\.alive\(\) && !tp\.q\.length && ctx\.currentTime > tp\.seq\.time \+ 0\.3\) tStop\(\);/);
  assert.match(src, /if \(!tp\.nc && \(\(tp\.hiRow != null && mx !== tp\.hiRow\)/);
  assert.match(src, /el = \(tp\.nc \? performance\.now\(\) \/ 1000 : ctx\.currentTime\) - tp\.st;/);
  assert.equal((src.match(/tp\.q\.push\(/g) || []).length, 3, 'the page engines still push their own three; PC5 adds no push to them');
});
test('keeping the old countdown handler and the build bookkeeping', () => {
  assert.match(CLIENT, /on\('pos', function \(m\) \{ if \(playSent && host\.pos\)/);
  assert.match(src, /const BUILD = \d+;/); assert.match(H.read('sw.js'), /thunderplus-v\d+/);   // (a pin on one number went stale with every build)
});
test('CPU meter (build 717): every clock event with a numeric load reaches host.cpuIn; a host without the hook, a throwing hook and a missing load are all harmless', async () => {
  const r = await up(); const got = []; r.host.cpuIn = l => got.push(l);
  r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480, load: 0.25 }); r.emit('clock', { f: 96000, wallNs: 101e9, sr: 48000, outLat: 480 });
  assert.deepEqual(got, [0.25], 'only the event that carries a number');
  r.host.cpuIn = () => { throw new Error('x'); }; r.emit('clock', { f: 144000, wallNs: 102e9, sr: 48000, outLat: 480, load: 0.5 });
  delete r.host.cpuIn; r.emit('clock', { f: 192000, wallNs: 103e9, sr: 48000, outLat: 480, load: 0.5 });
});
test('CPU meter (build 717): the page hook eases the load, and ncCpu() answers only for a playing native run', () => {
  const HK = (src.match(/\n  cpuIn:\(l, a\) => \{[^\n]*\n/) || [])[0], FN = (src.match(/\nfunction ncCpu\(\)\{[^\n]*\n/) || [])[0]; assert.ok(HK && FN);
  let t = 0; const sb = { performance: { now: () => t }, isFinite, tp: { on: true, nc: true }, cpu: { nat: null } }; vm.createContext(sb);
  vm.runInContext('const host = {' + HK.replace(/,\s*$/, '') + '};' + FN, sb);
  assert.equal(vm.runInContext('ncCpu()', sb), null, 'nothing yet');
  vm.runInContext('host.cpuIn(0.5)', sb); assert.equal(vm.runInContext('ncCpu()', sb), 0.5, 'the first reading is taken as is');
  t = 500; vm.runInContext('host.cpuIn(1.0)', sb); assert.ok(Math.abs(vm.runInContext('ncCpu()', sb) - 0.65) < 1e-9, 'then eased 0.3 of the way');
  vm.runInContext('host.cpuIn(NaN); host.cpuIn(-1); host.cpuIn("x")', sb); assert.ok(Math.abs(vm.runInContext('ncCpu()', sb) - 0.65) < 1e-9, 'junk is ignored');
  t = 2100; assert.equal(vm.runInContext('ncCpu()', sb), null, 'stale after 1.5 s');
  t = 2200; vm.runInContext('host.cpuIn(0.2)', sb); sb.tp.nc = false; assert.equal(vm.runInContext('ncCpu()', sb), null, 'not a native run: the web meter');
  sb.tp.nc = true; sb.tp.on = false; assert.equal(vm.runInContext('ncCpu()', sb), null, 'stopped');
});

test('clockInfo (build 761, playback report): ahead = the newest queued item\'s due time minus now, and it is read-only', async () => {
  const r = await playing();
  r.emit('rows', ev(52800, [E(0, 0, 4, 2)]));
  const i = r.NC.clockInfo(); assert.equal(i.aheadMs, r.rows[0].t * 1000 - r.now); assert.ok(Math.abs(i.aheadMs - 110) < 1e-6, 'due 110 ms ahead: ' + i.aheadMs);
  r.setNow(5300); assert.ok(Math.abs(r.NC.clockInfo().aheadMs - (-190)) < 1e-6); assert.ok(Math.abs(r.NC.clockInfo().aheadAtSendMs - 110) < 1e-6);
  assert.equal(r.rows.length, 1, 'asking changed nothing');
});
