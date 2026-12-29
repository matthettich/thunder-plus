// E9: a navigation main.js cancels must leave "Save changes?" armed. Electron emits did-start-navigation BEFORE will-navigate, so only
// did-navigate (the new page is really there) may say the old page is gone.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), boot = require('./helpers/desk-main');

const emit = (m, name, ...a) => { if (m.wc[name]) m.wc[name](...a); };
test('a cancelled navigation keeps the close question', () => {
  const m = boot(); let prevented = false;
  emit(m, 'did-start-navigation', { isMainFrame: true, isSameDocument: false, url: 'app://thunder/index.html' });
  emit(m, 'will-navigate', { preventDefault() { prevented = true; } }, 'app://thunder/index.html');
  assert.equal(prevented, true);
  m.close(); assert.equal(m.closed, 0, 'held'); assert.equal(m.asks(), 1);
});
test('a reload that goes ahead waits for the new page’s ready before asking', () => {
  const m = boot();
  emit(m, 'did-start-navigation', { isMainFrame: true, isSameDocument: false }); emit(m, 'did-navigate', {}, 'app://thunder/index.html');
  m.close(); assert.equal(m.closed, 1); assert.equal(m.asks(), 0);
});
