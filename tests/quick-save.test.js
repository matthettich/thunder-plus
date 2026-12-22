// QUICK SAVE (build 838, Android app): SAVE writes the file the song came from / was last saved to with no dialog (the shell's file.save through NC.fileSave); the first save of a song and Save as use the system picker
// (NC.fileSaveAs); a conflict asks Overwrite / Save as; an old shell (no caps.quickSave) or the switch off keeps the download path. The real functions are cut out of index.html and run in a vm with a stubbed shell (tc.ask).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), CLIENT = H.read('thunder-core-client.js');
const line = start => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); return src.slice(i, src.indexOf('\n', i)); };
const block = (start, end) => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); const j = src.indexOf(end, i); assert.ok(j > i, 'missing end: ' + end); return src.slice(i, j); };
const code = [
  line('const safe = s =>'), line('const songNameDefault ='), line('const fileSongName ='),
  'let projLoose = null;',
  block('let projUri = null;', 'const PLK ='),
  line('const QSK ='), line('let quickSaveOn ='),
  line('const PLK ='), line('function projLooseSet('), line('try { const o = JSON.parse(localStorage.getItem(PLK)'),
  line('const projName = () =>'), line('function adoptFileName('),
  block('const quickCan = ', '// Save: back'),
  'let saving = false;',
  block('async function saveProj(as){', "// A project's text"),
].join('\n').replace('let saving = false;\nlet saving = false;', 'let saving = false;');

// the shell: a fake file.save / file.saveAs; `files` is what is "on disk": uri -> {text, mtime}
function rig({ caps = { files: true, quickSave: true }, store = {}, quick = true, picks = [], saveReply = null } = {}) {
  const asked = [], toasts = [], errs = [], delivered = [], files = {}; let n = 0, now = 1000; const picker = picks.slice();
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout, clearTimeout, setInterval: () => 0, clearInterval() {} }; sb.window = sb;
  const tc = { host: 'android', send() {}, on() {}, off() {},
    ask: m => { asked.push(JSON.parse(JSON.stringify(m)));
      if (m.t === 'hello') return Promise.resolve({ t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' });
      if (m.t === 'file.save') { if (saveReply) { const r = saveReply(m, files); if (r) return Promise.resolve(r); }
        if (!files[m.uri]) return Promise.resolve({ ok: false, error: 'the file is gone', noSession: true, gone: true });
        if (files[m.uri].mtime !== (m.mtime || files[m.uri].mtime) && !m.force) return Promise.resolve({ ok: false, changed: true, gone: false });
        files[m.uri] = { text: m.text, mtime: ++now }; return Promise.resolve({ ok: true, uri: m.uri, name: 'song.thunder', mtime: now, size: m.text.length }); }
      if (m.t === 'file.saveAs') { const p = picker.shift(); if (p === 'cancel') return Promise.resolve({ ok: false, cancelled: true }); if (p && p.error) return Promise.resolve({ ok: false, error: p.error });
        const uri = (p && p.uri) || 'content://docs/' + (++n); files[uri] = { text: m.text, mtime: ++now }; return Promise.resolve({ ok: true, uri, name: (p && p.name) || m.name, mtime: now, size: m.text.length }); }
      return Promise.resolve({}); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const NC = sb.__thunderClient;
  const host = { S: () => ({ name: 'x' }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => 5000, prerender() {}, build: () => 838, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => true, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false, fileOpened: async () => true };
  const picks2 = { yes: 0 }; let askAnswer = 0; const asks = [];
  Object.assign(sb, { localStorage: { getItem: k => (k in store ? store[k] : null), setItem: (k, v) => { store[k] = String(v); }, removeItem: k => { delete store[k]; } },
    S: { name: 'Song 1' }, DESK: null, canFS: false, isAndroid: true, tpLog() {}, saveSong() {}, draw() {}, msMeta() {}, dirtyShow() {}, flushSong() {}, presetSmpFill: async () => {}, smpSaveGate: async () => true, projPrep: async () => {}, smpB64Mode: null,
    toast: t => toasts.push(t), toastErr: t => errs.push(t), setDirty: v => { sb.__dirty = v; }, recentAdd: e => { sb.__recent = e; }, askText: async () => 'x', projText: () => '{"song":{"name":"' + sb.S.name + '"}}',
    askPick: async (m, list) => { asks.push({ m, list }); return askAnswer; }, natC: () => (NC.on ? NC : null),
    deliverProj: async () => { delivered.push('download'); return true }, ThunderDl: { saveStarting() {} }, window: sb });
  sb.window = sb; sb.projFile = null; sb.projPath = null;
  vm.runInContext(code + '\nthis.api = {saveProj, projName, projUriSet, getUri: () => projUri, getLoose: () => projLoose, projLooseSet, setQuick: v => { quickSaveOn = v; }};', sb);
  sb.api.setQuick(quick);
  return { sb, NC, api: sb.api, asked, toasts, errs, delivered, files, asks, setAnswer: v => { askAnswer = v; }, host, store };
}
const attach = async r => { await r.NC.attach(r.host); };
const fileCalls = r => r.asked.filter(m => m.t === 'file.save' || m.t === 'file.saveAs');

test('the first save of a song uses the picker (file.saveAs, dialog), then remembers the file', async () => {
  const r = rig(); await attach(r);
  assert.equal(await r.api.saveProj(false), true);
  const c = fileCalls(r); assert.deepEqual(c.map(m => m.t), ['file.saveAs']); assert.equal(c[0].dialog, true); assert.equal(c[0].name, 'Song 1.thunder');
  assert.equal(r.api.getUri().u, 'content://docs/1'); assert.equal(r.sb.__dirty, false); assert.deepEqual(r.toasts, ['Saved Song 1.thunder']); assert.equal(r.delivered.length, 0);
});
test('the second save is silent: file.save to the same uri, no picker, a short toast', async () => {
  const r = rig(); await attach(r); await r.api.saveProj(false); r.asked.length = 0; r.toasts.length = 0;
  assert.equal(await r.api.saveProj(false), true);
  const c = fileCalls(r); assert.deepEqual(c.map(m => m.t), ['file.save']); assert.equal(c[0].uri, 'content://docs/1'); assert.ok(c[0].mtime > 0, 'what the page last saw goes along (for a save after a relaunch)');
  assert.deepEqual(r.toasts, ['Saved song.thunder']); assert.equal(r.asks.length, 0);
});
test('the file is remembered across a relaunch: the next SAVE is silent with the stored uri', async () => {
  const a = rig(); await attach(a); await a.api.saveProj(false);
  const b = rig({ store: a.store }); await attach(b); b.files['content://docs/1'] = a.files['content://docs/1'];
  assert.equal(b.api.getUri().u, 'content://docs/1');
  assert.equal(await b.api.saveProj(false), true); assert.deepEqual(fileCalls(b).map(m => m.t), ['file.save']);
});
test('Save as always uses the picker and the new file becomes the one SAVE writes', async () => {
  const r = rig(); await attach(r); await r.api.saveProj(false); r.asked.length = 0;
  assert.equal(await r.api.saveProj(true), true);
  assert.deepEqual(fileCalls(r).map(m => m.t), ['file.saveAs']); assert.equal(r.api.getUri().u, 'content://docs/2');
  r.asked.length = 0; await r.api.saveProj(false); const c = fileCalls(r); assert.equal(c[0].t, 'file.save'); assert.equal(c[0].uri, 'content://docs/2');
});
test('a cancelled picker saves nothing and remembers nothing', async () => {
  const r = rig({ picks: ['cancel'] }); await attach(r);
  assert.equal(await r.api.saveProj(false), false); assert.equal(r.api.getUri(), null); assert.equal(r.delivered.length, 0);
});
test('a conflict (the file changed outside the app) asks Overwrite / Save as; Overwrite sends force:true', async () => {
  const r = rig(); await attach(r); await r.api.saveProj(false); r.files['content://docs/1'].mtime = 99999; r.asked.length = 0; r.setAnswer(0);
  assert.equal(await r.api.saveProj(false), true);
  assert.equal(r.asks.length, 1); assert.deepEqual(JSON.parse(JSON.stringify(r.asks[0].list)), ['Overwrite', 'Save as']);
  const c = fileCalls(r); assert.deepEqual(c.map(m => m.t), ['file.save', 'file.save']); assert.equal(c[0].force, undefined); assert.equal(c[1].force, true);
});
test('a conflict, answer Save as: the picker; closed without an answer: nothing is written', async () => {
  const r = rig(); await attach(r); await r.api.saveProj(false); r.files['content://docs/1'].mtime = 99999; r.asked.length = 0; r.setAnswer(1);
  assert.equal(await r.api.saveProj(false), true); assert.deepEqual(fileCalls(r).map(m => m.t), ['file.save', 'file.saveAs']);
  const q = rig(); await attach(q); await q.api.saveProj(false); q.files['content://docs/1'].mtime = 99999; q.asked.length = 0; q.setAnswer(-1);
  assert.equal(await q.api.saveProj(false), false); assert.deepEqual(fileCalls(q).map(m => m.t), ['file.save']);
});
test('a quiet save the shell refuses (no grant any more): the picker, with a toast saying why', async () => {
  const r = rig({ saveReply: () => ({ ok: false, error: 'the app no longer has permission to write this file', noSession: true, noGrant: true }) }); await attach(r);
  r.api.projUriSet({ uri: 'content://old/1', name: 'old.thunder', mtime: 5, size: 5 });
  assert.equal(await r.api.saveProj(false), true); assert.deepEqual(fileCalls(r).map(m => m.t), ['file.save', 'file.saveAs']);
  assert.equal(r.errs.length, 1); assert.match(r.errs[0], /no longer has permission/); assert.equal(r.api.getUri().u, 'content://docs/1');
});
test('the picker itself failing hands over to the download path (data never lost)', async () => {
  const r = rig({ picks: [{ error: 'no save dialog on this device' }] }); await attach(r);
  assert.equal(await r.api.saveProj(false), true); assert.equal(r.delivered.length, 1);
});
test('an old shell (no caps.quickSave) keeps today\'s behaviour: the download path, no file.save', async () => {
  const r = rig({ caps: { files: true } }); await attach(r);
  assert.equal(await r.api.saveProj(false), true); assert.equal(fileCalls(r).length, 0); assert.equal(r.delivered.length, 1);
});
test('the switch off keeps today\'s behaviour, even with a remembered file', async () => {
  const r = rig({ quick: false }); await attach(r); r.api.projUriSet({ uri: 'content://old/1', name: 'old.thunder', mtime: 5, size: 5 });
  assert.equal(await r.api.saveProj(false), true); assert.equal(fileCalls(r).length, 0); assert.equal(r.delivered.length, 1);
});
test('a default-named song takes the picked file name, and the file is rewritten so its inside name matches', async () => {
  const r = rig({ picks: [{ name: 'Night Drive.thunder' }] }); await attach(r);
  assert.equal(await r.api.saveProj(false), true); assert.equal(r.sb.S.name, 'Night Drive');
  assert.deepEqual(fileCalls(r).map(m => m.t), ['file.saveAs', 'file.save']); assert.match(r.files['content://docs/1'].text, /Night Drive/);
  assert.equal(r.api.projName(), 'Night Drive.thunder');   // no ".thunder.thunder"
});
test('a download save (or New project) forgets the file: the next SAVE does not write the old one', async () => {
  const r = rig(); await attach(r); r.api.projUriSet({ uri: 'content://old/1', name: 'old.thunder', mtime: 5, size: 5 });
  r.api.projLooseSet('other.thunder'); assert.equal(r.api.getUri(), null); assert.equal(r.store['thunderplus-projuri-v1'], undefined);
});
test('the client: quickSaveOn needs caps.quickSave; fileSave / fileSaveAs without it answer ok:false and send nothing', async () => {
  const r = rig({ caps: { files: true } }); await attach(r);
  assert.equal(r.NC.quickSaveOn(), false); const a = await r.NC.fileSave('u', 't'), b = await r.NC.fileSaveAs('n', 't');
  assert.equal(a.ok, false); assert.equal(b.ok, false); assert.equal(fileCalls(r).length, 0);
});
test('page wiring: the Settings switch, the cap check and the stored keys exist; the switch defaults on', () => {
  assert.match(src, /id="ckQuickSave"/); assert.match(src, /localStorage\.getItem\(QSK\) !== '0'/); assert.match(src, /NC\.quickSaveOn\b|C\.quickSaveOn/);
  assert.match(src, /if \(quickCan\(\)\)\{ const q = await quickSaveRun\(as\)/);
  assert.match(src, /projUriSet\(m\)/);   // fileOpened keeps the uri
});
