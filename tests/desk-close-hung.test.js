// E4 (owner, 28 Dec): closing again while "Save changes?" is up only forces the window shut when the page has stopped responding.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), boot = require('./helpers/desk-main');
const timers = t => t.mock.timers.enable({ apis: ['setTimeout', 'Date'] });
const asked = () => { const m = boot(); m.close(); m.page('thunder:close-ack'); return m; };   // the page has its dialog up

test('a second close while the question is up does nothing but focus the window, as long as the page answers', t => {
  timers(t); const m = asked();
  for (const wait of [6000, 60000, 10 * 60000]) {
    t.mock.timers.tick(wait); m.close(); m.page('thunder:close-pong'); t.mock.timers.tick(30000);
    assert.equal(m.closed, 0, 'still open after ' + wait);
  }
  assert.equal(m.asks(), 1, 'asked once'); assert.equal(m.focused, 3); assert.equal(m.sent.filter(c => c === 'thunder:close-ping').length, 3);
});
test('a dialog left up for a long time does not close the window by itself', t => {
  timers(t); const m = asked(); t.mock.timers.tick(60 * 60000); assert.equal(m.closed, 0);
});
test('a page that stopped responding is closed by the second close', t => {
  timers(t); const m = asked(); t.mock.timers.tick(1000); m.close();
  t.mock.timers.tick(4999); assert.equal(m.closed, 0, 'the page has 5 s to answer');
  t.mock.timers.tick(1); assert.equal(m.closed, 1);
});
test('pressing close again during the wait does not put the deadline off, and Cmd-Q quits', t => {
  timers(t); const m = asked(); m.cmdQ(); t.mock.timers.tick(3000); m.cmdQ(); t.mock.timers.tick(2000);
  assert.equal(m.closed, 1); assert.equal(m.quits, 1);
});
test('the answer to the question ends a pending ping: Cancel keeps the window', t => {
  timers(t); const m = asked(); m.close(); m.page('thunder:close-reply', false); t.mock.timers.tick(60000);
  assert.equal(m.closed, 0); m.close(); assert.equal(m.asks(), 2, 'the next close asks again');
});
test('a page that never acknowledges the question is still closed after 3 s', t => {
  timers(t); const m = boot(); m.close(); t.mock.timers.tick(3000); assert.equal(m.closed, 1);
});
test('the preload answers the ping', () => {
  assert.match(H.read('electron/preload.js'), /ipcRenderer\.on\('thunder:close-ping', \(\) => ipcRenderer\.send\('thunder:close-pong'\)\)/);
});
