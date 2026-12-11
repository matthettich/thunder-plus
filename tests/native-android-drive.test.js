// GOOGLE DRIVE SIGN-IN ON THE ANDROID APP (build 804; native PR #773): the Android shell exposes window.thunderDrive = {auth, signIn(), onToken(cb)}, the same shape as thunderDesktop.drive.
// driveNative() takes it when auth is true; without it (the web, an app built with no Google Android client) nothing changes. The Drive block runs in a vm sandbox like native-drive-auth.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const blk = (src.match(/\/\* DRIVE SYNC BEGIN \*\/([\s\S]*?)\/\* DRIVE SYNC END \*\//) || [])[1];

function make({ android, desktop, signIn, scripts = [] } = {}) {
  const win = {}, toasts = [], timers = [], pushes = []; let signCalls = 0;
  const sb = { console, JSON, Math, Date, Promise, Error, String, Number, Array, Object, URL, encodeURIComponent,
    setTimeout: (fn, ms) => { timers.push({ fn, ms }); return timers.length; }, clearTimeout() {},
    window: win, DRIVE_CLIENT_ID: 'cid.apps.googleusercontent.com', document: { createElement: () => { const e = {}; scripts.push(e); return e; }, head: { appendChild() {} } },
    localStorage: { getItem: () => null, setItem() {} }, toast: m => toasts.push(m), toastErr: m => toasts.push('ERR ' + m) };
  const mk = o => Object.assign({ auth: true, signIn: () => { signCalls++; return signIn ? signIn() : Promise.resolve({ ok: true }); }, onToken: cb => { pushes.push(cb); return () => { const i = pushes.indexOf(cb); if (i >= 0) pushes.splice(i, 1); }; } }, o);
  if (android) win.thunderDrive = mk(android);
  if (desktop) win.thunderDesktop = { drive: mk(desktop) };
  sb.globalThis = sb; vm.createContext(sb);
  vm.runInContext(blk + '\n;globalThis.__x = {driveItems, driveToken, driveShown, driveNative, drv};', sb);
  return { x: sb.__x, win, toasts, pushes, scripts, calls: () => signCalls };
}
const tick = () => new Promise(r => setImmediate(r));

test('Android with thunderDrive.auth: driveNative is it, the four Drive items show, the Google script is not loaded', () => {
  const t = make({ android: {} });
  assert.equal(t.x.driveNative(), t.win.thunderDrive); assert.equal(t.x.driveShown(), true); assert.equal(t.x.driveItems().length, 4); assert.equal(t.scripts.length, 0);
});
test('Android: driveToken signs in through signIn(), the pushed token resolves it and is cached; the listener is removed', async () => {
  const t = make({ android: {} }); const p = t.x.driveToken(); await tick();
  assert.equal(t.calls(), 1); assert.equal(t.pushes.length, 1);
  t.pushes[0]({ access_token: 'abc', expires_in: 1800 });
  assert.equal(await p, 'abc'); assert.equal(t.x.drv.tok, 'abc'); assert.equal(t.pushes.length, 0);
  assert.equal(await t.x.driveToken(), 'abc'); assert.equal(t.calls(), 1);
});
test('Android with thunderDrive.auth false (a build with no Google Android client): the page keeps the web path (driveNative null)', () => {
  const t = make({ android: { auth: false } });
  assert.equal(t.x.driveNative(), null); assert.equal(t.x.driveShown(), true);
});
test('the web (no thunderDrive, no thunderDesktop): driveNative null, unchanged', () => {
  const t = make(); assert.equal(t.x.driveNative(), null); assert.equal(t.x.driveShown(), true);
});
test('the desktop path is unchanged: thunderDesktop.drive wins, and a desktop without .auth shows no Drive items', () => {
  const t = make({ desktop: {}, android: {} }); assert.equal(t.x.driveNative(), t.win.thunderDesktop.drive);
  const d = make({ desktop: { auth: false } }); assert.equal(d.x.driveNative(), null); assert.equal(d.x.driveShown(), false); assert.equal(d.x.driveItems().length, 0);
});
test('build 804 pins: driveNative names window.thunderDrive; BUILD, sw cache, CHANGES', () => {
  assert.ok(/const driveNative = \(\) => \{ const d = \(window\.thunderDesktop && window\.thunderDesktop\.drive\) \|\| window\.thunderDrive; return d && d\.auth \? d : null; \};/.test(src));
  const b = +src.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 804); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.ok(/\[804, '11 Dec', \['Android app: File/.test(src));
});
