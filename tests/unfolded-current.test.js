// GUI AUDIT, 28 Dec (owner-approved mockups), the unfolded phone: (1) CURRENT layout Phrase at 11 px with the columns spread, a 24 px PHRASE | PATTERN (40 to touch), (2) its Mixer as strips across the pane,
// (3) Flat grip: folder, settings, play and CPU at the same place on every screen, 36 px view tabs (29 px at 843 with WAV shown), BPM and LPB side by side (owner, 28 Dec). Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: the rule, the floor and the order of the top bar', () => {
  assert.match(src, /const PH_UNFOLDC = \{id:'uc', rows:16, min:11, max:13, /);
  assert.match(src, /body\.ucmx \.tscr \.tgrid\{container:ucmx \/ size;/);
  assert.match(src, /flatgrip"\] body\.mob \.top > \.setwrap:has\(#bFile\)\{margin-left:auto\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = {'thunderplus-platform-v1':'mobile', 'thunderplus-mobile-chains-v1':'1', 'thunderplus-mobile-waves-v1':'1'};
async function open(w, h, storage = mob){
  process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
  const B = await boot({width:w, height:h, storage, mobile:true, dpr:2});
  await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), fs.readFileSync(path.join(__dirname, '../sounds/ELECTRO.thunder'), 'utf8')); await B.page.waitForTimeout(600);
  const ev = s => app(B.page, s), wait = ms => B.page.waitForTimeout(ms || 500);
  const go = async (v, s) => { await ev(`setView('${v}'); ${s ? `go('${s}');` : ''} draw(); 0`); await wait(v === 'waves' || v === 'chains' ? 1200 : 500); };
  const ok = () => assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  return {...B, ev, wait, go, ok};
}
const phrase = p => p.evaluate(() => { const g = document.querySelector('.tgrid'), l = [...g.querySelectorAll(':scope > .ln')], gr = g.getBoundingClientRect();
  return {fs:parseFloat(getComputedStyle(l[1]).fontSize), right:Math.max(...[...l[1].children].map(c => c.getBoundingClientRect().right)) - gr.left, pane:g.clientWidth, over:g.scrollWidth - g.clientWidth,
    full:l.slice(1).filter(x => x.getBoundingClientRect().bottom <= gr.bottom + 0.5).length, sw:[...document.querySelectorAll('.tscr .pvseg button')].map(b => b.getBoundingClientRect().height),
    touch:parseFloat(getComputedStyle(document.querySelector('.tscr .pvseg button'), '::before').height), head:[...l[0].querySelectorAll('.hn, .hv')].map(e => e.getBoundingClientRect().left - gr.left), cell:['0', '4'].map(x => { const c = l[2].querySelector(`[data-x="${x}"]`); return c.getBoundingClientRect().left + parseFloat(getComputedStyle(c).paddingLeft) - gr.left; })}; });
test('current unfolded Phrase: 11 px, spread into the pane, 16 rows, the switch 24 px; poly fits; Arrange dragged; Pattern view as before', {skip, timeout:120000}, async () => {
  const t = await open(843, 543);
  try {
    await t.go('tracker', 'phrase'); const a = await phrase(t.page);
    assert.equal(a.fs, 11); assert.ok(a.right > a.pane * 0.75 && a.over <= 1, `spread: ${a.right} of ${a.pane}`); assert.ok(a.full >= 16, 'rows ' + a.full);
    assert.ok(a.sw[0] >= 24 && a.sw[1] >= 24 && a.touch >= 40, 'switch ' + a.sw);
    for (let i = 0; i < a.head.length; i++) assert.ok(Math.abs(a.head[i] - a.cell[i]) < 1.5, `the column letters stand over their cells ${a.head} ${a.cell}`);
    await t.ev('cTrack = 9; cs.song.x = 9; draw(); 0'); await t.wait(); const poly = await phrase(t.page); assert.ok(poly.over <= 1 && poly.fs === 11, `four note columns fit: ${poly.over}`);
    await t.ev('cTrack = 0; cs.song.x = 0; arrW = 420; arrLayout(true); draw(); 0'); await t.wait(900); const n = await phrase(t.page);
    assert.equal(n.fs, 11, 'the text does not follow the pane'); assert.ok(n.pane < a.pane - 60 && n.right < a.right && n.over <= 1, `dragged wider: ${n.right} of ${n.pane}`);
    await t.ev('setTScale(150); 0'); await t.wait(); assert.ok(Math.abs((await phrase(t.page)).fs - 16.5) < 0.05, 'TEXT SIZE scales it');
    await t.ev('setTScale(100); pvSetMode(true); 0'); await t.wait(900);
    assert.ok(await t.page.evaluate(() => !document.body.classList.contains('ucph') && parseFloat(document.querySelector('.tscr').style.fontSize) < 9), 'Pattern view keeps its own size');
    t.ok();
  } finally { await t.close(); }
});
const mixer = p => p.evaluate(() => { const g = document.querySelector('.tgrid'), gr = g.getBoundingClientRect(), h = [...g.querySelector(':scope > .ln').querySelectorAll('.th')].map(e => e.getBoundingClientRect());
  const bars = [...g.querySelectorAll('.mfbar:not(.mobar)')].map(e => e.getBoundingClientRect()), mt = [...g.querySelectorAll('.mt')].slice(0, h.length).map(e => e.getBoundingClientRect()), R = g.querySelectorAll(':scope > .ln')[18].getBoundingClientRect(), grip = document.querySelector('.tarrh').getBoundingClientRect(), lb = g.querySelector('.ln:nth-child(2) > .lb').getBoundingClientRect();
  return {n:h.length, w:h[0].width + 2, right:h[h.length - 1].right - gr.left, pane:g.clientWidth, over:g.scrollWidth - g.clientWidth, tall:g.scrollHeight - g.clientHeight, fs:parseFloat(getComputedStyle(g.querySelector('.th')).fontSize),
    off:Math.max(...bars.map((b, i) => Math.abs((b.left + b.right) - (mt[i].left + mt[i].right)) / 2)), r:R.bottom - gr.bottom, clear:lb.left - (grip.left + 9), boxes:g.querySelectorAll('.tgbox').length}; });
test('current unfolded Mixer: 16 strips across the pane, faders and taps follow, Arrange dragged, 8 and 32 tracks', {skip, timeout:150000}, async () => {
  const t = await open(843, 543);
  try {
    await t.go('tracker', 'mixer'); const a = await mixer(t.page);
    assert.equal(a.n, 16); assert.ok(a.w >= 33 && a.w <= 35, 'strip ' + a.w); assert.equal(a.fs, 11); assert.ok(a.over <= 1 && a.tall <= 1 && a.r <= 1, `all rows show ${a.over} ${a.tall}`);
    assert.ok(a.off < 1, 'faders over their meters ' + a.off); assert.equal(a.boxes, 2); assert.ok(a.clear >= 0, 'row labels clear of the drag bar ' + a.clear);
    const at = s => t.page.evaluate(s => { const r = document.querySelector(s).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, s);
    const [cx, cy] = await at('.tgrid span[data-x="5"][data-y="1"]'); await t.page.touchscreen.tap(cx, cy); await t.wait(); assert.equal(await t.ev('cs.mixer.x + "," + cs.mixer.y'), '5,1', 'a tap picks the cell');
    const v0 = await t.ev('S.mix[2].vol'), [bx, by] = await at('.mfbar[data-i="2"]'), cd = await t.ctx.newCDPSession(t.page), touch = (type, y) => cd.send('Input.dispatchTouchEvent', {type, touchPoints:type === 'touchEnd' ? [] : [{x:bx, y}]});
    await touch('touchStart', by); for (let i = 1; i <= 5; i++) await touch('touchMove', by + 5 * i); await touch('touchEnd'); await t.wait(); assert.ok((await t.ev('S.mix[2].vol')) < v0, 'fader drag');
    await t.ev('arrW = 420; arrLayout(true); draw(); 0'); await t.wait(900); const n = await mixer(t.page);
    assert.ok(n.pane < a.pane - 60 && n.w < a.w - 3 && n.right <= n.pane + 1 && n.tall <= 1 && n.off < 1, `follows the pane: ${n.w} ${n.right} of ${n.pane}, ${n.tall}`);
    await t.ev('setMixScale(200); 0'); await t.wait(); assert.ok((await mixer(t.page)).tall <= 6, 'MIXER SIZE stops where a row would be lost');
    await t.ev('setMixScale(100); S.ntr = 8; draw(); 0'); await t.wait(); assert.equal((await mixer(t.page)).n, 8);
    await t.ev('S.ntr = 32; draw(); 0'); await t.wait(); const w = await mixer(t.page); assert.ok(await t.page.evaluate(() => document.body.classList.contains('ucmx')), 'over 16 tracks: strips too (owner, 28 Dec: one look)'); assert.ok(w.n > 16 && w.n <= 32 && w.right <= w.pane + 1 && w.over <= 1, `${w.n} strips, ${w.right} of ${w.pane}`);
    t.ok();
  } finally { await t.close(); }
});
test('upright: the switch is 24 px there too, the Mixer has its strips, the text size is as before', {skip, timeout:60000}, async () => {
  const t = await open(690, 960);
  try {
    await t.go('tracker', 'phrase'); const a = await phrase(t.page); assert.ok(a.sw[0] >= 24 && a.touch >= 40, 'switch ' + a.sw);
    assert.ok(await t.page.evaluate(() => !document.body.classList.contains('ucph'))); await t.go('tracker', 'mixer'); assert.ok(await t.page.evaluate(() => document.body.classList.contains('ucmx'))); t.ok();
  } finally { await t.close(); }
});
test('Flat grip top bar: folder, settings, play, CPU at the same place on Tracker, Synth, Waves and Chains; BPM beside LPB', {skip, timeout:120000}, async () => {
  const t = await open(843, 543, {...mob, 'thunderplus-unfold-v1':'1'});
  try {
    const read = () => t.page.evaluate(() => { const x = s => { const r = document.querySelector(s).getBoundingClientRect(); return [Math.round(r.left), Math.round(r.top), Math.round(r.width), Math.round(r.height)]; }, top = document.querySelector('.top');
      return {four:['#bFile', '#bSet', '#tSong', '#tCpu'].map(x).join(' '), over:top.scrollWidth - top.clientWidth, tabs:[...document.querySelectorAll('#tTabs button')].filter(b => b.offsetWidth).map(b => Math.round(b.getBoundingClientRect().width)), b:x('#tClkB'), l:x('#tClkT'), name:x('#vName')}; });
    await t.go('tracker', 'phrase'); const a = await read(); assert.ok(a.over <= 0); assert.ok(a.tabs.length >= 7 && a.tabs.every(w => w >= 28 && w <= 36), 'tabs ' + a.tabs); assert.ok(a.l[1] === a.b[1] && a.l[0] >= a.b[0] + a.b[2], 'LPB beside BPM');
    for (const v of ['synth', 'waves', 'chains']){ await t.go(v); const r = await read(); assert.equal(r.four, a.four, v); assert.ok(r.over <= 0, v); if (v === 'synth') assert.ok(r.name[2] > 150 && r.name[0] < +a.four.split(',')[0], 'the pad name left of them'); }
    await t.go('tracker', 'phrase'); assert.equal((await read()).four, a.four); t.ok();
  } finally { await t.close(); }
});
