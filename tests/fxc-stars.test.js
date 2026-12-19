// STARS FOR TRACKER COMMANDS: kind 'fxc' in the favourites store (thunderplus-favs-v1), a FAVORITES group at the top of the FX command picker, a star on every row,
// the * key, bigger touch star targets, seeded defaults (only while no 'fxc' key was ever saved). Source checks always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
test('source: favs has the fxc kind seeded only when the key was never saved; same store key', () => {
  assert.match(src, /const FAVK = 'thunderplus-favs-v1';/);
  assert.match(src, /const FXC_STAR_DEF = \['TPO', 'ARP', 'DEL', 'RET'\];/);
  assert.match(src, /k === 'fxc' && o\[k\] === undefined \? FXC_STAR_DEF/);
  const m = src.match(/const FXC = \[([^\]]*)\]/); assert.ok(m);
  for (const n of ['TPO', 'ARP', 'DEL', 'RET']) assert.ok(m[1].includes("'" + n + "'"), n + ' is a real command');
});
test('source: the command picker builds FAVORITES first, a star per row, a * key, and picks through its own list', () => {
  const o = src.match(/function fxpOpen\(x, y, keepF\)\{[\s\S]*?\n\}\n/); assert.ok(o);
  assert.match(o[0], /heads\[1\] = 'FAVORITES'/); assert.match(o[0], /kind:'fxc'/);
  assert.match(src, /if \(k === '\*' && !fxp\.pre && !fxp\.tpre\)/);
  assert.match(src, /const f = \(fxp\.list \|\| FXLIST\)\[k\], \{x, y\} = fxp;/);
  assert.match(src, /\.fpi \.pfav::before\{content:none\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const KEY = 'thunderplus-favs-v1';
for (const [name, opts, touch] of [['843x543 touch dpr 2.625', { width: 843, height: 543, mobile: true, dpr: 2.625 }, true], ['1280x800 desktop', { width: 1280, height: 800 }, false]]) {
  test('in a real page (' + name + '): defaults, stars, FAVORITES, tap-star-does-not-pick, pick from FAVORITES, persistence, old data, * key', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts); let P = B.page;
    const names = async () => JSON.parse(await app(P, `JSON.stringify([...$('fxPickList').children].filter(e => e.classList.contains('fph') || e.classList.contains('fpi')).map(e => e.classList.contains('fph') ? '#' + e.textContent : e.querySelector('b').textContent))`));
    const open = async () => { await app(P, `last.fxc = FXC.indexOf('VOL'); go('phrase'); cs.phrase.x = 0; cs.phrase.y = 0; fxpOpen(PK.indexOf('fxc'), 0); 0`); await P.waitForTimeout(200); };
    try {
      await app(P, `localStorage.removeItem('${KEY}'); 0`); await P.reload(); await P.waitForTimeout(1500);
      const { dismissTour } = await import('./sweep/ui-lib.mjs'); await dismissTour(P);
      await app(P, `go('song'); 0`);
      // a fresh profile: the defaults, that group first
      await open(); let n = await names();
      assert.deepEqual(n.slice(0, 7), ['---', '#FAVORITES', 'TPO', 'ARP', 'DEL', 'RET', '#VOLUME AND PAN']);
      // FAVORITES in view when they fit together with the highlighted row; else the highlighted row is what is in view
      const vis = JSON.parse(await app(P, `JSON.stringify((() => { const L = $('fxPickList'), lr = L.getBoundingClientRect(), v = e => { const r = e.getBoundingClientRect(); return r.top >= lr.top - 1 && r.bottom <= lr.bottom + 1; }, its = L.querySelectorAll('.fpi'); return {top: L.scrollTop, fav: v(its[1]), on: v(its[fxp.i]), fit: its[fxp.i].getBoundingClientRect().bottom - L.getBoundingClientRect().top + L.scrollTop <= L.clientHeight}; })())`));
      assert.ok(vis.on, 'the highlighted row is in view'); if (vis.fit) assert.ok(vis.fav && vis.top === 0, 'FAVORITES in view when they fit with it'); if (!touch) assert.ok(vis.fit && vis.fav, 'fits on a computer');
      assert.equal(n.filter(x => x === 'TPO').length, 2, 'a starred command is also in its group');
      // keyboard: ArrowDown walks FAVORITES then the groups
      await app(P, `fxp.i = 0; fxpShow(true); 0`); await P.keyboard.press('ArrowDown'); await P.keyboard.press('ArrowDown');
      assert.equal(await app(P, `fxp.list[fxp.i]`), await app(P, `FXC.indexOf('ARP')`));
      // tapping a star toggles it and does not pick
      const star = P.locator('#fxPickList .fpi', { hasText: 'No command' }).first(); void star;
      const row = P.locator('#fxPickList .fpi').filter({ has: P.locator('b', { hasText: /^VOL$/ }) }).first();
      const sb = row.locator('.pfav'); const bx = await sb.boundingBox();
      if (touch) { const bb = await row.evaluate(e => { const b = e.querySelector('.pfav').getBoundingClientRect(), r = e.getBoundingClientRect(); return { w: b.width, h: b.height, rh: r.height, edge: Math.abs(r.right - b.right) }; }); assert.ok(bb.w >= 48 && bb.h >= 36 && bb.h >= bb.rh - 1 && bb.edge < 12 && bb.rh <= 44, JSON.stringify(bb)); }
      await sb.scrollIntoViewIfNeeded(); if (touch) await sb.tap(); else await sb.click();
      await P.waitForTimeout(250);
      assert.equal(await app(P, `fxp.open`), true, 'the picker stays open'); assert.equal(await app(P, `getCell('phrase', PK.indexOf('fxc'), 0)`), -1, 'nothing written');
      n = await names(); assert.deepEqual(n.slice(0, 8), ['---', '#FAVORITES', 'TPO', 'ARP', 'DEL', 'RET', 'VOL', '#VOLUME AND PAN']);
      assert.ok(bx);
      // persisted, and kept after a reload
      let st = JSON.parse(await app(P, `localStorage.getItem('${KEY}')`)); assert.deepEqual(st.fxc, ['TPO', 'ARP', 'DEL', 'RET', 'VOL']);
      await P.reload(); await P.waitForTimeout(1500); await dismissTour(P); await app(P, `go('song'); 0`);
      await open(); n = await names(); assert.equal(n[6], 'VOL');
      // pick from FAVORITES writes the command in the cell
      await P.locator('#fxPickList .fpi').nth(2).evaluate(e => e.dataset.k);   // row 2 = ARP in FAVORITES
      await app(P, `fxp.i = 2; fxpChoose(); 0`);
      assert.equal(await app(P, `FXC[getCell('phrase', PK.indexOf('fxc'), 0)]`), 'ARP');
      // * on the desktop keyboard stars the highlighted row (only in the picker)
      if (!touch) {
        await open(); await app(P, `fxp.i = fxp.list.indexOf(FXC.indexOf('PAN'), 1 + favs.list('fxc').length); fxpShow(true); 0`);
        await P.keyboard.press('*'); await P.waitForTimeout(250);
        st = JSON.parse(await app(P, `localStorage.getItem('${KEY}')`)); assert.ok(st.fxc.includes('PAN'));
        await P.keyboard.press('*'); await P.waitForTimeout(250);
        st = JSON.parse(await app(P, `localStorage.getItem('${KEY}')`)); assert.ok(!st.fxc.includes('PAN'), '* again takes it out');
      }
      // un-starring everything keeps the empty set (the defaults do not come back)
      for (const c of JSON.parse(await app(P, `JSON.stringify(favs.list('fxc'))`))) await app(P, `favs.toggle('fxc', '${c}'); 0`);
      await open(); n = await names(); assert.ok(!n.includes('#FAVORITES'));
      // old data with only the fx kind: still loads, command defaults show
      await app(P, `localStorage.setItem('${KEY}', JSON.stringify({fx:['rev']})); 0`); await P.close(); P = await B.ctx.newPage(); await P.goto(B.url); await P.waitForTimeout(2000); await dismissTour(P); await app(P, `go('song'); 0`);   // (a fresh page: the edited song would ask before a reload)
      assert.equal(await app(P, `JSON.stringify(favs.list('fx'))`), '["rev"]'); await open(); n = await names(); assert.deepEqual(n.slice(2, 6), ['TPO', 'ARP', 'DEL', 'RET']);
      // screenshots for the owner (only when asked for)
      if (process.env.STARS_SHOTS) await P.screenshot({ path: process.env.STARS_SHOTS + '/' + name.split(' ')[0] + '.png' });
    } finally { await B.close(); }
  });
}
