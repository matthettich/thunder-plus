// UNFOLDED PHRASE, FLAT GRIP (24 Dec 2026, design step 10): about 11 px text sized from the height, 32 rows at 843x543, A− A+ on the title line, a 5 x 56 px divider grip
// with 24 px to touch. A saved Arrange width still wins and a double tap still returns to automatic. Browser checks opt-in: TP_BROWSER_TESTS=1.
// TP_BASE_REF=<commit before the change> also compares the layouts that must not change.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), cp = require('child_process'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: the rule is the plain Phrase view in Flat grip; 32 rows, 11 px floor, height only', () => {
  assert.match(src, /const PH_UNFOLD = \{id:'uf', rows:32, min:11, max:13, lh:12 \/ 11, chrome:66, head:218\};/);
  assert.match(src, /ufActive\(\) \? PH_UNFOLD : ucActive\(\) \? PH_UNFOLDC : isMobile\(\) && !mqUnfolded\.matches \? PH_FOLDED : null : null;/);   // (the plain unfolded layout has its own rule between them since 28 Dec)
  assert.equal((src.match(/'thunderplus-arrange-w-fg-v1'/g) || []).length, 1, 'the saved width keeps its one key: nothing clears or migrates it');
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const flat = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1' };
const AK = 'thunderplus-arrange-w-fg-v1';
const lib = () => { process.env.PLAYWRIGHT = PW; return import('./sweep/ui-lib.mjs'); };
async function open(w, h, storage = flat, touch = true, base = null) {
  const m = await lib(), B = await m.boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2 } : {}) }), p = B.page;
  if (base) { await p.route(/\/index\.html/, r => r.fulfill({ contentType: 'text/html; charset=utf-8', body: base })); await p.reload(); await p.waitForTimeout(1500); await m.dismissTour(p); }
  const app = s => m.app(p, s), wait = (ms = 600) => p.waitForTimeout(ms);
  const go = async v => { await app(v === 'synth' ? "setView('synth'); 0" : `setView('tracker'); go('${v}'); 0`); await wait(); };
  await app('loadElectro(); 0'); await wait(900);
  return { B, p, app, go, wait, errors: () => m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)) };
}
const read = p => p.evaluate(() => {
  const g = document.getElementById('tGrid'), gr = g.getBoundingClientRect(), a = document.getElementById('tArrH').parentElement;
  const box = s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const b = e.getBoundingClientRect(); return [b.left, b.top, b.right, b.bottom].map(Math.round); };
  return { fs: parseFloat(document.getElementById('tScr').style.fontSize), rows: [...g.querySelectorAll(':scope > .ln')].slice(1).filter(l => l.getBoundingClientRect().bottom <= gr.bottom + 0.5).length,
    arr: a.offsetWidth, over: g.scrollWidth - g.clientWidth, uf: document.body.classList.contains('ufph'), grid: box('#tGrid'), grip: box('#tArrH'), scr: box('#tScr'), cmd: box('#tCmd'), pad: box('#tPad'), mst: box('#tArr .tagrid .ar b.gx') || box('#tArr .tagp b.gx') };
});

for (const [w, h, fsz] of [[843, 543, 11.3], [960, 690, 13]]) test(`${w}x${h}: about ${fsz} px, all 32 rows, no sideways scroll; the grip covers neither neighbour`, { skip, timeout: 120000 }, async () => {
  const t = await open(w, h);
  try {
    await t.go('phrase'); const r = await read(t.p);
    assert.ok(r.uf && Math.abs(r.fs - fsz) < 0.2 && r.fs >= 11, 'font ' + r.fs); assert.equal(r.rows, 32); assert.ok(r.over <= 0, 'sideways ' + r.over); assert.ok(r.arr >= 190);
    assert.equal(r.grip[2] - r.grip[0], 24); assert.ok(r.grip[2] <= r.grid[0] + 0.5, 'clear of the grid: ' + r.grip[2] + ' / ' + r.grid[0]); assert.ok(r.grip[0] >= r.mst[2] - 0.5, 'clear of Arrange\u2019s last track: ' + r.grip[0] + ' / ' + r.mst[2]);
    const bar = await t.p.evaluate(() => { const s = getComputedStyle(document.getElementById('tArrH'), '::after'); return [s.width, s.height, s.borderRadius]; });
    assert.deepEqual(bar, ['5px', '56px', '0px']);
    // the title line: 40 px tall touch areas that stay off the rows
    const hit = await t.p.evaluate(() => { const row0 = document.querySelectorAll('#tGrid > .ln')[1].getBoundingClientRect().top;
      return [...document.querySelectorAll('.tscr .thl .ufzm button, .tscr .thl .pvseg button')].map(e => { const b = e.getBoundingClientRect(), x = b.x + b.width / 2; let n = 0, low = 0; for (let y = 0; y < row0 + 20; y++) if (document.elementFromPoint(x, y + 0.5)?.closest('button') === e) { n++; low = y + 1; } return [n, low <= row0]; }); });
    assert.equal(hit.length, 4); for (const [n, clear] of hit) assert.ok(n >= 40 && clear, 'touch ' + JSON.stringify(hit));
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('A− A+ step TEXT SIZE by 10 % within 60 to 200 and Settings reads it; the column follows until Arrange is 190, then the text scrolls; Pattern view keeps PATTERN TEXT', { skip, timeout: 180000 }, async () => {
  const t = await open(843, 543);
  try {
    await t.go('phrase'); const a = await read(t.p);
    const tap = async d => { await t.p.locator(`.ufzm button[data-d="${d}"]`).tap(); await t.wait(500); };
    await tap(10); assert.equal(await t.app('tScale'), 110); assert.equal(await t.p.evaluate(() => localStorage.getItem('thunderplus-textsize-v1')), '110');
    const b = await read(t.p); assert.ok(Math.abs(b.fs - a.fs * 1.1) < 0.05); assert.ok(b.arr <= a.arr && b.arr >= 190);
    for (let i = 0; i < 12; i++) await tap(10);
    assert.equal(await t.app('tScale'), 200); const big = await read(t.p); assert.equal(big.arr, 190); assert.ok(big.over > 0 && big.rows < 32, JSON.stringify(big));
    for (let i = 0; i < 16; i++) await tap(-10);
    assert.equal(await t.app('tScale'), 60); assert.ok((await read(t.p)).fs < 7);
    for (let i = 0; i < 4; i++) await tap(10);
    const c = await read(t.p); assert.equal(c.fs, a.fs); assert.equal(c.arr, a.arr);
    await t.p.locator('.pvseg button[data-pv="pt"]').tap(); await t.wait(800);
    assert.equal(await t.p.locator('.ufzm').isVisible(), false); assert.equal((await read(t.p)).uf, false);
    await t.p.locator('.pvbar [data-pv="zin"]').tap(); await t.wait(); assert.equal(await t.app('tScale'), 100, 'Pattern view\u2019s own A+ leaves TEXT SIZE');
    await t.p.locator('.pvseg button[data-pv="ph"]').tap(); await t.wait(800); const d = await read(t.p); assert.equal(d.fs, a.fs, 'no size carried back'); assert.equal(d.arr, a.arr);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('the title line never wraps: 60 to 100 %, the master\u2019s phrase, and Arrange dragged to its widest while playing', { skip, timeout: 240000 }, async () => {
  for (const [w, h] of [[843, 543], [960, 690]]) {
    const t = await open(w, h);
    try {
      await t.go('phrase');
      const head = () => t.p.evaluate(() => { const hd = document.querySelector('.tscr .thd'), r = hd.getBoundingClientRect(), s = document.getElementById('tScr').getBoundingClientRect();
        return { h: Math.round(r.height), out: Math.max(...[...document.querySelectorAll('.tscr .thl .ufzm button, .tscr .thl .pvseg button')].map(e => Math.round(e.getBoundingClientRect().right - s.right))) }; });
      const h0 = (await head()).h, ok = async what => { const r = await head(); assert.ok(r.h <= h0 + 1 && r.out <= 0, `${w} ${what}: ` + JSON.stringify([h0, r])); };
      assert.ok(h0 <= 42, 'one line: ' + h0);
      for (let i = 0; i < 4; i++) { await t.p.locator('.ufzm button[data-d="-10"]').tap(); await t.wait(500); await ok((90 - i * 10) + ' %'); }
      for (let i = 0; i < 4; i++) { await t.p.locator('.ufzm button[data-d="10"]').tap(); await t.wait(300); }
      await t.app('cs.phrase.y = 0; cTrack = MT; draw(); 0'); await t.wait(700); await ok('master'); await t.app('cTrack = 0; draw(); 0'); await t.wait(500);
      await t.p.locator('#tSong').tap(); await t.wait(1200);
      const on = await t.app('tp.on');
      const b = await t.p.locator('#tArrH').boundingBox();
      await t.p.evaluate(([x, y]) => { const e = document.getElementById('tArrH'), f = (n, X) => e.dispatchEvent(new PointerEvent(n, { bubbles: true, cancelable: true, pointerId: 7, pointerType: 'touch', isPrimary: true, button: 0, buttons: 1, clientX: X, clientY: y }));
        f('pointerdown', x); for (let i = 1; i <= 12; i++) f('pointermove', x + i * 25); f('pointerup', x + 300); }, [b.x + b.width / 2, b.y + b.height / 2]);
      await t.wait(700); assert.ok(on, 'it is playing'); const r = await head(); assert.ok(r.out <= 0, `${w} dragged wide while playing: ` + JSON.stringify(r));
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  }
});

test('the first visit of each screen is the size of the second, from a start on the synth too', { skip, timeout: 240000 }, async () => {
  for (const [w, h] of [[843, 543], [960, 690]]) {
    const t = await open(w, h, { ...flat, 'thunderplus-view-v1': 'synth' });
    try {
      const first = {}, V = ['mixer', 'inst', 'fx', 'mod', 'project'];
      for (const v of V) { await t.go(v); const r = await read(t.p); first[v] = [r.fs, r.arr]; }
      await t.go('phrase'); const ph = await read(t.p);
      for (const v of [...V].reverse()) { await t.go(v); const r = await read(t.p); assert.deepEqual([r.fs, r.arr], first[v], `${w} ${v}`); assert.ok(r.arr >= 190); }
      await t.go('synth'); await t.go('phrase'); const again = await read(t.p); assert.deepEqual([again.fs, again.arr, again.rows], [ph.fs, ph.arr, ph.rows]);
      assert.equal(first.mod[1], ph.arr, 'one Arrange width on every screen');
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  }
});

test('a saved Arrange width wins and survives a reload; dragging leaves the text size; a double tap returns to automatic', { skip, timeout: 180000 }, async () => {
  const t = await open(843, 543);
  try {
    await t.go('phrase'); const auto = await read(t.p);
    const drag = async dx => { const g = (await read(t.p)).grip, x = (g[0] + g[2]) / 2, y = (g[1] + g[3]) / 2; await t.p.mouse.move(x, y); await t.p.mouse.down(); await t.p.mouse.move(x + dx, y, { steps: 8 }); await t.p.mouse.up(); await t.wait(900); };
    await drag(-20); assert.equal((await read(t.p)).arr, 190, 'narrower, down to 190');
    await drag(46); const wide = await read(t.p);
    assert.ok(wide.arr > auto.arr + 20, wide.arr + ' from ' + auto.arr); assert.equal(wide.fs, auto.fs); assert.ok(wide.over > 0, 'narrower than the text: sideways');
    const saved = await t.p.evaluate(k => localStorage.getItem(k), AK); assert.equal(+saved, wide.arr);
    await t.go('mixer'); assert.equal((await read(t.p)).arr, wide.arr); await t.go('phrase');
    await t.app('setTScale(130); 0'); await t.wait(); assert.equal((await read(t.p)).arr, wide.arr, 'TEXT SIZE does not move a saved width'); await t.app('setTScale(100); 0');
    await t.p.reload(); await t.wait(2000); await t.go('phrase'); assert.equal((await read(t.p)).arr, wide.arr, 'after a reload'); assert.equal(await t.p.evaluate(k => localStorage.getItem(k), AK), saved);
    const g = (await read(t.p)).grip, x = (g[0] + g[2]) / 2, y = (g[1] + g[3]) / 2;
    await t.p.mouse.click(x, y); await t.p.waitForTimeout(100); await t.p.mouse.click(x, y); await t.wait(1200);
    const back = await read(t.p); assert.equal(back.arr, auto.arr); assert.equal(back.fs, auto.fs);
    await drag(200); const max = await read(t.p); assert.equal(max.scr[2] - max.scr[0] <= 172, true, 'the widest Arrange leaves the column about 168 px'); assert.equal(max.fs, auto.fs);
    const bt = await t.p.evaluate(() => { const c = document.getElementById('tScr').getBoundingClientRect(); return [...document.querySelectorAll('.tscr .thl .ufzm button, .tscr .thl .pvseg button')].map(e => { const b = e.getBoundingClientRect(); return !e.offsetParent ? 'hidden' : e === document.elementFromPoint(b.x + b.width / 2, b.y + b.height / 2) && b.right <= c.right; }); });
    assert.deepEqual(bt, [true, true, 'hidden', 'hidden'], 'A\u2212 A+ still on screen; PHR | PAT hidden rather than on a second row (owner, 29 Dec)');
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('poly: all four note columns, Arrange stops at 190 and the rest scrolls sideways to the cursor', { skip, timeout: 120000 }, async () => {
  const t = await open(843, 543);
  try {
    await t.go('phrase'); await t.app('cTrack = polyFrom(); draw(); 0'); await t.wait(900);
    const r = await read(t.p); assert.equal(r.arr, 190); assert.ok(r.over > 0); assert.equal(r.rows, 32);
    await t.app('cs.phrase.x = 11; draw(); 0'); await t.wait();
    assert.ok(await t.p.evaluate(() => { const g = document.getElementById('tGrid').getBoundingClientRect(), c = document.querySelector('#tGrid span.cur').getBoundingClientRect(); return c.left >= g.left - 1 && c.right <= g.right + 1; }), 'the last column scrolled into view');
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

const REF = process.env.TP_BASE_REF;
test('before / after: folded, Flex with Arrange, the unfolded Current layout, the computer and Pattern view measure the same', { skip: skip || (!REF && 'set TP_BASE_REF'), timeout: 600000 }, async () => {
  const before = cp.execFileSync('git', ['show', REF + ':index.html'], { cwd: path.join(__dirname, '..'), maxBuffer: 1 << 26 }).toString();
  const desk = { 'thunderplus-platform-v1': 'desktop', 'thunderplus-welcome-v1': '1' }, { 'thunderplus-unfold-v1': _, ...mob } = flat;
  const CASES = [[475, 694, { ...mob, 'thunderplus-passport-v1': '1' }, true, ['phrase', 'pattern', 'mixer']], [843, 700, { ...mob, 'thunderplus-unfold-v1': '0' }, true, ['phrase', 'pattern', 'mixer']],
    [843, 900, { ...mob, 'thunderplus-flex-v1': 'arrange' }, true, ['phrase', 'mixer']], [1440, 900, desk, false, ['phrase', 'pattern', 'mixer', 'inst', 'fx', 'mod', 'project']], [1100, 800, desk, false, ['phrase', 'inst']],
    [843, 543, flat, true, ['pattern', 'song']], [960, 690, flat, true, ['pattern']]];
  for (const [w, h, st, touch, views] of CASES) {
    const got = [];
    for (const base of [before, null]) {
      const t = await open(w, h, st, touch, base), out = {};
      try {
        for (const v of views) {
          await t.go(v === 'pattern' ? 'phrase' : v); if (v === 'pattern' || v === 'phrase') { await t.p.locator(`.pvseg button[data-pv="${v === 'pattern' ? 'pt' : 'ph'}"]`).click(); await t.wait(900); }   // by the button, as a person does
          const r = await read(t.p); delete r.grip; delete r.mst; if (v === 'song') delete r.grid; out[v] = r;   // (the grip is what this step changes; Arrange's inside is 2 px narrower in Flat grip)
        }
      } finally { await t.B.close(); }
      got.push(out);
    }
    for (const v of views) assert.deepEqual(got[1][v], got[0][v], `${w}x${h} ${v} ${JSON.stringify(st)}`);
  }
});
