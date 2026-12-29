// E7: macOS, the app running with no window: a .thunder file opened from Finder or dropped on the Dock must open a window with it.
'use strict';
const test = require('node:test'), assert = require('node:assert'), fs = require('fs'), path = require('path'), os = require('os');
const { boot } = require('./helpers/fake-electron');

const song = () => { const p = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'song-')), 'a.thunder'); fs.writeFileSync(p, '{}'); return p; };
const opened = w => w.sent.filter(s => s[0] === 'thunder:open-path').map(s => s[1]);
const openFile = (m, p) => m.on['open-file']({ preventDefault() {} }, p);
const pageReady = m => m.ipc['thunder:page-ready'](m.win().ipcEvent);

test('open-file with the window closed: a new window, and the file goes to it once its page is ready', () => {
  const m = boot(), p = song();
  pageReady(m); m.win().ev.closed();
  openFile(m, p);
  assert.equal(m.windows.length, 2, 'a window was made');
  assert.deepEqual(opened(m.win()), [], 'not before its page is ready');
  pageReady(m); assert.deepEqual(opened(m.win()), [p]);
  assert.deepEqual(opened(m.windows[0]), []);
});
test('open-file before the app is ready (cold start): one window, which gets the file', () => {
  const m = boot({ ready: false }), p = song();
  openFile(m, p); assert.equal(m.windows.length, 0, 'no window before ready');
  m.ready(); pageReady(m);
  assert.equal(m.windows.length, 1); assert.deepEqual(opened(m.win()), [p]);
});
test('open-file with a window up goes straight to it', () => {
  const m = boot(), p = song();
  pageReady(m); openFile(m, p);
  assert.equal(m.windows.length, 1); assert.deepEqual(opened(m.win()), [p]);
});
