// electron/main.js loaded against a fake `electron` for the close / restart / navigation tests: one window whose close() runs the
// real 'close' handler, and a record of what the shell sent the page. The page's side is played by the test (m.page(channel)).
'use strict';
const fs = require('fs'), path = require('path'), os = require('os'), Module = require('module');
const H = require('../helpers');

module.exports = function boot(opts) {
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'desk-')), app_ = {}, ipc = {}, handlers = {}, wc = {}, w = {}, sent = [];
  const m = { d, sent, handlers, wc, quits: 0, closed: 0, focused: 0, updOpts: null };
  const win = {
    loadURL() {}, restore() {}, focus() { m.focused++; }, isDestroyed: () => !!m.closed, isMinimized: () => false,
    on: (n, f) => { w[n] = f; },
    close() { let held = false; w.close({ preventDefault() { held = true; } }); if (!held) { m.closed++; if (w.closed) w.closed(); } },
    webContents: { on: (n, f) => { wc[n] = f; }, setWindowOpenHandler: f => { wc.open = f; }, send: (c, a) => sent.push(c), postMessage() {}, isDestroyed: () => false }
  };
  const BW = function () { return win; }; BW.getAllWindows = () => [win];
  const E = {
    app: { getPath: () => d, requestSingleInstanceLock: () => true, on: (n, f) => { app_[n] = f; }, quit() { m.quits++; }, commandLine: { appendSwitch() {} }, whenReady: () => ({ then: f => { f(); } }) },
    BrowserWindow: BW, session: { defaultSession: { setPermissionRequestHandler() {}, setPermissionCheckHandler() {} } },
    shell: { openExternal() {}, showItemInFolder() {} }, Menu: { setApplicationMenu() {} }, protocol: { registerSchemesAsPrivileged() {}, handle() {} }, net: {},
    powerSaveBlocker: {}, utilityProcess: {}, MessageChannelMain: function () {}, systemPreferences: {}, powerMonitor: { on() {} },
    ipcMain: { handle: (c, f) => { handlers[c] = f; }, on: (c, f) => { ipc[c] = f; } }, dialog: {}
  };
  const updater = { setupUpdates: o => { m.updOpts = o; return { state() {}, check() {}, act() {} }; } };
  const orig = Module._load; Module._load = function (r, ...a) { if (r === 'electron') return E; if (r === './updater') return updater; return orig.call(this, r, ...a); };
  const main = path.join(H.ROOT, 'electron/main.js'); delete require.cache[require.resolve(main)];
  try { require(main); } finally { Module._load = orig; }
  const frame = { url: 'app://thunder/index.html' };
  m.ev = { sender: { mainFrame: frame, isDestroyed: () => false }, senderFrame: frame };
  m.page = (c, ...a) => { if (ipc[c]) ipc[c](m.ev, ...a); };
  m.close = () => win.close();
  m.cmdQ = () => { app_['before-quit'](); win.close(); };
  m.asks = () => sent.filter(c => c === 'thunder:close-ask').length;
  if (!(opts && opts.notReady)) m.page('thunder:page-ready');
  return m;
};
