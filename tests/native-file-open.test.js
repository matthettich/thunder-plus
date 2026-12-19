// ANDROID FILE OPEN, page side (build 800; PARITY-AUDIT 11; shell: SongFiles.kt on `native`): the client says `file.ready` once (after hello caps.files, host.fileOpened given, a moment after start), hands `file.opened` to
// host.fileOpened, and reads a file again by its uri with file.open {uri} (Open recent). Without caps.files or without host.fileOpened (the desktop app) nothing is sent and nothing is listened to.
// No browser: the client runs in a vm with a fake host and core (as native-clock-follow.test.js).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');

function rig({ caps = { files: true }, files = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], asked = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => { asked.push(m); return Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' }
      : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : m.t === 'file.open' ? { t: 'reply', ok: true, uri: m.uri, name: 'a.thunder', text: '{"song":{}}' } : {}); },
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } }, toasts = [], opened = [];
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast: t => toasts.push(t), tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 800, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => true, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false };
  if (files) host.fileOpened = async m => { opened.push(m); return true; };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, emit, sent, asked, handlers, fire, toasts, opened };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
const ready = r => r.sent.filter(m => m.t === 'file.ready');

test('caps.files + host.fileOpened: file.ready goes once, after the start-up moment, not before', async () => {
  const r = rig(); await r.NC.attach(r.host); await flush();
  assert.equal(ready(r).length, 0, 'not at once');
  r.fire(); await flush(); assert.equal(ready(r).length, 1);
  r.fire(); await flush(); assert.equal(ready(r).length, 1, 'only once per attach');
});
test('file.opened reaches host.fileOpened with the shell\'s fields', async () => {
  const r = rig(); await r.NC.attach(r.host); r.fire(); await flush();
  r.emit('file.opened', { ok: true, uri: 'content://x/1', name: 'acid.thunder', text: '{"song":{}}', mtime: 1, size: 11, writable: false }); await flush();
  assert.equal(r.opened.length, 1); assert.equal(r.opened[0].name, 'acid.thunder'); assert.equal(r.opened[0].uri, 'content://x/1'); assert.equal(r.opened[0].text, '{"song":{}}');
});
test('file.opened with ok:false (too big, unreadable) is a toast, not an open', async () => {
  const r = rig(); await r.NC.attach(r.host); r.fire(); await flush();
  r.emit('file.opened', { ok: false, error: 'the file is empty, unreadable or bigger than 16 MiB' }); await flush();
  assert.equal(r.opened.length, 0); assert.equal(r.toasts.length, 1); assert.match(r.toasts[0], /16 MiB/);
});
test('a host.fileOpened that throws does not break the client', async () => {
  const r = rig(); r.host.fileOpened = async () => { throw new Error('boom'); }; await r.NC.attach(r.host); r.fire(); await flush();
  r.emit('file.opened', { ok: true, name: 'a', text: '{}' }); await flush(); assert.equal(r.NC.on, true);
});
test('NC.fileRead asks the shell file.open {uri} and gives its reply (Open recent)', async () => {
  const r = rig(); await r.NC.attach(r.host); await flush();
  assert.equal(r.NC.filesOn(), true);
  const x = await r.NC.fileRead('content://x/1'); assert.equal(x.ok, true); assert.equal(x.name, 'a.thunder');
  assert.deepEqual(r.asked.filter(m => m.t === 'file.open').map(m => m.uri), ['content://x/1']);
});
test('no caps.files: nothing sent, nothing listened to, filesOn false, fileRead refuses', async () => {
  const r = rig({ caps: {} }); await r.NC.attach(r.host); r.fire(); await flush();
  assert.equal(ready(r).length, 0); assert.equal((r.handlers['file.opened'] || []).length, 0); assert.equal(r.NC.filesOn(), false);
  assert.equal((await r.NC.fileRead('u')).ok, false);
});
test('no host.fileOpened (the desktop app): same, even with caps.files', async () => {
  const r = rig({ files: false }); await r.NC.attach(r.host); r.fire(); await flush();
  assert.equal(ready(r).length, 0); assert.equal((r.handlers['file.opened'] || []).length, 0); assert.equal(r.NC.filesOn(), false);
});
test('page: fileOpened asks okToLeave first, loads like Open, adds the uri to Open recent; the desktop app gives none', () => {
  const src = H.read('index.html');
  assert.ok(/fileOpened: DESK \? null : async m => \{[^]*?okToLeave\('opening ' \+ nm\)[^]*?loadProjText\(m\.text, nm, \{file:true\}\)[^]*?recentAdd\(\{name:nm, uri:String\(m\.uri\)\}\)/.test(src));
  assert.ok(src.includes('recentL = L.filter(e => e && (e.path || e.h || e.uri))') && src.includes('if (e.uri){') && /C\.fileRead\(e\.uri\)/.test(src));
});
test('build 800 or later, cache and client URL agree', () => {
  assert.ok(+(H.read('index.html').match(/const BUILD = (\d+);/) || [])[1] >= 800); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 800);
});
