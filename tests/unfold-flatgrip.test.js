// UNFOLDED LAYOUT: CURRENT / FLAT GRIP (owner, 14 Dec: the Z Fold 8 unfolded, landscape as it opens). Settings › Screen › UNFOLDED LAYOUT right under PASSPORT LAYOUT, CURRENT by default;
// FLAT GRIP + Mobile setup + 600 px or wider + landscape: <html data-unfold="flatgrip">. Anything else: no attribute. The block is cut out of index.html and run with a fake page.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const src = require('./helpers').read('index.html');
const i = src.indexOf("const UFK = "), j = src.indexOf('mqUnfold.addEventListener', i); assert.ok(i > 0 && j > i, 'the unfold block is in index.html');
const code = src.slice(i, j);
function page({stored = null, mobile = true, matches = true} = {}){
  const root = {dataset:{}}, store = stored == null ? {} : {'thunderplus-unfold-v1': stored}, mq = {matches};
  const ctx = {document:{documentElement:root}, localStorage:{getItem:k => k in store ? store[k] : null, setItem:(k, v) => { store[k] = v; }},
    matchMedia:() => mq, isMobile:() => mobile, patFit(){}, fit(){}, draw(){}, tpLog(){}, arrLayout(){}, flxActive:() => false};
  vm.createContext(ctx); vm.runInContext(code + '\nthis.api = {ufActive, applyUnfold, setUnfold, get on(){ return ufOn; }};', ctx);
  return {root, store, mq, ...ctx.api};
}
test('default is CURRENT: off, no attribute, nothing stored', () => {
  const p = page(); assert.equal(p.on, false); assert.equal(p.ufActive(), false); p.applyUnfold(); assert.equal(p.root.dataset.unfold, undefined); assert.deepEqual(p.store, {});
});
test('FLAT GRIP on, Mobile setup, 600 px+ landscape: the attribute is set and kept in localStorage', () => {
  const p = page(); p.setUnfold(true); assert.equal(p.root.dataset.unfold, 'flatgrip'); assert.equal(p.store['thunderplus-unfold-v1'], '1'); assert.equal(page({stored:'1'}).on, true, 'read back at start-up');
  p.setUnfold(false); assert.equal(p.root.dataset.unfold, undefined); assert.equal(p.store['thunderplus-unfold-v1'], '0');
});
test('on but folded / upright (the media query does not match) or on the Desktop setup: no attribute', () => {
  const p = page({stored:'1'}); p.applyUnfold(); assert.equal(p.root.dataset.unfold, 'flatgrip');
  p.mq.matches = false; p.applyUnfold(); assert.equal(p.root.dataset.unfold, undefined, 'folded or upright'); p.mq.matches = true; p.applyUnfold(); assert.equal(p.root.dataset.unfold, 'flatgrip', 'back when it matches');
  const d = page({stored:'1', mobile:false}); d.applyUnfold(); assert.equal(d.root.dataset.unfold, undefined, 'Desktop setup');
});
test('the condition is 600 px or wider AND landscape, and it can never meet the passport layout (under 600 px)', () => {
  assert.match(src, /mqUnfold = matchMedia\('\(min-width:600px\) and \(orientation:landscape\)'\)/);
  assert.match(src, /mqPassport = matchMedia\('\(max-width:599px\)'\)/);
});
test('wiring: applyPlatform sets it, the row is right under PASSPORT LAYOUT (Settings tree too), Arrange always shows', () => {
  assert.match(src, /applyPassport\(\);[^\n]*\n  applyUnfold\(\);/);
  assert.match(src, /\{l:'UNFOLDED LAYOUT', ck:'Unfolded layout: Current \/ Flat grip', get:\(\) => ufOn \? 1 : 0, set:v => setUnfold\(!!v\), min:0, max:1, tog:true, d:0, fmt:v => v \? 'FLAT GRIP' : 'CURRENT'/);
  const a = src.indexOf("l:'PASSPORT LAYOUT'"), b = src.indexOf("l:'UNFOLDED LAYOUT'"), c = src.indexOf("l:'SONG STRIP'"); assert.ok(a > 0 && b > a && c > b, 'between PASSPORT LAYOUT and the next row');
  assert.match(src, /'PASSPORT LAYOUT', 'UNFOLDED LAYOUT', 'FLEX WITH ARRANGE'\]/);
  assert.match(src, /\|\| ufActive\(\), B = document\.body\.classList;/);
});
test('CSS: every flat grip rule sits under the attribute; no colours, no radii; nothing is placed on the crease column', () => {
  const a = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b = src.indexOf('/* END FLAT GRIP */', a); assert.ok(a > 0 && b > a);
  const rules = src.slice(a, b).split('\n').filter(l => l.trim() && !l.trim().startsWith('/*') && !/^\s+\S.*\*\/\s*$/.test(l) && l.includes('{'));
  assert.ok(rules.length >= 30);
  for (const r of rules) for (const sel of r.slice(0, r.indexOf('{')).split(/,(?![^(]*\))/)) assert.match(sel.trim(), /^:root\[data-unfold="flatgrip"\]/, sel.trim());
  const css = rules.join('\n'); assert.doesNotMatch(css, /#[0-9a-f]{3,8}\b|rgb|hsl|border-radius/i);
  // the middle column is 4 of 7 (3 key columns each side): no key is placed in column 4
  assert.match(src.slice(a, b), /grid-template-columns:repeat\(3, var\(--fgk\)\) minmax\(0, 1fr\) repeat\(3, var\(--fgk\)\)/);
  for (const m of css.matchAll(/(button\[data-c[^\]]*\]|\.k\[data-b=\w+\])[^{]*\{[^}]*grid-column:(\d)/g)) assert.notEqual(m[2], '4', m[1]);
  // every pad key is placed
  for (const k of ['shift', 'opt', 'up', 'left', 'down', 'right', 'save', 'solo', 'mute', 'xposeDn', 'xposeUp', 'gen', 'loop', 'edit', 'play']) assert.match(css, new RegExp('#tPad \\.k\\[data-b=' + k + '\\]\\{grid-column'), k);
  for (const k of ['sel', 'clr', 'song']) assert.match(css, new RegExp('data-c=' + k + '\\]'), k);
});

// BUILD 822 (owner, 14 Dec night): every side key bottom-aligned, in thumb reach; ◀ SCR / SCR ▶ switch screens.
test('build 822 CSS: seven bottom-aligned key rows, the top row is the empty rest; the SCR keys exist, are hidden unless Flat grip, and click the tab bar buttons', () => {
  const a = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b = src.indexOf('/* END FLAT GRIP */', a), blk = src.slice(a, b);
  assert.match(blk, /grid-template-rows:auto minmax\(0, 1fr\) repeat\(7, var\(--fgk\)\) auto/);
  assert.match(blk, /\.tbody\{grid-column:4; grid-row:2 \/ 10;/);
  // no key above row 3 (row 2 is the empty rest); every side key row is 3..9
  for (const m of blk.matchAll(/(button\[data-c[^\]]*\]|\.k\[data-b=\w+\])[^{]*\{[^}]*grid-row:(\d)/g)) assert.ok(+m[2] >= 3 && +m[2] <= 9, m[1] + ' row ' + m[2]);
  assert.match(blk, /data-c=undo\]\{grid-column:1; grid-row:4\}/); assert.match(blk, /data-c=uniq\]\{grid-column:1; grid-row:3\}/); assert.match(blk, /data-c=copy\]\{grid-column:1; grid-row:5\}/);
  assert.match(blk, /> #fgScrPrev\{grid-column:1\}/); assert.match(blk, /> #fgScrNext\{grid-column:2\}/); assert.match(blk, /> \.fgscr\{display:inline-flex;[^}]*grid-row:6;/);
  assert.match(src, /\n\.fgscr\{display:none\}/, 'hidden unless Flat grip');
  assert.match(src, /<button type="button" class="fgscr" id="fgScrPrev"[^>]*>◀ SCR<\/button><button type="button" class="fgscr" id="fgScrNext"[^>]*>SCR ▶<\/button>/);
  assert.match(src, /function fgScr\(d\)\{? ?[^\n]*\$\('tTabs'\)\.querySelectorAll\('button'\)[^\n]*bs\[i\]\.click\(\)/, 'it clicks the tab bar own buttons (go / songTabClick)');
  assert.match(src, /\$\('fgScrPrev'\)\.addEventListener\('click', \(\) => fgScr\(-1\)\); \$\('fgScrNext'\)\.addEventListener\('click', \(\) => fgScr\(1\)\);/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  for (const [w, h] of [[1076, 860], [1000, 760]]) {
    test(`in a real page (${w}x${h}, Flat grip): side keys bottom-aligned, no gap over 20 px, SCR switches screens; with Flat grip off the SCR keys are not shown`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
      process.env.PLAYWRIGHT = PW;
      const { boot, app } = await import('./sweep/ui-lib.mjs');
      const st = on => ({ 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': on ? '1' : '0', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' });
      const B = await boot({ width: w, height: h, storage: st(true) });
      try {
        assert.equal(await B.page.evaluate(() => document.documentElement.dataset.unfold), 'flatgrip');
        for (const tab of ['song', 'phrase']) {
          await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(400);
          const keys = await B.page.evaluate(() => [...document.querySelectorAll('#tCmd button, #tPad .k, .fgscr')].filter(b => b.offsetParent).map(b => { const r = b.getBoundingClientRect(); return { t: b.textContent.trim() || b.id || b.dataset.c || b.dataset.b, l: r.left, top: r.top, bot: r.bottom, w: r.width }; }));
          assert.ok(keys.length >= 24, 'side keys found: ' + JSON.stringify(keys.map(k => k.t)));
          const cols = [keys.filter(k => k.l < w / 2), keys.filter(k => k.l >= w / 2)];
          for (const col of cols) {
            for (const k of col) assert.ok(k.top >= h * 0.3, `${tab}: ${k.t} top ${k.top} is in the lower 70 % of ${h}`);
            const ys = [...new Set(col.map(k => Math.round(k.top)))].sort((p, q) => p - q), bots = new Map(col.map(k => [Math.round(k.top), k.bot]));
            for (let i = 1; i < ys.length; i++) assert.ok(ys[i] - bots.get(ys[i - 1]) <= 20, `${tab}: gap ${ys[i] - bots.get(ys[i - 1])} px above y=${ys[i]}`);
            assert.ok(Math.max(...col.map(k => k.bot)) >= h - 70, 'the stack sits at the bottom');
          }
        }
        // SCR ▶ goes to the next visible tab, ◀ SCR back
        await app(B.page, `go('song'); 0`); await B.page.waitForTimeout(300);
        const tabs = await B.page.evaluate(() => [...document.querySelectorAll('#tTabs button')].filter(b => b.offsetParent).map(b => b.dataset.v));
        assert.deepEqual(tabs.slice(0, 3), ['song', 'phrase', 'inst']); assert.ok(tabs.includes('project'));
        await B.page.evaluate(() => document.getElementById('fgScrNext').click()); await B.page.waitForTimeout(300); assert.equal(await app(B.page, 'tv'), 'phrase');
        await B.page.evaluate(() => document.getElementById('fgScrNext').click()); await B.page.waitForTimeout(300); assert.equal(await app(B.page, 'tv'), 'inst');
        await B.page.evaluate(() => document.getElementById('fgScrPrev').click()); await B.page.waitForTimeout(300); assert.equal(await app(B.page, 'tv'), 'phrase');
        assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
      } finally { await B.close(); }
      const O = await boot({ width: w, height: h, storage: st(false) });
      try {
        assert.equal(await O.page.evaluate(() => document.documentElement.dataset.unfold), undefined);
        assert.equal(await O.page.evaluate(() => ['fgScrPrev', 'fgScrNext'].map(id => getComputedStyle(document.getElementById(id)).display).join()), 'none,none', 'not displayed with Flat grip off');
      } finally { await O.close(); }
    });
  }
}
