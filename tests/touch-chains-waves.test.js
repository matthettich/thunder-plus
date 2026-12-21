// TOUCH PASS FOR …chains AND …waves (21 Dec 2026; owner's answers to docs/CHAINS-WAVES-TOUCH-AUDIT.md).
// Source pins run always; the real-page runs (headless Chrome, real touch events through CDP) are opt-in: TP_BROWSER_TESTS=1.
//   an armed cable stays armed through a pan and a pinch (Cancel chip, tap on the background lets go); a selected module moves by a drag on its body, an unselected one
//   lets the view pan; the jack picker connects the chosen jack; a new module lands in free space; Fit stops at 50% on a finger (the mouse keeps its floor);
//   the Flat grip's bar is one row; modules are 300 px wide on a finger; a mouse is unchanged.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), http = require('http');
const H = require('./helpers');
for (const ed of ['chains', 'waves']) {
  const src = H.read(ed + '/index.html');
  test(ed + ': touch pass source pins', () => {
    assert.match(src, /@media \(max-width: 640px\), \(pointer: coarse\) and \(max-width: 1100px\)\{/);
    assert.match(src, /mq = matchMedia\('\(max-width: 640px\), \(pointer: coarse\) and \(max-width: 1100px\)'\)/);
    assert.match(src, /\.node:not\(\.nwd\)\{width:300px\}/);
    assert.match(src, /\.ctxitem\{min-height:40px\}/);
    assert.match(src, /FIT_TOUCH_MIN = 0\.5/);
    assert.match(src, /if \(touches\.size !== 2 \|\| \(drag && !drag\.armed\)/, 'a pinch works while a cable is armed');
    assert.match(src, /if \(drag && !drag\.armed\) return;/, 'the background pans while a cable is armed');
    
    assert.match(src, /hit\.addEventListener\('dblclick'/, 'a double-click on a cable still removes it');
    assert.match(src, /else if \(isCoarse\(\) && !drawer\.classList\.contains\('collapsed'\)\) setDrawer\(false\);/);
    assert.match(src, /\[fx, fy\] = freeSpot\(type, cx, cy\)/);
  });
}
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const SHOTS = process.env.TOUCH_SHOTS || '';   // set to a directory to also save the three screenshots (Fold and Flat grip)
test('in a real page: armed cable, body drag, jack picker, spawn, Fit floor, one-row bar, desktop unchanged', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 600000 }, async () => {
  const { chromium } = await import(PW);
  const srv = http.createServer((q, r) => { let p = decodeURIComponent(new URL(q.url, 'http://x').pathname); if (p.endsWith('/')) p += 'index.html';
    fs.readFile(path.join(H.ROOT, path.normalize(p)), (e, d) => { if (e) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': p.endsWith('.html') ? 'text/html' : p.endsWith('.js') ? 'text/javascript' : p.endsWith('.wasm') ? 'application/wasm' : 'application/octet-stream' }); r.end(d); }); });
  await new Promise(ok => srv.listen(0, ok));
  const b = await chromium.launch({ executablePath: ['/usr/bin/google-chrome'].find(f => fs.existsSync(f)) });
  const SIZES = { fold: [380, 850], flat: [843, 543] };
  try {
    for (const ed of ['chains', 'waves']) {
      const open = async (touch, size) => {
        const [width, height] = size;
        const c = await b.newContext({ viewport: { width, height }, hasTouch: touch, isMobile: touch, deviceScaleFactor: touch ? 2.625 : 1 }), page = await c.newPage();
        const errs = []; page.on('pageerror', e => errs.push(e.message));
        await page.goto(`http://localhost:${srv.address().port}/${ed}/index.html`); await page.waitForTimeout(2200);
        const cdp = touch ? await c.newCDPSession(page) : null;
        const T = {
          send: (type, pts) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: pts.map(([x, y], i) => ({ x, y, id: i + 1 })) }),
          tap: async (x, y) => { await T.send('touchStart', [[x, y]]); await page.waitForTimeout(40); await T.send('touchEnd', []); await page.waitForTimeout(120); },
          drag: async (x0, y0, x1, y1, n = 8) => { await T.send('touchStart', [[x0, y0]]); for (let i = 1; i <= n; i++){ await T.send('touchMove', [[x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n]]); await page.waitForTimeout(16); } await T.send('touchEnd', []); await page.waitForTimeout(120); },
          pinch: async (cx, cy, d0, d1, n = 8) => { const at = d => [[cx - d / 2, cy], [cx + d / 2, cy]]; await T.send('touchStart', at(d0)); for (let i = 1; i <= n; i++){ await T.send('touchMove', at(d0 + (d1 - d0) * i / n)); await page.waitForTimeout(16); } await T.send('touchEnd', []); await page.waitForTimeout(120); },
        };
        return { c, page, errs, T };
      };
      const view = page => page.evaluate(() => { const m = /translate\(([-\d.]+)px, ?([-\d.]+)px\) scale\(([-\d.]+)\)/.exec(document.getElementById('world').style.transform) || []; return { x: +m[1], y: +m[2], z: +m[3] }; });
      const armed = page => page.evaluate(() => { const c = document.getElementById('cablechip'); return !!c && !c.hidden && document.querySelectorAll('.jack.target').length > 0; });
      const nCables = page => page.evaluate(() => document.querySelectorAll('#cablehits path.hit').length);
      const fit = async page => { await page.evaluate(() => document.getElementById('zoomfit').click()); await page.waitForTimeout(200); };
      // an output jack that is on screen, and a module (other than its own) wholly or partly on screen
      const pick = page => page.evaluate(() => {
        const vis = r => r.width > 0 && r.left > 4 && r.right < innerWidth - 4 && r.top > 40 && r.bottom < innerHeight - 4;
        const outs = [...document.querySelectorAll('.node .jack[data-dir="out"]')].filter(j => vis(j.getBoundingClientRect()));
        const j = outs[0]; if (!j) return null; const jr = j.getBoundingClientRect();
        return { id: j.dataset.id, port: j.dataset.port, x: jr.left + jr.width / 2, y: jr.top + jr.height / 2 };
      });
      // a spot of the background nowhere near a module or cable
      const bgSpot = page => page.evaluate(() => { const ws = document.getElementById('ws'), r = ws.getBoundingClientRect();
        for (let y = r.bottom - 70; y > r.top + 60; y -= 14) for (let x = r.left + 30; x < r.right - 30; x += 14) { const u = document.elementFromPoint(x, y); if (u && (u === ws || u.id === 'world' || u.id === 'cables') && !document.elementsFromPoint(x, y).some(e => e.closest && e.closest('.node, .hit, .hint, .dock, .cablechip, .jpick'))) { if ([...document.querySelectorAll('.node')].some(n => { const q = n.getBoundingClientRect(); return x > q.left - 28 && x < q.right + 28 && y > q.top - 28 && y < q.bottom + 28; })) continue; if ([...document.querySelectorAll('.jack')].some(j => { const q = j.getBoundingClientRect(); return q.width && Math.hypot(q.left + q.width / 2 - x, q.top + q.height / 2 - y) < 40; })) continue; return [x, y]; } }
        return null; });
      const bodySpot = (page, id) => page.evaluate(id => { const el = document.querySelector('.node[data-id="' + id + '"]'), bd = el.querySelector('.body'), r = bd.getBoundingClientRect(), z = el.getBoundingClientRect().width / el.offsetWidth; return [r.left + 4 * z, r.top + 4 * z]; }, id);
      const nodePos = (page, id) => page.evaluate(id => { const r = document.querySelector('.node[data-id="' + id + '"]').getBoundingClientRect(); return [r.left, r.top]; }, id);
      const shot = async (page, name) => { if (SHOTS) { fs.mkdirSync(SHOTS, { recursive: true }); await page.screenshot({ path: path.join(SHOTS, name) }); } };

      for (const [sizeName, size] of Object.entries(SIZES)) {
        // ---------- touch ----------
        const { c, page, errs, T } = await open(true, size);
        const tag = `${ed}/${sizeName}: `;
        // modules are 300 px wide on a finger; the Tips pill covers no jack
        assert.equal(await page.evaluate(() => document.querySelector('.node:not(.nwd)').offsetWidth), 300, tag + 'modules are 300 px wide on touch');
        assert.equal(await page.evaluate(() => { const p = document.getElementById('hint').getBoundingClientRect(); return [...document.querySelectorAll('.jack')].filter(j => { const r = j.getBoundingClientRect(); return r.width && r.left < p.right && r.right > p.left && r.top < p.bottom && r.bottom > p.top; }).length; }), 0, tag + 'the Tips pill covers no jack');
        // the bar is one row on a finger up to 1100 px (the Flat grip)
        const barH = await page.evaluate(() => document.querySelector('.bar').getBoundingClientRect().height);
        assert.ok(barH < 70, tag + 'the bar is one row (' + barH + ' px)');
        assert.ok(await page.evaluate(() => { const m = document.getElementById('morebtn'); return m.offsetWidth > 0; }), tag + 'the ⋯ button shows');
        // Fit stops at 50% on a finger
        await fit(page); const vf = await view(page); assert.ok(vf.z >= 0.499, tag + 'Fit floor 50% on touch, got ' + vf.z);
        await shot(page, `${ed}-${sizeName}-0-bar.png`);
        const s = await pick(page); assert.ok(s, tag + 'an output jack is on screen');
        // --- arm: tap an output jack
        await T.tap(s.x, s.y); assert.ok(await armed(page), tag + 'one tap arms the cable (chip shown, targets lit)');
        await shot(page, `${ed}-${sizeName}-1-armed.png`);
        // --- stays armed through a one-finger pan on the background
        const v0 = await view(page), bg = await bgSpot(page); assert.ok(bg, tag + 'a background spot');
        await T.drag(bg[0], bg[1], bg[0] + 40, bg[1] - 30); const v1 = await view(page);
        assert.ok(Math.abs(v1.x - v0.x) > 20 || Math.abs(v1.y - v0.y) > 15, tag + 'the one-finger pan moved the view');
        assert.ok(await armed(page), tag + 'still armed after a pan');
        // --- and through a pinch
        await T.pinch(size[0] / 2, size[1] / 2, 60, 140); const v2 = await view(page);
        assert.ok(Math.abs(v2.z - v1.z) > 0.05, tag + 'the pinch zoomed (' + v1.z + ' → ' + v2.z + ')');
        assert.ok(await armed(page), tag + 'still armed after a pinch');
        // --- a tap on empty background lets go (and adds no cable)
        await page.waitForTimeout(400); const n0 = await nCables(page), bg2 = await bgSpot(page);
        if (bg2) { await T.tap(bg2[0], bg2[1]); assert.ok(!(await armed(page)), tag + 'a tap on empty background disarms'); assert.equal(await nCables(page), n0); }
        // --- Cancel disarms
        await fit(page); const s2 = await pick(page); await T.tap(s2.x, s2.y); assert.ok(await armed(page), tag + 're-armed');
        const cc = await page.evaluate(() => { const r = document.querySelector('#cablechip .cccancel').getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; });
        await T.tap(cc[0], cc[1]); assert.ok(!(await armed(page)), tag + 'Cancel disarms'); assert.equal(await nCables(page), n0);
        // --- jack picker: arm, tap another module's body, pick a jack
        await fit(page); const s3 = await pick(page); await T.tap(s3.x, s3.y); assert.ok(await armed(page));
        const tgt = await page.evaluate(id => { const vis = n => { const r = n.getBoundingClientRect(); return r.left > 0 && r.left < innerWidth - 40 && r.top > 50 && r.top < innerHeight - 60; };
          const jacks = [...document.querySelectorAll('.jack, button, input, select, .port, .val')].map(j => j.getBoundingClientRect()).filter(q => q.width);   // (a touch is fuzzy: keep 20 px from anything a finger could be taken for)
          for (const nd of [...document.querySelectorAll('.node')].filter(n => n.dataset.id !== id && vis(n) && n.querySelector('.jack[data-dir="in"]'))) {
            const r = nd.getBoundingClientRect();
            for (let y = Math.max(r.top + 6, 56); y < Math.min(r.bottom - 6, innerHeight - 10); y += 10) for (let x = Math.max(r.left + 6, 6); x < Math.min(r.right - 6, innerWidth - 6); x += 10) {
              const u = document.elementFromPoint(x, y); if (!u || !nd.contains(u) || u.closest('input, select, button, .jack, .port, .val, .sechd, canvas, svg, .valedit, .cablechip')) continue;
              if (jacks.some(q => x > q.left - 20 && x < q.right + 20 && y > q.top - 20 && y < q.bottom + 20)) continue;
              return { id: nd.dataset.id, x, y };
            }
          } return null; }, s3.id);
        assert.ok(tgt, tag + 'a second module on screen');
        await T.tap(tgt.x, tgt.y);
        const pk = await page.evaluate(() => { const p = document.querySelector('.jpick'); return p ? [...p.querySelectorAll('.jprow')].map(r => ({ port: r.dataset.port, h: r.getBoundingClientRect().height, t: r.textContent })) : null; });
        assert.ok(pk && pk.length, tag + 'the jack picker opened');
        assert.ok(pk.every(r => r.h >= 40), tag + 'picker rows are large: ' + JSON.stringify(pk.map(r => r.h)));
        await shot(page, `${ed}-${sizeName}-2-picker.png`);
        await page.waitForTimeout(450);   // (the click that follows the opening tap is ignored for 400 ms)
        const choose = pk[pk.length - 1];
        const before = await nCables(page);
        await page.evaluate(port => document.querySelector('.jpick .jprow[data-port="' + port + '"]').click(), choose.port);
        await page.waitForTimeout(150);
        assert.equal(await nCables(page), before + 1, tag + 'the picker connected one cable');
        const last = await page.evaluate(() => { const hs = [...document.querySelectorAll('#cablehits path.hit')]; const c = hs[hs.length - 1]._cable; return { from: c.from, to: c.to }; });
        assert.deepEqual([last.from[0], last.from[1], last.to[0], last.to[1]], [s3.id, s3.port, tgt.id, choose.port], tag + 'the new cable runs from the armed jack to the chosen jack');
        assert.ok(!(await armed(page)) && !(await page.evaluate(() => !!document.querySelector('.jpick'))), tag + 'done: nothing armed, no picker');
        // --- a finger near (not on) a jack takes the jack (28 px floor at any zoom)
        await fit(page); const s4 = await pick(page);
        const near = await page.evaluate(() => { for (const jk of document.querySelectorAll('.node .jack')) { const q = jk.getBoundingClientRect(); if (!q.width || q.left < 20 || q.right > innerWidth - 20 || q.top < 60 || q.bottom > innerHeight - 20) continue; const x = q.left + q.width / 2, y = q.top + q.height / 2;
          for (const r of [9, 8, 10]) for (let a = 0; a < 360; a += 15) { const px = x + r * Math.cos(a * Math.PI / 180), py = y + r * Math.sin(a * Math.PI / 180), u = document.elementFromPoint(px, py); if (u && (u.id === 'ws' || u.id === 'world' || u.id === 'cables' || u.closest('.hit')) && !document.elementsFromPoint(px, py).some(e => e.closest && e.closest('.node, .jack, .dock, .hint'))) return [px, py]; } } return null; });
        assert.ok(near, tag + 'a spot 9 px from a jack');
        if (near) { await T.tap(near[0], near[1]); assert.ok(await armed(page), tag + 'a tap 9 px from a jack centre arms that jack'); await T.tap(...(await page.evaluate(() => { const r = document.querySelector('#cablechip .cccancel').getBoundingClientRect(); return [r.left + 10, r.top + 10]; }))); }
        // --- body drag: a selected module moves, an unselected one pans
        await fit(page); await page.waitForTimeout(100);
        const ids = await page.evaluate(() => [...document.querySelectorAll('.node')].filter(n => { const r = n.getBoundingClientRect(); return r.left > 8 && r.left < innerWidth - 80 && r.top > 50 && r.top < innerHeight - 120; }).map(n => n.dataset.id));
        assert.ok(ids.length >= 1, tag + 'a module on screen');
        const id1 = ids[0], bs = await bodySpot(page, id1);
        const p0 = await nodePos(page, id1), vv0 = await view(page);
        await T.drag(bs[0], bs[1], bs[0] + 12, bs[1] + 40);   // unselected: the view pans, the module does not move relative to the world
        const vv1 = await view(page), p1 = await nodePos(page, id1);
        assert.ok(Math.abs(vv1.y - vv0.y) > 20, tag + 'an unselected module body drag pans the view');
        assert.ok(await page.evaluate(id => !document.querySelector('.node[data-id="' + id + '"]').classList.contains('selected'), id1), tag + 'a pan does not select');
        await T.tap(bs[0] + 12, bs[1] + 40 - 0); // the module's body has moved by the pan; re-find it
        const bs2 = await bodySpot(page, id1); await T.tap(bs2[0], bs2[1]);
        assert.ok(await page.evaluate(id => document.querySelector('.node[data-id="' + id + '"]').classList.contains('selected'), id1), tag + 'a tap on the body selects it');
        const wp0 = await page.evaluate(id => { const n = document.querySelector('.node[data-id="' + id + '"]'); return [parseFloat(n.style.left), parseFloat(n.style.top)]; }, id1), vv2 = await view(page), bs3 = await bodySpot(page, id1);
        await T.drag(bs3[0], bs3[1], bs3[0] + 24, bs3[1] + 36);
        const wp1 = await page.evaluate(id => { const n = document.querySelector('.node[data-id="' + id + '"]'); return [parseFloat(n.style.left), parseFloat(n.style.top)]; }, id1), vv3 = await view(page);
        assert.ok(Math.hypot(wp1[0] - wp0[0], wp1[1] - wp0[1]) > 15, tag + 'a selected module moves by a body drag');
        assert.deepEqual([vv3.x, vv3.y], [vv2.x, vv2.y], tag + 'the view did not pan');
        // --- a drag on a slider still works the slider (chains/waves both have range inputs): a sideways drag changes the value, the module stays
        const sl = await page.evaluate(id => { const i = document.querySelector('.node[data-id="' + id + '"] input[type=range]'); if (!i) return null; const r = i.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2, v: i.value }; }, id1);
        if (sl && sl.y > 50 && sl.y < size[1] - 50) {
          const wq0 = await page.evaluate(id => document.querySelector('.node[data-id="' + id + '"]').style.left, id1);
          await T.drag(sl.x, sl.y, sl.x + 30, sl.y, 6);
          const after = await page.evaluate(id => ({ v: document.querySelector('.node[data-id="' + id + '"] input[type=range]').value, l: document.querySelector('.node[data-id="' + id + '"]').style.left }), id1);
          assert.notEqual(after.v, sl.v, tag + 'a drag on a slider changes the slider'); assert.equal(after.l, wq0, tag + 'and does not move the module');
        }
        // --- free spawn: three adds from the list never overlap
        const ids0 = await page.evaluate(() => [...document.querySelectorAll('.node')].map(n => n.dataset.id));
        for (const term of ed === 'chains' ? ['delay', 'reverb', 'chorus'] : ['filter', 'noise', 'envelope']) {
          await page.evaluate(() => document.getElementById('baradd').click()); await page.waitForTimeout(250);
          await page.evaluate(t => { const q = document.querySelector('.psearch'); q.value = t; q.dispatchEvent(new Event('input', { bubbles: true })); }, term); await page.waitForTimeout(250);
          const at = await page.evaluate(() => { const it = [...document.querySelectorAll('.pitem')].find(x => x.offsetParent && x.getBoundingClientRect().height > 0); if (!it) return null; it.scrollIntoView({ block: 'center' }); const r = it.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; });
          assert.ok(at, tag + 'the list offered a module for ' + term); await T.tap(at[0], at[1]);
          await page.waitForTimeout(300);
          assert.ok(await page.evaluate(() => document.getElementById('drawer').classList.contains('collapsed')), tag + 'the list closes after an add on a finger');
        }
        const ov = await page.evaluate(ids0 => { const rs = [...document.querySelectorAll('.node')].map(n => ({ id: n.dataset.id, l: parseFloat(n.style.left), t: parseFloat(n.style.top), w: n.offsetWidth, h: n.offsetHeight })); const bad = []; for (let i = 0; i < rs.length; i++) for (let j = i + 1; j < rs.length; j++) { const a = rs[i], b2 = rs[j]; if (a.l < b2.l + b2.w && a.l + a.w > b2.l && a.t < b2.t + b2.h && a.t + a.h > b2.t) if (!ids0.includes(a.id) || !ids0.includes(b2.id)) bad.push([a.id, b2.id]); } return { n: rs.length, bad }; }, ids0);
        assert.ok(ov.n >= 5, tag + 'modules were added (' + ov.n + ')');
        assert.deepEqual(ov.bad, [], tag + 'no new module overlaps another');
        // --- a long press opens menus whose rows are 40 px or more
        const bgm = await bgSpot(page);
        if (bgm) { await T.send('touchStart', [bgm]); await page.waitForTimeout(700); await T.send('touchEnd', []); await page.waitForTimeout(100);
          const rows = await page.evaluate(() => [...document.querySelectorAll('#ctxmenu:not([hidden]) .ctxitem')].map(r => r.getBoundingClientRect().height));
          assert.ok(rows.length && rows.every(h2 => h2 >= 39.5), tag + 'menu rows are at least 40 px: ' + rows); }
        assert.deepEqual(errs, [], tag + 'no page errors');
        await c.close();
      }
      // ---------- Fit floor: 50% on a finger, the mouse keeps going lower; a mouse is unchanged ----------
      { const { c, page, errs } = await open(false, [500, 320]);
        await fit(page); const v = await view(page); assert.ok(v.z < 0.45, ed + ': the mouse Fit still goes below 50% (' + v.z + ')');
        assert.equal(await page.evaluate(() => document.querySelector('.node:not(.nwd)').offsetWidth), 250, ed + ': modules stay 250 px with a mouse');
        assert.equal(await page.evaluate(() => !!document.getElementById('cablechip')), false);
        // a mouse drag on an unselected module's body selects, never pans or moves
        await page.evaluate(() => { document.getElementById('zoomfit').click(); }); await page.waitForTimeout(150);
        const id = await page.evaluate(() => document.querySelector('.node').dataset.id), bs = await bodySpot(page, id), vA = await view(page), pA = await nodePos(page, id);
        await page.mouse.move(bs[0], bs[1]); await page.mouse.down(); await page.mouse.move(bs[0] + 20, bs[1] + 20, { steps: 5 }); await page.mouse.up();
        const vB = await view(page), pB = await nodePos(page, id);
        assert.deepEqual([vB.x, vB.y], [vA.x, vA.y], ed + ': a mouse drag on a module body does not pan'); assert.deepEqual(pB, pA, ed + ': nor move it');
        assert.deepEqual(errs, []); await c.close(); }
    }
  } finally { await b.close(); srv.close(); }
});
