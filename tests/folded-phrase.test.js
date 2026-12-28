// FOLDED PHRASE (24 Dec 2026, design step 9): the Phrase view on a phone under 600 px: about 12 px text and 16 rows, columns across the width, a one-row song strip,
// PIN on the title line, key hints behind "?". Browser checks opt-in: TP_BROWSER_TESTS=1. TP_BASE_REF=<commit before the change> also compares every other layout with it.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), cp = require('child_process'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: the rule is the plain Phrase view on the Mobile setup under 600 px; 16 rows, 11 px floor', () => {
  assert.match(src, /const PH_FOLDED = \{id:'fp', rows:16, min:11, max:13, /);
  assert.ok(src.includes("const phRule = () => view === 'tracker' && tv === 'phrase' && !spOn && !pvActive() ? ufActive() ? PH_UNFOLD : ucActive() ? PH_UNFOLDC : isMobile() && !mqUnfolded.matches ? PH_FOLDED : null : null;"));
});
test('source: KEY HINTS starts off only on a new install on the Mobile setup, and a saved choice wins', () => {
  assert.match(src, /window\.tpFresh = !Object\.keys\(localStorage\)\.some/);
  assert.match(src, /if \(window\.tpFresh && isMobile\(\) && localStorage\.getItem\(KHK\) == null\)\{ keyHints = false; localStorage\.setItem\(KHK, '0'\); \}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1', 'thunderplus-welcome-v1': '1', 'thunderplus-keyhints-v1': '0', 'thunderplus-passport-v1': '1' };
const lib = () => { process.env.PLAYWRIGHT = PW; return import('./sweep/ui-lib.mjs'); };
async function open(w, h, storage = mob, touch = true, base = null) {
  const m = await lib(), B = await m.boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2 } : {}) }), p = B.page;
  if (base) { await p.route(/\/index\.html/, r => r.fulfill({ contentType: 'text/html; charset=utf-8', body: base })); await p.reload(); await p.waitForTimeout(1500); await m.dismissTour(p); }
  const app = s => m.app(p, s);
  const wait = (ms = 500) => p.waitForTimeout(ms);
  const go = async v => { await app(v === 'synth' ? "setView('synth'); 0" : `setView('tracker'); go('${v}'); 0`); await wait(); };
  await app('loadElectro(); 0'); await wait(800);
  return { B, p, app, go, wait, errors: () => m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)) };
}
const read = p => p.evaluate(() => {
  const box = s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const b = e.getBoundingClientRect(); return [b.x, b.y, b.width, b.height].map(Math.round); };
  const g = document.getElementById('tGrid'), gr = g.getBoundingClientRect(), lines = [...g.querySelectorAll(':scope > .ln')];
  const rows = lines.slice(1).filter(l => l.getBoundingClientRect().bottom <= gr.bottom + 0.5);
  return { fs: parseFloat(document.getElementById('tScr').style.fontSize), rows: rows.length, rowH: rows[0] && Math.round(rows[0].getBoundingClientRect().height),
    fold: document.body.classList.contains('foldph'), fprh: g.style.getPropertyValue('--fprh'), cmd: box('#tCmd'), pad: box('#tPad'), scr: box('#tScr'), thd: box('.thd'), grid: box('#tGrid'), info: box('#tScr .tinfo'), strip: box('#apStrip'),
    over: g.scrollWidth - g.clientWidth, cells: lines[1] ? [...lines[1].querySelectorAll('span[data-x]')].map(e => { const b = e.getBoundingClientRect(); return [Math.round(b.left), Math.round(b.right)]; }) : [] };
});

test('475x694: about 12 px, 16 rows of 13 px, columns across the width; 416x657: 11 px and fewer rows', { skip, timeout: 120000 }, async () => {
  for (const [w, h, fsz, rows] of [[475, 694, 12.1, 16], [416, 657, 11, 15]]) {
    const t = await open(w, h);
    try {
      await t.go('phrase'); const r = await read(t.p);
      assert.ok(r.fold && Math.abs(r.fs - fsz) < 0.2, w + ' font ' + r.fs); assert.equal(r.rows, rows, w + ' rows');
      assert.equal(r.cells.length, 9, 'note, V, I, three effects with their values'); assert.ok(r.over <= 0, 'no sideways scroll');
      assert.ok(r.cells[8][1] > w - 16, 'the last column reaches the right edge: ' + r.cells[8][1]);
      assert.equal(r.strip[3], 28); assert.equal(r.thd[3], 28);
      assert.equal(await t.p.evaluate(() => document.querySelectorAll('#apStrip .apsr').length), 1, 'one strip row');
      assert.equal(await t.p.evaluate(() => document.querySelectorAll('#apStrip .apsr b').length), 17, '16 tracks and the master');
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  }
});

test('the size holds through PHRASE | PATTERN, other screens, the synth, unfold / fold and a first visit from the synth; TEXT SIZE scales it', { skip, timeout: 180000 }, async () => {
  const t = await open(475, 694, { ...mob, 'thunderplus-view-v1': 'synth' });
  try {
    await t.go('phrase'); const a = await read(t.p);
    const same = async why => { const r = await read(t.p); assert.equal(r.fs, a.fs, why); assert.equal(r.fprh, a.fprh, why); assert.equal(r.rows, a.rows, why); };
    await t.p.click('.pvseg button[data-pv="pt"]'); await t.wait(); assert.equal((await read(t.p)).fold, false, 'Pattern view keeps its own size');
    await t.p.click('.pvseg button[data-pv="ph"]'); await t.wait(); await same('after PATTERN');
    for (const v of ['mixer', 'song', 'inst', 'fx']) { await t.go(v); assert.equal((await read(t.p)).fold, false, v); await t.go('phrase'); await same('after ' + v); }
    await t.go('synth'); await t.go('phrase'); await same('after the synth');
    await t.p.setViewportSize({ width: 843, height: 700 }); await t.wait(900); const u = await read(t.p); assert.ok(!u.fold, 'unfolded: not the folded rule (the unfolded phone has its own since 28 Dec)');
    await t.p.setViewportSize({ width: 475, height: 694 }); await t.wait(900); await same('folded again');
    for (const [v, k] of [[60, 0.6], [150, 1.5], [200, 2]]) { await t.app(`setTScale(${v}); 0`); await t.wait(); const r = await read(t.p); assert.ok(Math.abs(r.fs - a.fs * k) < 0.05, v + ' % ' + r.fs); }
    await t.app('setTScale(100); 0'); await t.wait(); await same('100 % again');
    await t.app('setKeyHints(true); 0'); await t.wait(900); const on = await read(t.p); assert.equal(on.fs, a.fs, 'KEY HINTS on: same text, fewer rows'); assert.ok(on.rows < a.rows);
    assert.equal(await t.p.locator('#fpQ').isVisible(), false); assert.equal(await t.p.locator('#tHint').isVisible(), true);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('poly tracks keep all four note columns and every other column on screen; FOLLOW and the cursor stay in view; 64 rows', { skip, timeout: 120000 }, async () => {
  for (const [w, h] of [[475, 694], [416, 657]]) {
    const t = await open(w, h);
    try {
      await t.go('phrase'); await t.app('cTrack = polyFrom(); draw(); 0'); await t.wait();
      const r = await read(t.p); assert.equal(r.cells.length, 12, '4 notes + V, I, 3 x (command, value)'); assert.ok(r.over <= 0, 'no sideways scroll: ' + r.over);
      for (let i = 1; i < 12; i++) assert.ok(r.cells[i][0] >= r.cells[i - 1][1] - 3, 'no overlap at ' + i);
      await t.app('cTrack = 0; S.plen ? 0 : 0; cs.phrase.y = 0; draw(); 0');
      const vis = sel => t.p.evaluate(s => { const g = document.getElementById('tGrid').getBoundingClientRect(), e = document.querySelector(s); if (!e) return false; const b = e.getBoundingClientRect(); return b.top >= g.top - 0.5 && b.bottom <= g.bottom + 0.5; }, sel);
      for (let i = 0; i < 24; i++) await t.app("dirPress('down'); 0").catch(() => {});
      await t.wait(); assert.ok(await vis('#tGrid span.cur'), 'the cursor scrolled into view');
      await t.app("followMode = 2; followOn = true; cs.phrase.y = 0; cs.phrase.top = 0; draw(); 0"); await t.p.locator('#tSong').click(); await t.wait(2500);
      assert.ok(await vis('#tGrid span.rn.pl'), 'the playing row is in view');
      await t.p.locator('#tSong').click();
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  }
});

test('every visible cell is hit by its own tap, edge to edge (nothing over the rows), mono and poly', { skip, timeout: 120000 }, async () => {
  for (const [w, h] of [[475, 694], [416, 657]]) {
    const t = await open(w, h);
    try {
      await t.go('phrase');
      for (const tr of ['0', 'polyFrom()']) {
        await t.app(`cTrack = ${tr}; draw(); 0`); await t.wait();
        const bad = await t.p.evaluate(() => { const g = document.getElementById('tGrid').getBoundingClientRect(), out = []; let n = 0;
          for (const c of document.querySelectorAll('#tGrid span[data-x]')) { const b = c.getBoundingClientRect(); if (b.bottom > g.bottom + 0.5) continue; n++;
            for (const [x, y] of [[b.left + 2, b.top + 2], [b.right - 2, b.top + 2], [b.left + 2, b.bottom - 2], [b.right - 2, b.bottom - 2], [(b.left + b.right) / 2, (b.top + b.bottom) / 2]])
              if (document.elementFromPoint(x, y) !== c) { out.push(c.dataset.x + ':' + c.dataset.y); break; } }
          return n > 100 ? out : ['only ' + n]; });
        assert.deepEqual(bad, [], w + ' ' + tr);
      }
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  }
});

test('PIN on the title line, the strip (tap moves round the song, ink frame, pages above 16 tracks) and "?"', { skip, timeout: 120000 }, async () => {
  const t = await open(475, 694);
  try {
    await t.go('phrase');
    const pin = t.p.locator('.thd .fppin'); assert.equal(await pin.isVisible(), true); assert.equal(await t.p.locator('#apStrip .appin').count(), 0);
    const hit = (s, dy) => t.p.evaluate(([s, dy]) => { const e = document.querySelector(s), b = e.getBoundingClientRect(); return e === document.elementFromPoint(b.x + b.width / 2, b.y + b.height / 2 + dy); }, [s, dy]);
    for (const dy of [-13, 0, 13]) assert.ok(await hit('.thd .fppin', dy), 'PIN takes the whole 28 px title row ' + dy);
    for (const dy of [-10, 0, 10]) assert.ok(await hit('#fpQ', dy), '"?" takes the whole status line ' + dy);
    assert.ok(await t.p.evaluate(() => { const q = document.getElementById('fpQ'), b = q.getBoundingClientRect(); return document.elementFromPoint(b.left - 50, b.y + b.height / 2) === q; }), '"?" reaches left');
    await t.p.locator('#apStrip b[data-t="2"]').tap(); await t.wait();
    assert.equal(await t.p.evaluate(() => document.body.classList.contains('apfs')), true);
    assert.equal(await t.p.evaluate(() => getComputedStyle(document.getElementById('apStrip')).outlineStyle), 'solid', 'the frame while moving');
    await t.p.locator('#apStrip b[data-t="2"]').tap(); await t.wait(); assert.equal(await t.app('cs.song.x'), 2);
    await pin.tap(); await t.wait(); assert.equal(await pin.getAttribute('aria-pressed'), 'true'); assert.equal(await t.p.evaluate(() => document.body.classList.contains('apfs')), true, 'PIN does not hand the keys back');
    await pin.tap(); await t.wait(); assert.equal(await pin.getAttribute('aria-pressed'), 'false');
    // "?"
    const help = t.p.locator('#fpHelp'); assert.equal(await help.isVisible(), false); assert.equal(await t.p.locator('#tHint').isVisible(), false);
    await t.p.locator('#fpQ').tap(); await t.wait(); assert.equal(await help.isVisible(), true);
    const L = await t.p.evaluate(() => ({ n: document.querySelectorAll('#fpHelp .fphl > div').length, fs: getComputedStyle(document.querySelector('#fpHelp')).fontSize, x: document.querySelector('#fpHelp .fphh button').getBoundingClientRect().height }));
    assert.ok(L.n > 4 && L.fs === '12px' && L.x >= 40, JSON.stringify(L));
    await t.p.locator('#fpHelp .fphh button').tap(); assert.equal(await help.isVisible(), false);
    // pages
    await t.app('S.ntr = 32; delete S.nmono; draw(); 0');
    if (await t.app('ntr()') === 32) {
      await t.wait(); assert.equal(await t.p.locator('#apStrip b[data-t]').count(), 17);
      await t.p.locator('#apStrip b.pg').tap(); await t.wait(); assert.ok(await t.app('cs.song.x') >= 16); assert.equal(await t.p.locator('#apStrip b[data-t="17"]').count(), 1);
    } else assert.fail('could not set 32 tracks');
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('a new install on a phone starts with "?"; an install that never chose keeps the hint line', { skip, timeout: 120000 }, async () => {
  const fresh = await open(475, 694, null);
  try { assert.equal(await fresh.p.evaluate(() => localStorage.getItem('thunderplus-keyhints-v1')), '0'); } finally { await fresh.B.close(); }
  const { 'thunderplus-keyhints-v1': _, ...old } = mob;
  const m = await lib(), B = await m.boot({ width: 475, height: 694, mobile: true, dpr: 2 });
  try {
    await B.page.evaluate(s => { localStorage.clear(); for (const k in s) localStorage.setItem(k, s[k]); }, old); await B.page.reload(); await B.page.waitForTimeout(1500);
    assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-keyhints-v1')), null);
    assert.equal(await B.page.evaluate(() => document.body.classList.contains('nohints')), false);
  } finally { await B.close(); }
});

const REF = process.env.TP_BASE_REF;
test('before / after: every other layout measures the same, and the folded Phrase view does not move the pad or the command bar', { skip: skip || (!REF && 'set TP_BASE_REF'), timeout: 600000 }, async () => {
  const before = cp.execFileSync('git', ['show', REF + ':index.html'], { cwd: path.join(__dirname, '..'), maxBuffer: 1 << 26 }).toString();
  const desk = { 'thunderplus-platform-v1': 'desktop', 'thunderplus-welcome-v1': '1', 'thunderplus-keyhints-v1': '1' }, on = { ...mob, 'thunderplus-keyhints-v1': '1' };
  const CASES = [[475, 694, mob, true, ['song', 'inst', 'mixer', 'fx', 'mod', 'pattern', 'phrase']], [416, 657, mob, true, ['pattern', 'phrase']], [475, 694, on, true, ['pattern', 'phrase']],
    [843, 543, { ...on, 'thunderplus-unfold-v1': '1' }, true, ['pattern']], [843, 700, { ...on, 'thunderplus-unfold-v1': '0' }, true, ['phrase', 'pattern']],
    [1440, 900, desk, false, ['phrase', 'pattern']], [1100, 800, desk, false, ['phrase']], [475, 694, desk, false, ['phrase']]];
  for (const [w, h, st, touch, views] of CASES) {
    const got = [];
    for (const base of [before, null]) {
      const t = await open(w, h, st, touch, base), out = {};
      try {
        for (const v of views) {
          await t.go(v === 'pattern' ? 'phrase' : v); if (v === 'pattern' || v === 'phrase') { await t.app(`pvSetMode(${v === 'pattern'}); 0`); await t.wait(900); }   // as the button does (a forced refit before the column had settled measured the wrong width, design step 10)
          const r = await read(t.p); delete r.fprh; out[v] = r;
        }
      } finally { await t.B.close(); }
      got.push(out);
    }
    for (const v of views) {
      const [a, b] = [got[0][v], got[1][v]];
      if (b.fold) { assert.deepEqual([b.cmd, b.pad, b.scr], [a.cmd, a.pad, a.scr], `${w}x${h} ${v}: pad, command bar and screen`); assert.ok(b.fs > a.fs, 'larger text'); }
      else { delete a.fold; delete b.fold; assert.deepEqual(b, a, `${w}x${h} ${v} ${JSON.stringify(st)}`); }
    }
  }
});
