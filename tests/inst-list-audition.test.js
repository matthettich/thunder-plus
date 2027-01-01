// INST LIST CLICK AUDITIONS (15 Nov, owner: "make the instrument panel on the sidebar audition an instrument when clicked") AND STAYS ON THE
// SCREEN (1 Jan, owner: "let's stay on whatever page is in focus, but set the currently selected instrument"). Source-level pins plus the helper
// run in a vm; real page opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const fn = (name) => { const i = src.indexOf('function ' + name + '('); assert.ok(i > 0, name); let d = 0, j = src.indexOf('{', i);
  for (let k = j; k < src.length; k++) { if (src[k] === '{') d++; else if (src[k] === '}' && --d === 0) return src.slice(i, k + 1); } };

test('the INST LIST click sets the current instrument as instSet does (and auditions it), without opening a screen', () => {
  const m = src.match(/for \(const id of \['tInlSide', 'tInlPad'\]\)\{\n([\s\S]*?)\n\}\n/);
  assert.ok(m);
  assert.match(m[1], /\$\(id\)\.addEventListener\('click', e => \{[^\n]*instSet\(\+b\.dataset\.i, true\)/);
  assert.match(m[1], /'mousedown', e => \{ if \(e\.target\.closest\('\[data-i\]'\)\) e\.preventDefault\(\)/);
  assert.doesNotMatch(m[1], /\bgo\(/);
  assert.match(fn('instSet'), /cInst = last\.inst = i; instPicked = true; draw\(\); if \(aud\) inlAudition\(i\)/);
});
test('inlAudition plays the instrument once at the current octave\'s C, normal velocity, through the screen\'s track', () => {
  const calls = [], ctx = { kOct: 3, clamp: (v, a, b) => Math.min(b, Math.max(a, v)), keyPlayTrack: () => 5, preview: (...a) => { calls.push(a); } };
  vm.createContext(ctx); vm.runInContext(fn('inlAudition'), ctx);
  ctx.inlAudition(7);
  assert.deepEqual(calls, [[7, 36, -1, true, null, false, 5]]);
  ctx.preview = () => { throw new Error('no audio'); }; assert.doesNotThrow(() => ctx.inlAudition(1));
});

const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000 };
const desk = { 'thunderplus-instlist-v1': '1' }, mob = { ...desk, 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
for (const [name, w, h, storage, touch, list] of [['computer', 1600, 1000, desk, false, 'tInlSide'], ['phone layout, unfolded', 843, 543, { ...mob, 'thunderplus-unfold-v1': '0' }, true, 'tInlPad'],
  ['Flat grip', 843, 543, { ...mob, 'thunderplus-unfold-v1': '1' }, true, 'tInlPad']]) {
  test(`real page, ${name}: a click in the list keeps the screen, cursor and focus, and the next note uses that instrument`, opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: w, height: h, storage, mobile: touch, dpr: touch ? 2 : 1 });
    try {
      const P = B.page; await app(P, 'loadElectro(); 0'); await P.waitForTimeout(1200);
      const at = () => app(P, "JSON.stringify({view, tv, x: cs[tv].x, y: cs[tv].y, top: cs[tv].top, sx: cs.song.x, sy: cs.song.y, cTrack, cPhrase, apF, focus: document.activeElement.tagName + '#' + document.activeElement.id})");
      const press = async i => { const b = P.locator(`#${list} [data-i="${i}"]`); assert.ok(await b.isVisible(), `${list} row ${i} visible`); if (touch) await b.tap(); else await b.click(); await P.waitForTimeout(100); };
      let n = 1;
      for (const v of ['phrase', 'mixer', 'fx', 'song', 'inst']) {
        await app(P, `go('${v}'); ${v === 'phrase' ? 'cs.phrase.x = 0; cs.phrase.y = 3; draw();' : ''} 0`); await P.waitForTimeout(200);
        const before = await at(), i = ++n;
        await press(i);
        assert.equal(await at(), before, v + ': nothing moved');
        assert.deepEqual(await app(P, '[cInst, last.inst, instPicked]'), [i, i, true], v + ': current instrument');
        assert.equal(await P.evaluate(id => document.querySelector(`#${id} button.on`).dataset.i, list), String(i), v + ': marked in the list');
      }
      await app(P, "go('phrase'); cPhrase = 0x30; S.phrases[0x30] = freshPhrase(); cs.phrase.x = 0; cs.phrase.y = 2; draw(); 0");
      await press(7);
      await app(P, 'editTap(true); 0');
      assert.equal(await app(P, 'S.phrases[0x30][2][IC]'), 7, 'the next note entered uses it');
      if (!touch) {   // Arrange beside the phrase holds the keys: it keeps them
        await app(P, "apFocus('arr', true); draw(); 0");
        assert.equal(await app(P, 'apF'), 'arr'); const before = await at();
        await press(4);
        assert.equal(await at(), before, 'Arrange keeps the keys'); assert.equal(await app(P, 'cInst'), 4);
      }
    } finally { await B.close(); }
  });
}
