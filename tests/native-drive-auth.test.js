// GOOGLE DRIVE ON THE DESKTOP SHELLS (build 802; PARITY-AUDIT item 12; shell: PR #759, thunderDesktop.drive): with thunderDesktop.drive.auth the File menu shows the Drive items and driveToken signs in through the shell
// (signIn() opens the system browser, the token arrives through onToken) instead of Google's popup script. Without .auth the desktop app shows no Drive items, as before; the web is unchanged.
// The Drive block of index.html runs in a vm sandbox like tests/drive-sync.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const blk = (src.match(/\/\* DRIVE SYNC BEGIN \*\/([\s\S]*?)\/\* DRIVE SYNC END \*\//) || [])[1];

function make({ drive, signIn, scripts = [] } = {}) {
  const win = {}, toasts = [], timers = [];
  const sb = { console, JSON, Math, Date, Promise, Error, String, Number, Array, Object, URL, encodeURIComponent,
    setTimeout: (fn, ms) => { timers.push({ fn, ms }); return timers.length; }, clearTimeout: k => { if (timers[k - 1]) timers[k - 1].dead = true; },
    window: win, DRIVE_CLIENT_ID: 'cid.apps.googleusercontent.com', document: { createElement: () => { const e = {}; scripts.push(e); return e; }, head: { appendChild() {} } },
    localStorage: { getItem: () => null, setItem() {} }, toast: m => toasts.push(m), toastErr: m => toasts.push('ERR ' + m) };
  const pushes = []; let signCalls = 0;
  if (drive) { win.thunderDesktop = { drive: Object.assign({ auth: true, signIn: () => { signCalls++; return signIn ? signIn() : Promise.resolve({ ok: true }); }, onToken: cb => { pushes.push(cb); return () => { const i = pushes.indexOf(cb); if (i >= 0) pushes.splice(i, 1); }; } }, drive) }; }
  sb.globalThis = sb; vm.createContext(sb);
  vm.runInContext(blk + '\n;globalThis.__x = {driveItems, driveToken, driveShown, driveNative, drv};', sb);
  return { sb, x: sb.__x, win, toasts, pushes, timers, scripts, calls: () => signCalls };
}
const tick = () => new Promise(r => setImmediate(r));

test('the desktop app with drive.auth shows the four Drive items and does not load the Google script', () => {
  const t = make({ drive: {} });
  assert.equal(t.x.driveShown(), true); assert.equal(t.x.driveItems().length, 4); assert.equal(t.scripts.length, 0);
});
test('the desktop app without drive.auth (an older shell, or a build with no Google client) shows none; the web is unchanged', () => {
  assert.equal(make({ drive: { auth: false } }).x.driveItems().length, 0);
  const web = make(); assert.equal(web.x.driveShown(), true); assert.equal(web.x.driveNative(), null);
  const old = make(); old.win.thunderDesktop = {}; assert.equal(old.x.driveShown(), false);
});
test('driveToken: signIn() is called, the pushed token resolves it and is cached with its expiry; the listener is removed', async () => {
  const t = make({ drive: {} }); const p = t.x.driveToken(); await tick();
  assert.equal(t.calls(), 1); assert.equal(t.pushes.length, 1);
  t.pushes[0]({ access_token: 'abc', expires_in: 1800 });
  assert.equal(await p, 'abc'); assert.equal(t.x.drv.tok, 'abc'); assert.ok(Math.abs(t.x.drv.exp - (Date.now() + 1800e3)) < 2000); assert.equal(t.pushes.length, 0);
  assert.equal(await t.x.driveToken(), 'abc'); assert.equal(t.calls(), 1, 'the cached token is used');
  const f = t.x.driveToken(true); await tick(); assert.equal(t.calls(), 2, 'force signs in again'); t.pushes[0]({ access_token: 'def' }); assert.equal(await f, 'def');
});
test('driveToken: an error push rejects (access_denied is quiet); a bad push without a token rejects; the timeout rejects quietly', async () => {
  let t = make({ drive: {} }), p = t.x.driveToken(); await tick(); t.pushes[0]({ error: 'access_denied' });
  await assert.rejects(p, e => e.quiet === true && /access_denied/.test(e.message));
  t = make({ drive: {} }); p = t.x.driveToken(); await tick(); t.pushes[0]({ error: 'invalid_grant' });
  await assert.rejects(p, e => !e.quiet && /invalid_grant/.test(e.message));
  t = make({ drive: {} }); p = t.x.driveToken(); await tick(); t.pushes[0](null); await assert.rejects(p, /sign-in failed/);
  t = make({ drive: {} }); p = t.x.driveToken(); await tick(); const to = t.timers.find(x => x.ms === 200000); assert.ok(to); to.fn(); await assert.rejects(p, e => e.quiet && /timed out/.test(e.message)); assert.equal(t.pushes.length, 0);
});
test('driveToken: signIn() answering {error} or failing rejects with its own message and removes the listener', async () => {
  let t = make({ drive: {}, signIn: () => Promise.resolve({ error: 'not_configured' }) });
  await assert.rejects(t.x.driveToken(), /isn’t set up in this build/); assert.equal(t.pushes.length, 0);
  t = make({ drive: {}, signIn: () => Promise.resolve({ error: 'browser_failed' }) }); await assert.rejects(t.x.driveToken(), /didn’t open \(browser_failed\)/);
  t = make({ drive: {}, signIn: () => Promise.reject(new Error('x')) }); await assert.rejects(t.x.driveToken(), /didn’t start/); assert.equal(t.pushes.length, 0);
});
test('index.html: the source carries the shell\'s exact page diff (driveNative in driveShown and driveToken)', () => {
  assert.match(src, /const driveShown = \(\) => !window\.thunderDesktop \|\| !!driveNative\(\);/);
  assert.match(src, /const nd = driveNative\(\);\n  if \(nd\) return await new Promise/);
  assert.match(src, /if \(DRIVE_CLIENT_ID && !driveNative\(\)\) driveLoadGsi\(\)/);
});
