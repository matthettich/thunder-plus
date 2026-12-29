// electron/main.js (and preload.js) loaded against a fake `electron`, for the desktop tests: fake windows, a fake utility
// process for the I/O helper, and what was sent to the page.
'use strict';
const fs = require('fs'), path = require('path'), os = require('os'), Module = require('module'), { EventEmitter } = require('events');
const H = require('../helpers.js');

function withElectron(E, file) {
  const orig = Module._load, full = path.join(H.ROOT, file);
  Module._load = function (r, ...a) { if (r === 'electron') return E; if (r === './updater') return { setupUpdates: () => ({ state() {}, check() {}, act() {} }) }; return orig.call(this, r, ...a); };
  delete require.cache[require.resolve(full)];
  try { require(full); } finally { Module._load = orig; }
}

// ready: false leaves the app "not ready" until boot().ready() runs whenReady's callback
function boot({ ready = true, argv } = {}) {
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'desk-')), on = {}, handlers = {}, ipc = {}, windows = [], children = [];
  let isReady = false, readyFn = null, quits = 0;
  class Win {
    constructor() {
      this.sent = []; this.ev = {}; const wc = {};
      const frame = { url: 'app://thunder/index.html' };
      this.webContents = { mainFrame: frame, on: (n, f) => { wc[n] = f; }, setWindowOpenHandler() {}, send: (c, ...a) => this.sent.push([c, ...a]), postMessage: (c) => this.sent.push([c]), isDestroyed: () => false, focus() {} };
      this.wc = wc; this.ipcEvent = { sender: this.webContents, senderFrame: frame }; windows.push(this);
    }
    loadURL() {} focus() {} restore() {} isDestroyed() { return false; } isMinimized() { return false; }
    on(n, f) { this.ev[n] = f; }
  }
  Win.getAllWindows = () => windows;
  const fork = () => { const c = new EventEmitter(); c.posted = []; c.killed = false; c.postMessage = m => c.posted.push(m); c.kill = () => { c.killed = true; }; children.push(c); return c; };
  const E = {
    app: { getPath: () => d, requestSingleInstanceLock: () => true, on: (n, f) => { on[n] = f; }, quit: () => { quits++; }, isReady: () => isReady, commandLine: { appendSwitch() {} },
      whenReady: () => ({ then: f => { readyFn = () => { isReady = true; f(); }; } }) },
    BrowserWindow: Win, session: { defaultSession: { setPermissionRequestHandler() {}, setPermissionCheckHandler() {} } },
    shell: {}, Menu: { setApplicationMenu() {} }, protocol: { registerSchemesAsPrivileged() {}, handle() {} }, net: {}, powerSaveBlocker: {},
    utilityProcess: { fork }, MessageChannelMain: function () { this.port1 = {}; this.port2 = {}; }, systemPreferences: {}, powerMonitor: { on() {} },
    ipcMain: { handle: (c, f) => { handlers[c] = f; }, on: (c, f) => { ipc[c] = f; } }, dialog: {}
  };
  const was = process.argv; if (argv) process.argv = ['app', ...argv];
  try { withElectron(E, 'electron/main.js'); } finally { process.argv = was; }
  const m = { d, on, handlers, ipc, windows, children, quits: () => quits, ready: () => readyFn(), win: () => windows[windows.length - 1] };
  if (ready) m.ready();
  return m;
}
module.exports = { boot, withElectron };
