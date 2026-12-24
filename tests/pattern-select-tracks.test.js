// SELECT ACROSS TRACKS (23 Dec, owner: "if I try to select across tracks, my selection is cleared"; SEL "should apply to the same
// section of the new pattern if you change patterns"). Source checks, then (opt-in, TP_BROWSER_TESTS=1) a real page on a phone-sized
// window with Flat grip on and off, and a desktop one.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const src = H.read('index.html');

test('source: moving keeps a phrase selection; the cross-track paths are wired', () => {
  assert.match(src, /if \(selA\) selCarry\(p, prow\);\n  cTrack = t; cPhrase = p; cs\.song\.x = t; cs\.song\.y = y; arrV\.pg = false;/);
  assert.match(src, /selSpan\(\) \|\| \[\] : null;/);
  assert.match(src, /if \(clip\.multi\) return spanPaste\(\);/);
  assert.match(src, /if \(tv === 'phrase' && \(selA\.t0 != null \|\| selA\.pat\) && selSpan\(\)\) return spanCopy\(cut\);/);
  assert.match(src, /clip = \{v:'phrase', x0:0, d:\[\], line:false, multi\};/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', path.join(H.ROOT, 'node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
const opt = {skip:!process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout:480000};
const base = {'thunderplus-welcome-v1':'1', 'thunderplus-seen-build':'9999'};

// Tracks 1-8 (01-04 mono, 05-08 poly, 03 a bus) with a block on song rows 0, 1 and 2; row 2's patterns are 8 rows long.
// Phrase of track t on row y: 100 + y*10 + t. Row r holds note 30+t+r (poly tracks a second note), FX1 on every track.
const SETUP = `(() => {
  S.ntr = 8; S.nmono = 4; S.chainOn = S.chainOn || []; S.chainOn[0] = 1; S.chainOn[2] = 1;
  S.chainPatch = {format:'chains.patch', modules:[{id:'a', type:'trackIn', params:{track:1}}, {id:'b', type:'chainOut', params:{track:3}}], cables:[{from:['a', 'out'], to:['b', 'in']}]};
  for (let y = 0; y < 4; y++) for (let t = 0; t <= MT; t++) S.song[y][t] = -1;
  for (let y = 0; y < 3; y++) for (let t = 0; t < 8; t++){ const p = 100 + y * 10 + t, c = 100 + y * 10 + t;
    S.phrases[p] = freshPhrase(); S.plen[p] = y === 2 ? 8 : 32; S.chains[c] = Array.from({length:16}, (_, i) => i ? [-1, 0] : [p, 0]); S.song[y][t] = c;
    if (y === 0) for (let r = 0; r < 32; r++){ const q = S.phrases[p][r]; if (t !== 2){ q[0] = 30 + t + r; q[IC] = 0; if (t >= 4) q[1] = 60 + r; } q[FX0] = 1; q[FX0 + 1] = t * 10 + r % 10; } }
  pendPlace = null; cSect = 100; cPhrase = 100; cTrack = 0; cs.song.x = 0; cs.song.y = 0; cs.phrase.x = 0; cs.phrase.y = 4; cs.phrase.top = 0; selA = null; clip = null;
  setView('tracker'); go('phrase'); pvSetMode(true); pvGo(0, 0, 0, 4); saveSong(); draw(); return [ntr(), pvActive(), isBusT(2), isPolyT(4), isPolyT(3)].join(); })()`;

async function run(w, h, mobile, unfold) {
  process.env.PLAYWRIGHT = PW; const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const storage = {...base, 'thunderplus-platform-v1':mobile ? 'mobile' : 'desktop', 'thunderplus-unfold-v1':unfold, 'thunderplus-input-v1':mobile ? 'pad' : 'keys', 'thunderplus-cmd-v1':'1'};
  const B = await boot({width:w, height:h, storage, mobile, dpr:mobile ? 2 : 1}), page = B.page;
  const E = async s => app(page, s), J = async s => JSON.parse(await app(page, `JSON.stringify(${s})`)), wait = (ms = 350) => page.waitForTimeout(ms);
  const tag = `${w}x${h} unfold ${unfold}`;
  try {
    assert.equal(await E(SETUP), '8,true,true,true,false', tag); await wait(900);
    takeErrors(B.errors);
    const st = () => J(`{t:cTrack, y:cs.phrase.y, x:cs.phrase.x, row:cs.song.y, sel:selA ? Object.assign({}, selA, {r:selRect(), span:selSpan()}) : null}`);
    const lit = () => J(`[...new Set([...grid.querySelectorAll('.sel[class*=pvt]')].map(e => +e.className.match(/pvt(\\d+)/)[1]))].sort((a, b) => a - b)`);
    const snap = () => J(`[0, 1, 2].map(y => [0,1,2,3,4,5,6,7].map(t => S.phrases[100 + y * 10 + t].slice(0, 32)))`);
    const tapEl = async (sel) => { const box = await page.locator(sel).first().boundingBox(); assert.ok(box, tag + ': ' + sel); const x = box.x + box.width / 2, y = box.y + box.height / 2; if (mobile) await page.touchscreen.tap(x, y); else await page.mouse.click(x, y); await wait(); };
    const press = async (dir) => { if (mobile) await tapEl(`#tPad .k[data-b=${dir}], .k[data-b=${dir}]:visible`); else { await page.keyboard.press('Shift+Arrow' + dir[0].toUpperCase() + dir.slice(1)); await wait(150); } };
    const sel = async () => { await tapEl('#tCmd button[data-c=sel]'); };
    const cmd = async c => { await E(`cmdAction('${c}'); 0`); await wait(700); };
    const undo = async () => { await E('undoStep(-1); 0'); await wait(900); };
    const rows = (s, y, t, a, b) => s[y][t].slice(a, b + 1);

    // SEL, two rows down, then ▶ across into tracks 2 and 3: the selection stays and takes them in
    await sel(); assert.ok((await st()).sel, tag + ': SEL on'); await press('down'); await press('down');
    let s = await st(); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [4, 6], tag);
    for (let i = 0; i < 30 && (await st()).t < 2; i++) await press('right');
    s = await st(); assert.equal(s.t, 2, tag + ': on track 3'); assert.deepEqual(s.sel.span, [0, 1, 2], tag); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [4, 6], tag);
    assert.deepEqual(await lit(), [0, 1, 2], tag + ': highlight on all three');
    // back to the anchor track: an ordinary column selection again
    for (let i = 0; i < 30 && (await st()).t > 0; i++) await press('left');
    s = await st(); assert.equal(s.sel.span, null, tag); assert.ok(s.sel.r.x1 < 11, tag + ': columns again');
    // a tap (desktop: Shift-click) on another track extends
    if (mobile) await tapEl('.ln > span.pvt2:text-matches("^ *[0-9A-F-]")');
    else { await page.keyboard.down('Shift'); await tapEl('.ln > span.pvt2:text-matches("^ *[0-9A-F-]")'); await page.keyboard.up('Shift'); }
    s = await st(); assert.equal(s.t, 2, tag + ': tapped track 3'); assert.deepEqual(s.sel.span, [0, 1, 2], tag + ': tap extends');
    await E(`pvGo(2, 0, 'last', 6); 0`); await wait();
    if (mobile) { await E('grid.scrollLeft = 0; 0'); await wait(); fs.mkdirSync('/tmp/shots', {recursive:true}); await page.screenshot({path:`/tmp/shots/sel-grip-${unfold === '1' ? 'on' : 'off'}.png`}); }

    // copy three tracks, move to song row 1 (its patterns are empty), paste at track 1
    await cmd('copy'); let cl = await J('clip'); assert.equal(cl.multi.length, 3, tag); assert.equal((await st()).sel, null);
    await E(`pvGo(0, 1, 0, 8); 0`); await wait(900); const before = await snap();
    await cmd('paste'); let now = await snap();
    for (const t of [0, 1]) assert.deepEqual(rows(now, 1, t, 8, 10).map(r => [r[0], r[6], r[7]]), rows(before, 0, t, 4, 6).map(r => [r[0], r[6], r[7]]), tag + ': pasted track ' + (t + 1));
    assert.deepEqual(rows(now, 1, 2, 8, 10).map(r => r[7]), rows(before, 0, 2, 4, 6).map(r => r[7]), tag + ': the bus commands');
    assert.deepEqual(now[1][3], before[1][3], tag + ': track 4 untouched'); assert.deepEqual(now[0], before[0]);
    await undo(); assert.deepEqual(await snap(), before, tag + ': one undo takes the whole paste back');

    // bus and mono targets: tracks 4 (mono), 5, 6 (poly) copied onto tracks 2 (mono), 3 (bus), 4 (mono)
    await E(`pvGo(3, 0, 0, 0); toggleSel(); pvGo(5, 0, 'last', 1); 0`); await wait(); await cmd('copy');
    await E(`pvGo(1, 1, 0, 0); 0`); await wait(900); const b2 = await snap(); await cmd('paste'); now = await snap();
    assert.deepEqual(now[1][1][0].slice(0, 2), [33, -1], tag + ': mono from mono');
    assert.deepEqual(now[1][2][0].slice(0, 6), b2[1][2][0].slice(0, 6), tag + ': a bus takes no notes'); assert.equal(now[1][2][0][7], 40, tag + ': but the commands');
    assert.deepEqual(now[1][3][0].slice(0, 2), [35, -1], tag + ': a chord on a mono track: its first note');
    await undo(); assert.deepEqual(await snap(), b2, tag);
    // past the last track and into an empty block: skipped, said
    await E(`S.song[1][7] = -1; pvGo(6, 1, 0, 0); 0`); await wait(900); const b3 = await snap(); await cmd('paste'); now = await snap();
    assert.equal(now[1][6][0][0], 33, tag); assert.deepEqual(now[1][7], b3[1][7], tag + ': no block, nothing written');
    assert.match(await E(`$('toast').textContent`), /skipped .*no block.*the master/, tag);
    await E(`S.song[1][7] = 117; 0`);

    // clear, cut, transpose: each one undo step
    const start = async () => { await E(`selA = null; pvGo(0, 0, 0, 4); toggleSel(); pvGo(2, 0, 'last', 6); 0`); await wait(900); return snap(); };
    for (const what of ['clr', 'cut']){
      const b = await start(); await cmd(what); now = await snap();
      for (const t of [0, 1, 2]){ assert.ok(rows(now, 0, t, 4, 6).every(r => r.every(v => v === -1)), tag + ': ' + what + ' track ' + (t + 1)); assert.deepEqual(now[0][t][7], b[0][t][7]); }
      assert.deepEqual(now[0][3], b[0][3], tag);
      await undo(); assert.deepEqual(await snap(), b, tag + ': undo ' + what);
    }
    let b = await start(); await E('transposeSel(1, true); 0'); await wait(900); now = await snap();
    for (const t of [0, 1]) assert.deepEqual(rows(now, 0, t, 4, 6).map(r => r[0]), rows(b, 0, t, 4, 6).map(r => r[0] + 1), tag + ': transposed ' + (t + 1));
    assert.deepEqual(now[0][2], b[0][2]); assert.deepEqual(now[0][3], b[0][3]); assert.ok((await st()).sel, tag + ': the selection stays');
    await undo(); assert.deepEqual(await snap(), b, tag + ': undo transpose');
    // a one-track tool says so and changes nothing
    b = await start(); await E('interpSel(); 0'); await wait(); assert.match(await E(`$('toast').textContent`), /one track/, tag); assert.deepEqual(await snap(), b, tag);

    // SEL on, other patterns: same rows and tracks; a short one clamps, coming back restores
    await E('for (let t = 0; t < 8; t++) S.plen[120 + t] = 8; 0');   // (the undo steps above put back the lengths of before the set-up)
    await E(`selA = null; pvGo(0, 0, 0, 10); toggleSel(); pvGo(1, 0, 'last', 14); pvRow(1); 0`); await wait();
    s = await st(); assert.equal(s.row, 1, tag); assert.deepEqual(s.sel.span, [0, 1], tag); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [10, 14], tag); assert.deepEqual(await lit(), [0, 1], tag);
    await E('pvRow(1); 0'); await wait(); s = await st(); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [7, 7], tag + ': clamped to 8 rows');
    await E('pvRow(-1); 0'); await wait(); s = await st(); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [10, 14], tag + ': restored');
    // a real tap (click) on a block in Arrange, row 000 of track 6: the pattern changes, rows and tracks stay, the keys stay on the phrase
    assert.equal(await E('apArrOk()'), true, tag + ': Arrange beside');
    const at = await J(`(() => { const r = arrGrid.children[0].querySelector('b[data-t="5"]').getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })()`);
    if (mobile) await page.touchscreen.tap(at[0], at[1]); else await page.mouse.click(at[0], at[1]); await wait(700);
    s = await st(); assert.equal(s.row, 0, tag + ': Arrange tap'); assert.equal(s.t, 1, tag + ': same tracks'); assert.deepEqual(s.sel.span, [0, 1], tag); assert.equal(await E('apF'), null, tag);
    // desktop: a mouse drag from track 1 into track 2
    if (!mobile){
      await E('selA = null; pvGo(0, 0, 0, 0); 0'); await wait();
      const cell = async (t, r) => J(`(() => { const e = [...grid.querySelectorAll(':scope > .ln')][3 + ${r}].querySelector('.pvt${t}').getBoundingClientRect(); return [e.x + 6, e.y + e.height / 2]; })()`);
      const a = await cell(0, 2), b = await cell(1, 5);
      await page.mouse.move(a[0], a[1]); await page.mouse.down(); await page.mouse.move(a[0], a[1] + 30, {steps:3}); await wait(150); await page.mouse.move(b[0], b[1], {steps:6}); await wait(250); await page.mouse.move(b[0] + 1, b[1]); await wait(250); await page.mouse.up(); await wait();
      s = await st(); assert.ok(s.sel, tag + ': drag'); assert.deepEqual(s.sel.span, [0, 1], tag + ': drag across'); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [2, 5], tag);
    }
    // SEL off clears; without SEL moving selects nothing
    await sel(); assert.equal((await st()).sel, null, tag + ': SEL off'); await E('pvRow(1); pvGo(3, cs.song.y, 0, null); 0'); await wait(); assert.equal((await st()).sel, null, tag);
    await E('toggleSel(); 0'); await page.keyboard.press('Escape'); await wait(); assert.equal((await st()).sel, null, tag + ': Esc');
    // an ordinary one-track selection copies as before
    await E(`pvGo(0, 0, 0, 0); toggleSel(); cs.phrase.y = 1; draw(); 0`); await cmd('copy'); cl = await J('clip'); assert.equal(cl.multi, undefined, tag); assert.deepEqual(cl.d, [[30], [31]], tag);
    // the plain phrase view keeps SEL across patterns too, and leaving the Phrase screen drops it
    await E(`pvSetMode(false); cTrack = 0; cs.song.x = 0; cs.song.y = 0; cPhrase = 100; cSect = 100; cs.phrase.y = 2; cs.phrase.x = 0; draw(); toggleSel(); cs.phrase.y = 5; draw(); optDir('down', true); 0`); await wait();
    s = await st(); assert.equal(s.row, 1, tag + ': plain view moved'); assert.ok(s.sel, tag); assert.deepEqual([s.sel.r.y0, s.sel.r.y1], [2, 5], tag);
    await E(`go('song'); 0`); await wait(); assert.equal((await st()).sel, null, tag);
    // folding the phone (no room for the Pattern view) with tracks 1-2 selected: only the open track stays selected, and a transpose moves nothing else
    if (mobile){
      await E(`go('phrase'); pvSetMode(true); selA = null; pvGo(0, 0, 0, 2); toggleSel(); pvGo(1, 0, 0, 4); 0`); await wait(); assert.deepEqual((await st()).sel.span, [0, 1], tag + ': before the fold');
      await page.setViewportSize({width:480, height:701}); await wait(1200); s = await st(); assert.equal(s.sel.span, null, tag + ': folded'); assert.equal(s.sel.t0, undefined, tag);
      const b4 = await snap(); await E('transposeSel(1); 0'); await wait(700); const af = await snap();
      for (let t = 0; t < 8; t++) if (t !== 1) assert.deepEqual(af[0][t], b4[0][t], tag + ': folded, track ' + (t + 1) + ' untouched');
      assert.notDeepEqual(af[0][1], b4[0][1], tag + ': folded, the open track moved');
    }
    assert.deepEqual(takeErrors(B.errors).filter(e => /pageerror/.test(e)), [], tag);
  } finally { await B.close(); }
}
for (const [w, h, mobile, unfold] of [[960, 690, true, '1'], [960, 690, true, '0'], [1440, 900, false, '0']])
  test(`real page ${w}x${h} ${mobile ? 'Flat grip ' + (unfold === '1' ? 'on' : 'off') : 'desktop'}: select, copy, cut, paste, clear, transpose across tracks; SEL stays on`, opt, () => run(w, h, mobile, unfold));
