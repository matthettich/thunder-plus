// E5: "Restart now" for an update asks "Save changes?" BEFORE the installer starts (quitAndInstall starts it first and quits after,
// and a Windows installer force-closes an app that is still up). Cancel keeps the app open with the update waiting.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), path = require('path'), Module = require('module');
const H = require('./helpers'), boot = require('./helpers/desk-main'), UPD = path.join(H.ROOT, 'electron/updater.js');

// ---- updater.js: both ways to "restart now" go through beforeRestart ----
function updater(t) {
  t.mock.timers.enable({ apis: ['setTimeout', 'setInterval', 'setImmediate'] });
  const on = {}, m = { installs: 0, waiting: [], boxes: [] };
  const au = { on: (n, f) => { on[n] = f; }, quitAndInstall() { m.installs++; }, checkForUpdates: async () => {} };
  const E = { app: { getVersion: () => '1.0.0', isPackaged: true, quit() {} }, shell: {}, net: {}, BrowserWindow: { getFocusedWindow: () => null, getAllWindows: () => [] },
    dialog: { showMessageBox: o => { m.boxes.push(o); return Promise.resolve({ response: 0 }); } } };
  const orig = Module._load; Module._load = function (r, ...a) { if (r === 'electron') return E; if (r === 'electron-updater') return { autoUpdater: au }; return orig.call(this, r, ...a); };
  delete require.cache[require.resolve(UPD)];
  const env = process.env.PORTABLE_EXECUTABLE_DIR; delete process.env.PORTABLE_EXECUTABLE_DIR;
  const platform = Object.getOwnPropertyDescriptor(process, 'platform'); Object.defineProperty(process, 'platform', { value: 'win32', configurable: true });
  try { m.u = require(UPD).setupUpdates({ name: 'T', page: 'p', repo: 'o/r', beforeRestart: go => m.waiting.push(go) }); }
  finally { Module._load = orig; Object.defineProperty(process, 'platform', platform); if (env !== undefined) process.env.PORTABLE_EXECUTABLE_DIR = env; delete require.cache[require.resolve(UPD)]; }
  m.downloaded = async () => { on['update-downloaded']({ version: '2.0.0' }); await Promise.resolve(); await Promise.resolve(); t.mock.timers.tick(1); };
  return m;
}
test('updater: the "ready" box’s Restart now waits for the go-ahead before installing', async t => {
  const m = updater(t); await m.downloaded();
  assert.equal(m.installs, 0, 'the installer has not started'); assert.equal(m.waiting.length, 1);
  m.waiting[0](); t.mock.timers.tick(1); assert.equal(m.installs, 1);
});
test('updater: so does the page’s Update button, and it can be pressed again after Cancel', async t => {
  const m = updater(t); await m.downloaded(); await m.u.act(); t.mock.timers.tick(1); await m.u.act();
  assert.equal(m.installs, 0); assert.equal(m.waiting.length, 3); assert.equal(m.u.state().ready, true);
});

// ---- main.js: beforeRestart is the normal close question ----
function restart(t, opts) {
  t.mock.timers.enable({ apis: ['setTimeout', 'Date'] });
  const m = boot(opts); m.went = 0; m.restart = () => m.updOpts.beforeRestart(() => m.went++); return m;
}
test('main.js: Restart now asks the page first; Save / Don’t save then installs, and the quit is not asked about again', t => {
  const m = restart(t); m.restart(); assert.equal(m.asks(), 1); assert.equal(m.went, 0); m.page('thunder:close-ack');
  t.mock.timers.tick(10 * 60000); assert.equal(m.went, 0, 'waits for the answer however long it takes');
  m.page('thunder:close-reply', true); assert.equal(m.went, 1);
  m.cmdQ(); assert.equal(m.closed, 1, 'the installer’s quit closes the window'); assert.equal(m.asks(), 1);
});
test('main.js: Cancel keeps the app open and installs nothing; a later ordinary close does not restart', t => {
  const m = restart(t); m.restart(); m.page('thunder:close-ack'); m.page('thunder:close-reply', false);
  assert.equal(m.went, 0); assert.equal(m.closed, 0);
  m.close(); m.page('thunder:close-ack'); m.page('thunder:close-reply', true); assert.equal(m.went, 0); assert.equal(m.closed, 1);
});
test('main.js: Restart now while a close question is already up uses that answer', t => {
  const m = restart(t); m.close(); m.page('thunder:close-ack'); m.restart(); m.page('thunder:close-pong'); assert.equal(m.asks(), 1);
  m.page('thunder:close-reply', true); assert.equal(m.went, 1);
});
test('main.js: a hung page or one not loaded yet does not hold the restart for ever', t => {
  const m = restart(t); m.restart(); t.mock.timers.tick(3000); assert.equal(m.went, 1);
  const n = boot({ notReady: true }); let went = 0; n.updOpts.beforeRestart(() => went++); assert.equal(went, 1); assert.equal(n.asks(), 0);
});
test('main.js: if the installer did not start, the save question is armed again', t => {
  const m = restart(t); m.restart(); m.page('thunder:close-ack'); m.page('thunder:close-reply', true);
  t.mock.timers.tick(10000); m.close(); assert.equal(m.closed, 0); assert.equal(m.asks(), 2);
});
