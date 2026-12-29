// The standalone …chains and …waves editors with localStorage full (audit M6): the autosave failed without a word, so closing the
// editor lost everything since the last save. Run on the whole editor page (tests/helpers/editor-page.js).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const { editorPage } = require('./helpers/editor-page.js');

for (const ed of ['chains', 'waves']) {
  const open = o => { const E = editorPage(ed, o), ls = E.ctx.localStorage, set = ls.setItem; E.tick(); E.tick();
    E.warns = []; E.ctx.console.warn = (...a) => E.warns.push(a.join(' '));
    E.full = false; ls.setItem = (k, v) => { if (E.full) throw new Error('QuotaExceededError'); set(k, v); };
    E.edit = name => { E.ev(`doc.meta.name = ${JSON.stringify(name)}; store.touch()`); E.tick(); };
    E.banners = () => E.document.querySelectorAll('#storeB');
    return E; };
  test(ed + ' on its own: a failed autosave shows one notice, logs it once, and a save that works takes it away', () => {
    const E = open({}); E.edit('first'); assert.equal(E.banners().length, 0);
    E.full = true; E.edit('second'); E.edit('third');
    assert.equal(E.banners().length, 1); assert.match(E.banners()[0].textContent, /storage is full/);
    assert.equal(E.warns.filter(w => /could not save/.test(w)).length, 1);
    E.full = false; E.edit('fourth');
    assert.equal(E.banners().length, 0); assert.equal(JSON.parse(E.store[ed + '.patch']).meta.name, 'fourth');
    E.full = true; E.edit('fifth'); assert.equal(E.banners().length, 1, 'said again the next time');
  });
  test(ed + ' inside Thunder Plus: the song keeps the patch, so no notice', () => {
    let saved = null; const embed = { load: () => null, save: d => { saved = d; } };
    const E = open({ embed }); E.full = true; E.edit('inside');
    assert.equal(saved.meta.name, 'inside'); assert.equal(E.banners().length, 0);
  });
}
