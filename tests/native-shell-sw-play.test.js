// Build 723: (1) no service worker inside the native shells (Android appassets.androidplatform.net, Mac / Windows app://thunder), the website unchanged;
// (2) native PLAY: the whole-screen draw() runs after the pointerdown handler, so the PLAY message goes first. The web path is not touched.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, 'not found: ' + what); return m[0]; };

const NATIVE_LINE = cut(/const NATIVE_SHELL = [^\n]*\n/, 'NATIVE_SHELL');
const REGISTER = cut(/if \('serviceWorker' in navigator && location\.protocol === 'https:'[^\n]*\n  try \{[^\n]*\n\}\n/, 'the register block');

const page = ({ protocol = 'https:', hostname = 'thunder.example', thunderCore, thunderDesktop } = {}) => {
  const calls = { reg: 0, log: [] };
  const sb = { location: { protocol, hostname }, navigator: { serviceWorker: { register: () => { calls.reg++; return Promise.resolve(); } } }, tpLog: (...a) => calls.log.push(a.join(' ')), Promise };
  sb.window = sb; sb.window.self = sb; sb.window.top = sb;
  if (thunderCore) sb.thunderCore = thunderCore; if (thunderDesktop) sb.thunderDesktop = thunderDesktop;
  vm.createContext(sb); sb.__calls = calls; return sb;
};
const SHELLS = {
  'Android (document-start shim sets thunderCore)': { hostname: 'appassets.androidplatform.net', thunderCore: {} },
  'Android (shim not injected yet: the host name)': { hostname: 'appassets.androidplatform.net' },
  'Mac WKWebView (app://)': { protocol: 'app:', hostname: 'thunder', thunderCore: {}, thunderDesktop: {} },
  'Windows WebView2 (app://)': { protocol: 'app:', hostname: 'thunder', thunderCore: {}, thunderDesktop: {} },
  'Electron (thunderDesktop only)': { protocol: 'app:', hostname: 'thunder', thunderDesktop: {} },
};

test('the web copy still registers sw.js, once', () => {
  const sb = page(); vm.runInContext(REGISTER, sb); assert.equal(sb.__calls.reg, 1);
  const framed = page(); framed.window.top = {}; vm.runInContext(REGISTER, framed); assert.equal(framed.__calls.reg, 0, 'a frame never registered (as before)');
  const http = page({ protocol: 'http:' }); vm.runInContext(REGISTER, http); assert.equal(http.__calls.reg, 0, 'https only (as before)');
});
test('no shell registers a service worker', () => {
  for (const [name, o] of Object.entries(SHELLS)) { const sb = page(o); vm.runInContext(REGISTER, sb); assert.equal(sb.__calls.reg, 0, name); assert.deepEqual(sb.__calls.log, [], name); }
});
test('NATIVE_SHELL is false on the website and true on every shell', () => {
  const web = page(); assert.equal(vm.runInContext(NATIVE_LINE + 'NATIVE_SHELL', web), false);
  const localhost = page({ protocol: 'http:', hostname: 'localhost' }); assert.equal(vm.runInContext(NATIVE_LINE + 'NATIVE_SHELL', localhost), false);
  for (const [name, o] of Object.entries(SHELLS)) assert.equal(vm.runInContext(NATIVE_LINE + 'NATIVE_SHELL', page(o)), true, name);
});
test('the update check and banner are web-only too (source pins)', () => {
  assert.ok(src.includes('const hadSW = !NATIVE_SHELL && !!(navigator.serviceWorker && navigator.serviceWorker.controller);'));
  assert.ok(src.includes("const sw = !NATIVE_SHELL && navigator.serviceWorker && location.protocol === 'https:';"));
  assert.ok(src.includes("if (!NATIVE_SHELL && navigator.serviceWorker) navigator.serviceWorker.addEventListener('controllerchange'"));
});

// ---- PLAY ----
const BEGIN = cut(/  begin:\(mode, o, seq\) => \{[\s\S]*?\n    return o;\n  \},\n/, 'ncSongHost.begin');
test('native begin(): draw() is not run inside the handler, once in the next task; everything else is as before', async () => {
  const order = [], tp = { on: false, paused: null };
  const sb = { tp, lk: null, rec: { on: false, hist: [1] }, recS: { cnt: 1 }, mx: { slave: false }, ncCountInOk: () => true, loopPat: false, S: { song: [], bpm: 120, ticks: 6 }, TICKS: 6, resumeOn: false, cs: { song: { y: 0 } }, patRow: 0, patCur: 0, curKey: () => 'k',
    tStop: () => order.push('tStop'), stageStart: () => order.push('stageStart'), pbStopCancel: () => {}, pbLog: () => {}, pbState: () => '', songBtn: () => order.push('songBtn'),
    draw: () => order.push('draw'), frameWake: () => order.push('frameWake'), wakeLock: () => order.push('wakeLock'), tpLog: () => {}, stgNatPend: false, setTimeout, Object, Math };
  vm.createContext(sb); const begin = vm.runInContext('({' + BEGIN.replace(/,\n$/, '') + '}).begin', sb);
  const o = begin('song', { row: 3 }, { }); assert.equal(o.row, 3); assert.equal(tp.on, true); assert.equal(tp.nc, true); assert.equal(tp.mode, 'song');
  assert.equal(tp.ncCi, 0, 'REC off: no count-in'); assert.equal(sb.rec.hist.length, 0, 'REC-NATIVE: a new run starts a new step log');
  assert.ok(!order.includes('draw'), 'no draw inside the handler'); assert.deepEqual(order, ['tStop', 'stageStart', 'songBtn', 'frameWake', 'wakeLock']);
  await new Promise(r => setTimeout(r, 5)); assert.deepEqual(order.filter(x => x === 'draw').length, 1);
});
test('the page-engine PLAY (tStart) is untouched: it still redraws inside the handler', () => {
  const t = cut(/function tStart\(mode, o\)\{[\s\S]*?\n\}\n/, 'tStart');
  assert.ok(/songBtn\(\);[^\n]*draw\(\)|draw\(\);[^\n]*songBtn\(\)/.test(t) || t.includes('draw()'), 'tStart still draws');
  assert.ok(!t.includes('setTimeout(() => { try { draw(); }'), 'the deferral is only in the native begin()');
});
