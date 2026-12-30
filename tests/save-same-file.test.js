// SAVE WRITES THE OPENED FILE BACK (owner, 29 Dec: on the phone, SAVE made a new file with the same name). Open keeps a way back to the file (the Android app: the shell's picker and its uri;
// Chrome on Android: a file handle; "Open with": the handle it came with), and where there is none SAVE says so. The real functions are cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), CLIENT = H.read('thunder-core-client.js');
const line = start => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); return src.slice(i, src.indexOf('\n', i)); };
const block = (start, end) => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); const j = src.indexOf(end, i); assert.ok(j > i, 'missing end: ' + end); return src.slice(i, j); };
const code = [
  line('const safe = s =>'), line('const songNameDefault ='), line('const fileSongName ='),
  'let projFile = null, projPath = null, projLoose = null, saving = false, smpB64Mode = null;',
  line('const projName = () =>'), line('function adoptFileName('),
  block('async function saveProj(as){', "// A project's text"),
  block('async function loadProjFile(', '/* THE PICKED FILE'), block('async function openProj(){', '/* ---------- GOOGLE DRIVE'),
  block('async function openProjectFile(', "if ('launchQueue' in window)"),
  block("if ('launchQueue' in window)", 'async function openSharedProject('),
].join('\n');

function handle(name, { write = true } = {}) {
  const h = { name, written: [], createWritable: async () => ({ write: async b => h.written.push(b), close: async () => {}, abort: async () => {} }), getFile: async () => ({ name, text: async () => 'T:' + name }) };
  h.allowed = write; return h;
}
function rig({ android = true, fs = true, app = null, opened = null, saveAs = null } = {}) {
  const toasts = [], inputs = [], downloads = [], recents = [], pickers = [], launch = [];
  const ctx = vm.createContext({ Promise, JSON, String, Object,
    S: { name: 'Song 1' }, DESK: null, canFS: fs, isAndroid: android, PJT: [{}], tpLog() {}, saveSong() {}, draw() {}, msMeta() {}, flushSong() {},
    presetSmpFill: async () => {}, smpSaveGate: async () => true, projPrep: async () => {}, okToLeave: async () => true, askYes: async () => true, setDirty() {}, fsPerm: async h => h.allowed,
    projText: () => 'TEXT', toast: t => toasts.push(t), toastErr: t => toasts.push(t), shellSaves: () => false, quickWhy: r => String((r && r.error) || ''),
    $: () => ({ removeAttribute() {}, click: () => inputs.push(1) }), recentAdd: e => recents.push(e), askText: async () => null,
    natC: () => app, quickCan: () => !!app, window: {} });
  ctx.writeTo = async h => { const w = await h.createWritable(); await w.write('TEXT'); await w.close(); };
  ctx.projSet = (path, h) => vm.runInContext('(h => { projFile = h; projLoose = null; })', ctx)(h);
  ctx.projUriSet = r => { ctx.projUri = r && r.uri ? { u: r.uri, n: r.name } : null; };
  ctx.projUri = null;
  ctx.projLooseSet = f => { ctx.projUriSet(null); vm.runInContext('(f => { projLoose = f ? {f, s:S.name} : null; })', ctx)(f); };
  ctx.quickSaveRun = async () => { if (ctx.projUri) { ctx.toast('Saved ' + ctx.projUri.n); return true; } ctx.projUriSet({ uri: 'content://new', name: 'acid.thunder' }); ctx.toast('Saved acid.thunder'); return true; };
  ctx.deliverProj = async () => { const n = vm.runInContext('projName()', ctx); downloads.push(n); ctx.projLooseSet(n); return true; };
  ctx.loadProjText = async (text, name, where) => { if (where.h) ctx.projSet(null, where.h); else ctx.projLooseSet(name); ctx.S.name = name.replace(/\.thunder$/, ''); return true; };
  ctx.launchQueue = { setConsumer: f => launch.push(f) };
  if (fs) {
    ctx.window.showOpenFilePicker = async o => { pickers.push(['open', o]); return [opened]; };
    ctx.window.showSaveFilePicker = async o => { pickers.push(['save', o]); return saveAs; };
    ctx.window.launchQueue = ctx.launchQueue;
  }
  vm.runInContext(code + '\nthis.api = {openProj, saveProj};', ctx);
  return { ctx, api: ctx.api, toasts, inputs, downloads, recents, pickers, launch };
}

test('Chrome on Android: Open takes a handle (no types filter) and SAVE writes that file, with no save dialog', async () => {
  const h = handle('acid.thunder'), R = rig({ opened: h });
  await R.api.openProj(); assert.equal(JSON.stringify(R.pickers), '[["open",{}]]'); assert.equal(R.inputs.length, 0);
  assert.equal(await R.api.saveProj(false), true); assert.deepEqual(h.written, ['TEXT']); assert.equal(R.pickers.length, 1); assert.deepEqual(R.toasts, ['Saved acid.thunder']);
});
test('"Open with" hands over a handle: SAVE writes that file back', async () => {
  const h = Object.assign(handle('acid.thunder'), { kind: 'file' }), R = rig();
  await R.launch[0]({ files: [h] }); assert.equal(await R.api.saveProj(false), true); assert.deepEqual(h.written, ['TEXT']); assert.equal(R.pickers.length, 0);
});
test('write permission refused: says it before the picker, and afterwards that SAVE now writes the new one', async () => {
  const h = handle('acid.thunder', { write: false }), other = handle('acid (1).thunder'), R = rig({ opened: h, saveAs: other });
  await R.api.openProj(); await R.api.saveProj(false);
  assert.deepEqual(h.written, []); assert.deepEqual(other.written, ['TEXT']);
  assert.match(R.toasts[0], /can.t write to .acid\.thunder./); assert.match(R.toasts.at(-1), /Saved acid \(1\)\.thunder where you chose/);
});
test('the Android app: Open uses the shell picker and keeps the uri, so SAVE writes back', async () => {
  const app = { fileOpenDialog: async () => ({ ok: true, uri: 'content://a', name: 'acid.thunder', text: '{}' }) };
  const R = rig({ fs: false, app });
  await R.api.openProj(); assert.equal(R.inputs.length, 0); assert.equal(R.ctx.projUri.u, 'content://a'); assert.equal(R.recents[0].uri, 'content://a');
  await R.api.saveProj(false); assert.deepEqual(R.toasts, ['Saved acid.thunder']);
});
test('the Android app: cancelled opens nothing; a failed open offers the plain picker', async () => {
  const a = rig({ fs: false, app: { fileOpenDialog: async () => ({ ok: false, cancelled: true }) } }); await a.api.openProj(); assert.equal(a.inputs.length, 0);
  const b = rig({ fs: false, app: { fileOpenDialog: async () => ({ ok: false, error: 'too big' }) } }); await b.api.openProj(); assert.equal(b.inputs.length, 1);
});
test('a file opened with no way back: the app says so around the dialog; a new song does not', async () => {
  const R = rig({ fs: false, app: {} }); R.ctx.projLooseSet('acid.thunder'); R.ctx.S.name = 'acid'; vm.runInContext('projLoose.s = S.name', R.ctx);
  await R.api.saveProj(false); assert.match(R.toasts[0], /can.t write back to .acid\.thunder./); assert.match(R.toasts.at(-1), /where you chose/);
  const N = rig({ fs: false, app: {} }); await N.api.saveProj(false); assert.deepEqual(N.toasts, ['Saved acid.thunder']);
});
test('download only (no handle, no app): the toast says it is a copy and names it; Save as does not', async () => {
  const R = rig({ fs: false }); R.ctx.S.name = 'acid'; R.ctx.projLooseSet('acid.thunder');
  await R.api.saveProj(false); assert.deepEqual(R.downloads, ['acid.thunder']);
  assert.match(R.toasts.at(-1), /Saved a copy, acid\.thunder, to Downloads\. Thunder couldn.t write back to .acid\.thunder./);
  const n = R.toasts.length; R.ctx.askText = async () => 'two'; await R.api.saveProj(true); assert.equal(R.toasts.length, n);
});
test('the client: fileOpenDialog asks file.open with dialog:true', () => {
  assert.match(CLIENT, /NC\.fileOpenDialog = function \(\) \{[\s\S]{0,200}tc\.ask\(\{ t: 'file\.open', dialog: true \}/);
});
