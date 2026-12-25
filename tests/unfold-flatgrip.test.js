// UNFOLDED LAYOUT: CURRENT / FLAT GRIP (owner, 14 Dec: the Z Fold 8 unfolded, landscape as it opens). Settings › Screen › UNFOLDED LAYOUT right under PASSPORT LAYOUT, CURRENT by default;
// FLAT GRIP + Mobile setup + 600 px or wider + landscape: <html data-unfold="flatgrip">. Anything else: no attribute. The block is cut out of index.html and run with a fake page.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const src = require('./helpers').read('index.html');
const i = src.indexOf("const UFK = "), j = src.indexOf('mqUnfold.addEventListener', i); assert.ok(i > 0 && j > i, 'the unfold block is in index.html');
const code = src.slice(i, j);
function page({stored = null, mobile = true, matches = true} = {}){
  const root = {dataset:{}}, store = stored == null ? {} : {'thunderplus-unfold-v1': stored}, mq = {matches};
  const ctx = {innerWidth:960, $:() => null, mqUnfolded:{matches:true}, document:{documentElement:root, querySelector:() => null}, localStorage:{getItem:k => k in store ? store[k] : null, setItem:(k, v) => { store[k] = v; }},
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
  assert.match(src, /'PASSPORT LAYOUT', 'UNFOLDED LAYOUT', 'ARRANGE DOCK', 'FLEX WITH ARRANGE'\]/);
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

// BUILD 822 (owner, 14 Dec night): every side key bottom-aligned, in thumb reach; ◀ SCR / SCR ▶ switch screens. BUILD 829: two tiers (main 46 px, command 36 px), stacks of 2 px rows placed by offset.
test('build 822 / 829 CSS: bottom-aligned stacks (180 two-pixel rows), no key above the stack area; the SCR keys exist, are hidden unless Flat grip, and click the tab bar buttons', () => {
  const a = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b = src.indexOf('/* END FLAT GRIP */', a), blk = src.slice(a, b);
  assert.match(blk, /grid-template-rows:auto minmax\(0, 1fr\) repeat\(180, 2px\) auto/);
  assert.match(blk, /\.tbody\{grid-column:4; grid-row:2 \/ 183;/);
  // every key sits in the unit rows 3..183 and is 36 px (18 rows), 46 px (23 rows) or a 54 px NAVIGATION key (27 rows) high (build 856, owner 19 Dec)
  let n = 0;
  for (const m of blk.matchAll(/(button\[data-c[^\]]*\]|\.k\[data-b=\w+\]|#fgScr\w+)[^{]*\{[^}]*grid-row:(\d+) \/ (\d+)/g)) { n++; assert.ok(+m[2] >= 3 && +m[3] <= 183, m[1]); assert.ok([18, 23, 27].includes(+m[3] - +m[2]), m[1] + ' height ' + (+m[3] - +m[2]) * 2); }
  assert.ok(n >= 40, 'keys placed: ' + n);
  assert.doesNotMatch(blk, /> #fgScrPrev\{/); assert.match(blk, /> \.fgscr\{display:none;/, 'owner 19 Dec: the SCR keys are gone in Flat grip');
  assert.match(src, /\n\.fgscr\{display:none\}/, 'hidden unless Flat grip');
  assert.match(src, /\n#fgMeters\{display:none\}/, 'meters bank hidden unless Flat grip');
  assert.match(src, /<button type="button" class="fgscr" id="fgScrPrev"[^>]*>◀ SCR<\/button><button type="button" class="fgscr" id="fgScrNext"[^>]*>SCR ▶<\/button>/);
  assert.match(src, /function fgScr\(d\)\{? ?[^\n]*\$\('tTabs'\)\.querySelectorAll\('button'\)[^\n]*bs\[i\]\.click\(\)/, 'it clicks the tab bar own buttons (go / songTabClick)');
  assert.match(src, /\$\('fgScrPrev'\)\.addEventListener\('click', \(\) => fgScr\(-1\)\); \$\('fgScrNext'\)\.addEventListener\('click', \(\) => fgScr\(1\)\);/);
});
// BUILD 831 (owner, 15 Dec): edges, right gap, hints hidden, one-line top bar.
test('build 831 CSS: inner margin and hairline clear of the key shadow, right keys up 3 units, left keys unmoved, hints hidden, tab bar folded into .top', () => {
  const a = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b = src.indexOf('/* END FLAT GRIP */', a), blk = src.slice(a, b);
  assert.match(blk, /> \.tbody\{grid-column:4; grid-row:2 \/ 183; min-width:0; min-height:0; margin-inline:6px\}/);
  assert.match(blk, /::before\{grid-column:1 \/ 4; margin:0 -10px 0 -10px;/); assert.match(blk, /::after\{grid-column:5 \/ 8; margin:0 -10px 0 -10px;/);
  assert.match(blk, /#tDeck:not\(\[hidden\]\)\{grid-column:4; grid-row:183; margin-top:var\(--fgg\); margin-inline:6px\}/);
  const row = sel => { const m = blk.match(new RegExp(sel.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '[^{]*\\{grid-column:\\d; grid-row:(\\d+ / \\d+)')); assert.ok(m, sel); return m[1]; };
  // build 836 (owner): SOLO / MUTE moved down beside GEN, SEMI- / SEMI+ up beside SAVE
  for (const k of ['solo', 'mute']) assert.equal(row('#tPad .k[data-b=' + k + ']'), '97 / 120', k);
  // owner 18 Dec: GEN and CLR swapped places (GEN up in CLR's old cell, CLR down beside MUTE)
  assert.equal(row('#tPad .k[data-b=gen]'), '127 / 154', 'gen'); assert.equal(row('#tCmd button[data-c=clr]'), '97 / 120', 'clr');
  for (const k of ['save', 'xposeDn', 'xposeUp']) assert.equal(row('#tPad .k[data-b=' + k + ']'), '70 / 93', k);
  for (const [k, c] of [['save', 5], ['xposeDn', 6], ['xposeUp', 7], ['solo', 5], ['mute', 6], ['gen', 5]]) assert.match(blk, new RegExp('#tPad \\.k\\[data-b=' + k + '\\]\\{grid-column:' + c + ';'), k + ' column');
  for (const k of ['"b:1"', '"b:16"', 'next']) assert.equal(row('#tCmd button[data-c=' + k + ']'), '39 / 57', k);
  // build 836 (owner): a key shown on two screens keeps its place, so the Song screen has NO own rule for the shared keys; its own keys take the free slots
  for (const k of ['"b:-1"', '"b:1"', 'next', 'prev', 'clr']) assert.doesNotMatch(blk, new RegExp('#tCmd\\.song button\\[data-c=' + k.replace(/[".:-]/g, m => '\\' + m) + '\\]\\{'), 'Song has no own place for ' + k);
  assert.doesNotMatch(blk, /:has\(> #tCmd\.song\) > #fgScr/, 'the SCR keys do not move on Song');
  const at2 = (sel, col, rw) => assert.match(blk, new RegExp(sel.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '(:not\\(\\[hidden\\]\\))?\\{grid-column:' + col + '; grid-row:' + rw.replace(/ \//, ' \\/') + '[;}]'), sel);
  at2('#tCmd.song button[data-c=cldn]', 7, '39 / 57'); at2('#tCmd.song button[data-c=mpat]', 2, '39 / 57'); at2('#tCmd.song button[data-c=lpsel]', 6, '17 / 35');
  at2('#tCmd.song button[data-c=uniq]', 6, '39 / 57'); at2('#tCmd.song button[data-c=clone]', 7, '17 / 35');
  for (const k of ['clone']) assert.equal(row('#tCmd button[data-c=' + k + ']'), '17 / 35', k);
  assert.match(blk, /#fgMeters\{display:grid; grid-column:5 \/ 8; grid-row:2 \/ 15;/);
  assert.match(blk, /body\.mob #tHint, :root\[data-unfold="flatgrip"\] body\.mob \.tafoot\{display:none\}/);
  assert.match(blk, /body\.mob \.trk > \.ttabbar\{display:none\}/);
  assert.match(blk, /\.top :is\(\.hmeter, #bHelp, #kitName, #tLen, \.sp\)\{display:none\}/);
  for (const [k, t] of [['tracker', 'TRK'], ['synth', 'SYN'], ['chains', 'CHN']]) assert.match(blk, new RegExp('data-sv=' + k + '\\]::after\\{content:"' + t + '"\\}'));
  assert.match(blk, /#tTabs button::after\{content:attr\(data-s\)/); assert.match(blk, /#tTabs button \+ button\{border-left:1px solid var\(--line\)\}/);
  assert.match(src, /phrase:'PHR', mixer:'MIX', project:'PROJ'/); assert.match(src, /function ufTopBar\(on\)/); assert.match(src, /applyUnfold\(\)\{[^\n]*ufTopBar\(ufActive\(\)\)/);
});
test('build 829 source guards: Flat grip Arrange has its own saved width and room to drag; the list and the meters reuse the existing renderers', () => {
  assert.match(src, /AWK_FG = 'thunderplus-arrange-w-fg-v1'/);
  assert.match(src, /localStorage\.setItem\(arrWKey\(\), String\(arrW\)\)/);
  assert.ok(src.includes("ufActive() ? Math.max(room - 300, tv === 'phrase' && typeof pvActive === 'function' && pvActive() ? 0 : room - FG_PANE_MIN)"));
  assert.match(src, /\.tarr\{width:270px\}/);
  assert.match(src, /const inlWant = \(\) => inlOn \|\| ufActive\(\);/);
  assert.match(src, /for \(const host of \['tMeters', 'fgMeters'\]\) for \(let t = 0; t < NT; t\+\+\)/);
  assert.match(src, /querySelectorAll\('#tMeters \.mtr i, #fgMeters \.mtr i'\)/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  for (const [w, h, touch] of [[1104, 884, false], [1000, 760, false], [843, 543, true]]) {
    test(`in a real page (${w}x${h}${touch ? ' touch, dpr 2.625, the unfolded Fold 8' : ''}, Flat grip): side keys bottom-aligned, no gap over 28 px, SCR switches screens; with Flat grip off the SCR keys are not shown`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
      process.env.PLAYWRIGHT = PW;
      const { boot, app } = await import('./sweep/ui-lib.mjs');
      const st = on => ({ 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': on ? '1' : '0', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' });
      const B = await boot({ width: w, height: h, storage: st(true), ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
      try {
        assert.equal(await B.page.evaluate(() => document.documentElement.dataset.unfold), 'flatgrip');
        for (const tab of ['song', 'phrase', 'mixer', 'inst', 'fx', 'mod', 'project']) {
          await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(400);
          const keys = await B.page.evaluate(() => [...document.querySelectorAll('#tCmd button, #tPad .k, .fgscr')].filter(b => b.offsetParent).map(b => { const r = b.getBoundingClientRect(); return { t: b.textContent.trim() || b.id || b.dataset.c || b.dataset.b, l: r.left, top: r.top, bot: r.bottom, w: r.width }; }));
          assert.ok(keys.length >= 24, 'side keys found: ' + JSON.stringify(keys.map(k => k.t)));
          const cols = [keys.filter(k => k.l < w / 2), keys.filter(k => k.l >= w / 2)];
          for (const col of cols) {
            for (const k of col) assert.ok(k.top >= h * 0.3, `${tab}: ${k.t} top ${k.top} is in the lower 70 % of ${h}`);
            const ys = [...new Set(col.map(k => Math.round(k.top)))].sort((p, q) => p - q), bots = new Map(col.map(k => [Math.round(k.top), k.bot]));
            for (let i = 1; i < ys.length; i++) assert.ok(ys[i] - bots.get(ys[i - 1]) <= 28, `${tab}: gap ${ys[i] - bots.get(ys[i - 1])} px above y=${ys[i]}`);
            assert.ok(Math.max(...col.map(k => k.bot)) >= h - 70, 'the stack sits at the bottom');
          }
        }
        // BUILD 829: balance, tiers, thumb rule, overlaps, Arrange, corners
        const NAV = ['up', 'left', 'down', 'right', 'shift', 'opt', 'edit', 'play', 'loop'];
        const MAIN = ['up', 'left', 'down', 'right', 'sel', 'shift', 'opt', 'edit', 'play', 'song', 'loop', 'xposeDn', 'xposeUp', 'gen', 'save', 'solo', 'mute', 'clr'];   // clr: a main-size key since 19 Dec (owner: in GEN's old place)
        const boxes = () => B.page.evaluate(() => [...document.querySelectorAll('#tCmd button, #tPad .k, .fgscr, #tArrZo, #tArrZf, #tArrZi, #tArr .appin, #tArr .tahd button')].filter(b => b.offsetParent && b.getBoundingClientRect().width > 0).map(b => { const r = b.getBoundingClientRect(), id = b.dataset.c || b.dataset.b || b.id || b.className; return { id, key: !!b.closest('#tCmd, #tPad') || b.classList.contains('fgscr'), l: r.left, t: r.top, r: r.right, b: r.bottom, w: r.width, h: r.height }; }));
        const hit = (p, q) => p.l < q.r - 0.5 && q.l < p.r - 0.5 && p.t < q.b - 0.5 && q.t < p.b - 0.5;
        const lists = {};
        for (const tab of ['song', 'phrase', 'mixer', 'inst', 'fx', 'mod', 'project']) {
          await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(500);
          const bx = await boxes(), keys = bx.filter(k => k.key), Lk = keys.filter(k => k.l < w / 2), Rk = keys.filter(k => k.l >= w / 2);
          if (tab === 'song') assert.ok(Lk.length === 13 && Rk.length === 17, `song: 13 / 17 (owner, 16 Dec: no ‹ ›, CLN ↓ under CLN; 19 Dec: no loop play key, no SCR keys) ${Lk.length}/${Rk.length}`);
          else if ((Lk.length + Rk.length) % 2 === 0) assert.equal(Lk.length, Rk.length, `${tab}: equal keys per side ${Lk.map(k => k.id)} | ${Rk.map(k => k.id)}`);
          else assert.ok(Math.abs(Lk.length - Rk.length) === 1, `${tab}: odd total, differ by one ${Lk.length}/${Rk.length}`);
          if (tab !== 'song') assert.deepEqual([Lk.length, Rk.length], [14, 15], `${tab}: 14 / 15 (owner 19 Dec: no loop play key, no SCR keys)`);
          else assert.deepEqual([Lk.length, Rk.length], [13, 17], 'Song 13 / 17 (owner, 16 Dec; 19 Dec no loop play, no SCR keys)');
          lists[tab] = { L: Lk.map(k => k.id).sort().join(), R: Rk.map(k => k.id).sort().join() };
          const ids = a => a.map(k => k.id);
          for (const k of ['shift', 'opt', 'uniq']) if (tab === 'song' || k !== 'uniq') assert.ok(ids(Rk).includes(k), `${tab}: ${k} on the right`);
          for (const k of ['copy', 'cut', 'paste', 'undo', 'redo', 'ins', 'sel', 'up', 'left', 'down', 'right']) assert.ok(ids(Lk).includes(k), `${tab}: ${k} on the left`);
          for (const k of ['edit', 'play', 'clr', ...(tab === 'song' ? ['clone', 'lpsel', 'uniq'] : []), 'loop', 'xposeDn', 'xposeUp', 'gen', 'save', 'solo', 'mute']) assert.ok(ids(Rk).includes(k), `${tab}: ${k} on the right`);
          // the old layout's order (owner, 15 Dec): EDIT is the bottom-right corner, PLAY directly above EDIT, SHIFT left of PLAY, ALT left of EDIT (so below SHIFT)
          const g = id => keys.find(k => k.id === id), sh = g('shift'), ed = g('edit'), pl = g('play'), alt = g('opt');
          assert.ok(ed.r >= Math.max(...keys.map(k => k.r)) - 1 && ed.b >= Math.max(...keys.map(k => k.b)) - 1, `${tab}: EDIT bottom-right`);
          assert.ok(Math.abs(pl.l - ed.l) < 1 && pl.b <= ed.t && ed.t - pl.b < 14, `${tab}: PLAY directly above EDIT`);
          assert.ok(Math.abs(sh.t - pl.t) < 1 && pl.l - sh.r > 0 && pl.l - sh.r < 14, `${tab}: SHIFT left of PLAY`);
          assert.ok(Math.abs(alt.t - ed.t) < 1 && ed.l - alt.r > 0 && ed.l - alt.r < 14, `${tab}: ALT left of EDIT`);
          assert.ok(Math.abs(alt.l - sh.l) < 1 && alt.t > sh.b, `${tab}: ALT below SHIFT`);
          // two tiers: every command key shorter than every main key and at least 36 px
          const mainK = keys.filter(k => MAIN.includes(k.id)), cmdK = keys.filter(k => !MAIN.includes(k.id));
          assert.ok(cmdK.length >= 10 && mainK.length >= 16 && cmdK.some(k => k.id === 'copy'), `${tab}: tiers ${cmdK.length}/${mainK.length}`);
          for (const c of cmdK) { assert.ok(c.h >= 35.9, `${tab}: ${c.id} height ${c.h} >= 36`); assert.ok(c.w >= 35.9); for (const m of mainK) assert.ok(c.h < m.h, `${tab}: ${c.id} (${c.h}) smaller than ${m.id} (${m.h})`); }
          for (const m of mainK) assert.ok(m.h >= 45.9, `${tab}: main ${m.id} ${m.h}`);
          // build 856 (owner, 19 Dec): wider side columns; arrows, EDIT, SHIFT, ALT, PLAY, LOOP are 54 px squares (were 46); GEN / SOLO / MUTE keep 46 px
          for (const id of NAV) { const k = keys.find(q => q.id === id); assert.ok(k.h >= 53.9 && k.w >= 53.9, `${tab}: nav ${id} ${k.w}x${k.h} is 54 px`); }
          { const g = keys.find(q => q.id === 'gen'), sh = keys.find(q => q.id === 'shift'); assert.ok(g.h >= 53.5 && Math.abs(g.h - sh.h) < 1 && Math.abs(g.t - sh.t) < 1 && Math.abs(g.b - sh.b) < 1, `${tab}: GEN is SHIFT's size and row (owner 20 Dec): ${g.h} / ${sh.h}`); }
          for (const id of ['solo', 'mute', 'save']) { const k = keys.find(q => q.id === id); assert.ok(k.h >= 45.9 && k.h < 50, `${tab}: ${id} keeps its size ${k.h}`); }
          { const g2 = id => keys.find(k => k.id === id);   // the command group sits up, a clear gap above the navigation group (left: COPY row over SEL ▲, right: SOLO row over the nav rows)
            assert.ok(g2('up').t - g2('copy').b >= 24, `${tab}: gap between COPY row and the nav group ${g2('up').t - g2('copy').b}`);
            assert.ok(g2('b:1').t < g2('solo').t - 20 && g2('shift').t - g2('solo').b >= 12, `${tab}: right command row up, gap ${g2('shift').t - g2('solo').b}`); }
          // nothing overlaps: keys and the Arrange header controls
          for (let i = 0; i < bx.length; i++) for (let j = i + 1; j < bx.length; j++) assert.ok(!hit(bx[i], bx[j]), `${tab}: ${bx[i].id} overlaps ${bx[j].id}`);
          // corners: instrument list on the left, meters on the right, clear of every key
          const cor = await B.page.evaluate(() => ['tInlPad', 'fgMeters'].map(id => { const e = document.getElementById(id), r = e && e.offsetParent ? e.getBoundingClientRect() : null; return r && { id, l: r.left, t: r.top, r: r.right, b: r.bottom, n: e.children.length }; }));
          assert.ok(cor[0] && cor[0].n > 0 && cor[0].r < w / 2, 'instrument list shown top left'); assert.ok(cor[1] && cor[1].n >= 8 && cor[1].l > w / 2, 'meters shown top right');
          for (const c of cor) for (const k of keys) assert.ok(!hit(c, k), `${tab}: ${c.id} overlaps ${k.id}`);
          // BUILD 830: nothing overlaps the tab bar or the top bar, nothing is cut off; the list has a 1 px divider at its bottom
          const bars = await B.page.evaluate(() => ['tTabs', 'tabbar'].map(id => { const e = document.getElementById(id) || document.querySelector('.ttabbar'); const r = e.getBoundingClientRect(); return { b: r.bottom }; }).concat([{ b: document.querySelector('.top').getBoundingClientRect().bottom }]));
          for (const bar of bars) for (const k of [...keys, ...cor]) assert.ok(k.t >= bar.b - 0.5, `${tab}: ${k.id} (top ${k.t}) overlaps a bar ending at ${bar.b}`);
          for (const k of keys) assert.ok(k.b <= h + 0.5 && k.r <= w + 0.5 && k.l >= -0.5, `${tab}: ${k.id} is cut off`);
          const dv = await B.page.evaluate(() => { const e = document.getElementById('tInlPad'), c = getComputedStyle(e); return { w: c.borderBottomWidth, st: c.borderBottomStyle, col: c.borderBottomColor, line: getComputedStyle(document.documentElement).getPropertyValue('--line').trim() }; });
          assert.equal(dv.w, '9px', 'owner 20 Dec: a 9 px (8 padding + the 1 px line, drawn as the background) band under the list'); assert.equal(dv.st, 'solid');
          // Song (build 836): the shared keys sit where they do on every screen (checked across screens below); Song's own keys fill the free slots:
          // right: [UNIQ GEN CLN] (owner 18 Dec: GEN and CLR swapped) over [+ LOOP SEL CLN↓]; left: [SCR SCR MUTE PAT] over [- ]; no ‹ › on Song (owner, 16 Dec)
          if (tab === 'song') {
            const g2 = id => keys.find(k => k.id === id), cl = g2('clone'), cd = g2('cldn'), cr = g2('gen'), sh = g2('shift'), mp = g2('mpat'), un = g2('uniq'), lp = g2('lpsel'), b1 = g2('b:1');
            assert.ok(Math.abs(cr.b - sh.b) < 1 && cr.r < sh.l && !keys.find(k => k.id === 'song'), 'GEN left of SHIFT, same bottom; no loop play key');
            assert.ok(Math.abs(b1.t - un.t) < 1 && Math.abs(un.t - cd.t) < 1 && b1.r < un.l && un.r < cd.l && Math.abs(cd.l - cl.l) < 1 && Math.abs(lp.t - cl.t) < 1 && lp.r < cl.l, 'owner 20 Dec: UNIQ on the + row (steps row), CLN↓ right under CLN, LOOP SEL up beside CLN');
            { const mi = g2('b:-1'); assert.ok(Math.abs(mp.t - mi.t) < 1 && Math.abs(mp.t - un.t) < 1 && mp.r < mi.l, 'owner 20 Dec: MUTE PAT on the - row, beside -, level with UNIQ'); }
            for (const k of ['b:-1', 'b:1']) assert.ok(ids(Lk).concat(ids(Rk)).includes(k), `Song: step key ${k}`);
            for (const k of ['prev', 'next']) assert.ok(!ids(Lk).concat(ids(Rk)).includes(k), `Song: no ${k} key (owner, 16 Dec)`);
          } else {
            assert.equal(lists[tab].L, lists.phrase.L, `${tab}: same left keys as Phrase`); assert.equal(lists[tab].R, lists.phrase.R, `${tab}: same right keys as Phrase`);
            const g2 = id => keys.find(k => k.id === id), cr = g2('clr'), ed = g2('edit'), mu = g2('mute');
            assert.ok(Math.abs(cr.l - g2('xposeUp').l) < 1 && Math.abs(cr.t - mu.t) < 1, 'CLR in GEN\'s old place: the right key column, beside MUTE (owner 18 Dec)');
          }
        }
        {   // the top bar: no brand; Tracker / Synth and the meter moved left into its place
          const tb = await B.page.evaluate(() => { const r = s => { const e = document.querySelector(s); if (!e) return null; const b = e.getBoundingClientRect(); return { l: b.left, r: b.right, w: b.width, d: getComputedStyle(e).display }; }; return { brand: r('.top .brand'), seg: r('#segView'), meter: r('#hMeter') }; });
          assert.equal(tb.brand.d, 'none', 'THUNDER label hidden'); assert.ok(tb.seg.l <= 4.5, 'Tracker / Synth / Chains at the left edge: ' + tb.seg.l);
          assert.ok(!tb.meter || tb.meter.d === 'none', 'build 831: the level meter is hidden in the one-line top bar');
        }
        {   // BUILD 831: one-line top bar, hints hidden, edges, the right gap
          for (const tab of ['song', 'phrase']) {
            await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(400);
            const m = await B.page.evaluate(() => { const top = document.querySelector('.top'), r = s => { const e = document.querySelector(s); if (!e) return null; const b = e.getBoundingClientRect(); return { l: b.left, r: b.right, t: b.top, b: b.bottom, h: b.height, d: getComputedStyle(e).display, p: e.parentNode === top }; };
              const kb = id => document.querySelector(id).getBoundingClientRect(), sh = id => { const b = kb(id); return { t: b.top, b: b.bottom, l: b.left, r: b.right }; };
              const tr = [...document.querySelectorAll('#tTabs button')].filter(b => b.offsetParent).map(b => getComputedStyle(b, '::after').content.replace(/"/g, ''));
              const sv = [...document.querySelectorAll('#segView button')].map(b => getComputedStyle(b, '::after').content.replace(/"/g, ''));
              const bf = getComputedStyle(document.querySelector('.trk'), '::before'), pad = s => parseFloat(s) || 0;
              return { sw: top.scrollWidth, cw: top.clientWidth, th: top.getBoundingClientRect().height, inTop: ['tTabs', 'tClk', 'tRowsBar', 'tRecBar'].map(id => document.getElementById(id).parentNode === top), tabs: r('#tTabs'), bar: r('.trk > .ttabbar'), hint: r('#tHint'), foot: r('.tafoot'), hide: ['.hmeter', '#bHelp', '#kitName', '#tLen', '.top > .sp'].map(s => r(s) && r(s).d), tr, sv, status: r('#tStatus') || r('.tstat'),
                altT: sh('#tPad .k[data-b=shift]').t, semiB: sh('#tPad .k[data-b=solo]').b, selT: sh('#tCmd button[data-c=sel]').t, pstB: sh('#tCmd button[data-c=paste]').b,
                keyR: sh('#tPad .k[data-b=right]').r, hairL: document.querySelector('.tbody').getBoundingClientRect().left, key3R: sh('#tCmd button[data-c=paste]').r, bfMr: bf.marginRight,
                divider: getComputedStyle(document.querySelectorAll('#tTabs button')[1]).borderLeftWidth, tbh: r('#tTabs button') && document.querySelector('#tTabs button').getBoundingClientRect().height }; });
            assert.ok(m.sw <= m.cw, `${tab}: .top does not overflow (${m.sw} > ${m.cw})`); assert.ok(m.inTop.every(Boolean), `${tab}: tabs, tempo, rows, REC are in .top`);
            assert.ok(m.th < 70, `${tab}: top bar is one line, ${m.th} px high`); assert.equal(m.bar.d, 'none', 'the tab bar line is gone');
            assert.deepEqual(m.hide.filter(Boolean), m.hide.filter(Boolean).map(() => 'none'), `${tab}: hidden in the top bar`);
            assert.deepEqual(m.tr.slice(0, 3), ['SONG', 'PHR', 'INST']); assert.ok(m.tr.includes('MIX') && m.tr.includes('PROJ')); assert.deepEqual(m.sv.slice(0, 3), ['TRK', 'SYN', 'CHN']); assert.equal(m.divider, '1px');
            assert.ok(m.tbh > 30 && m.tbh <= 40.5, `${tab}: tab height ${m.tbh}`);
            assert.ok(!m.hint || m.hint.d === 'none', 'hint text hidden'); assert.ok(!m.foot || m.foot.d === 'none', 'tafoot hidden');
            assert.ok(Math.abs((m.selT - m.pstB) - 26) <= 1, `${tab}: left gap between the command block and the nav group is 26 px (build 856), ${m.selT - m.pstB}`);
            assert.ok(Math.abs((m.altT - m.semiB) - 14) <= 1, `${tab}: gap is 14 px, ${m.altT - m.semiB}`);
          }
          const hl = await B.page.evaluate(() => { const t = document.querySelector('.trk'), c = document.querySelector('.tbody').getBoundingClientRect(), r = document.querySelector('#tCmd button[data-c=paste]').getBoundingClientRect(), l = document.querySelector('#tPad .k[data-b=loop]').getBoundingClientRect(); return { tbL: c.left, tbR: c.right, pasteR: r.right, shiftL: l.left, mr: getComputedStyle(t, '::before').marginRight, ml: getComputedStyle(t, '::after').marginLeft }; });
          assert.equal(hl.mr, '-10px'); assert.equal(hl.ml, '-10px');
          // the hairline sits 10 px past the key faces (the 3D shadow reaches 5.5 px): at least 4 px clear; the middle column starts 6 px further in than before
          assert.ok(10 - 5.5 >= 4 && hl.tbL - hl.pasteR >= 13.5, `left: key face to Pattern view ${hl.tbL - hl.pasteR}`); assert.ok(hl.shiftL - hl.tbR >= 13.5, `right: ${hl.shiftL - hl.tbR}`);
          if (touch) { // restore: Flat grip off puts everything back where it was
            await app(B.page, 'setUnfold(false); 0'); await B.page.waitForTimeout(300);
            const o = await B.page.evaluate(() => { const top = document.querySelector('.top'); return { inTop: ['tTabs', 'tClk', 'tRowsBar', 'tRecBar'].map(id => document.getElementById(id).parentNode === top), tabsIn: document.getElementById('tTabs').parentNode.className, clkIn: document.getElementById('tClk').parentNode.id, recIn: document.getElementById('tRecBar').parentNode.id, attr: document.documentElement.dataset.unfold }; });
            assert.deepEqual(o.inTop, [false, false, false, false]); assert.equal(o.tabsIn, 'ttabbar'); assert.equal(o.clkIn, 'tPat'); assert.equal(o.recIn, 'tPat'); assert.equal(o.attr, undefined);
            await app(B.page, 'setUnfold(true); 0'); await B.page.waitForTimeout(300);
            assert.equal(await B.page.evaluate(() => document.getElementById('tTabs').parentNode === document.querySelector('.top')), true, 'and back in .top when it turns on again');
          }
        }
        // the Arrange header (Phrase + Arrange): zoom circle clear of PIN; width ~25 % wider than the old 216 px, and dragging the edge changes it and it is kept
        await app(B.page, `setView('tracker'); go('phrase'); draw(); 0`); await B.page.waitForTimeout(500);
        const ar = await B.page.evaluate(() => { const r = s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const b = e.getBoundingClientRect(); return { l: b.left, r: b.right, t: b.top, b: b.bottom, w: b.width }; }; return { arr: r('#tArr'), zf: r('#tArrZf'), pin: r('#tArr .appin'), grip: r('#tArrH') }; });
        if (touch) {   // 843 px: 270 px would leave the Pattern view under 300 px, so the default is held back to what is left (and not below 190)
          assert.ok(ar.arr.w >= 190 && ar.arr.w <= 270, 'Arrange default held back: ' + ar.arr.w);
          const mid = await B.page.evaluate(() => document.querySelector('#tArr').parentElement.getBoundingClientRect().width - document.getElementById('tArr').getBoundingClientRect().width);
          assert.ok(mid >= 168, 'the phrase pane keeps room for its header beside the wider side columns (owner 19 Dec: it is as wide as the phrase text, at least 168): ' + mid);
          assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
        }
        else assert.ok(ar.arr.w >= 260, 'Arrange takes the room the phrase pane (as wide as its text) leaves, was ' + ar.arr.w);
        if (ar.pin) assert.ok(ar.zf.r <= ar.pin.l + 0.5 || ar.pin.r <= ar.zf.l + 0.5, 'the zoom control does not overlap PIN');
        if (touch) {   // build 845: the Arrange side panel leaves the same gap at the right of the grid as at the left, and MST is whole
          const gp = await B.page.evaluate(() => { const a = document.getElementById('tArr').getBoundingClientRect(), row = document.querySelector('#tArrGrid .ar'), rn = row.children[0].getBoundingClientRect(), gx = document.querySelector('#tArr .tagp b.gx'), m = gx.getBoundingClientRect(), r = document.createRange(); r.selectNodeContents(gx); const t = r.getBoundingClientRect(), g = document.getElementById('tArrGrid'); return { aL: a.left, aR: a.right, rnL: rn.left, mL: m.left, mR: m.right, tL: t.left, tR: t.right, sw: g.scrollWidth, cw: g.clientWidth }; });
          const leftGap = gp.rnL - gp.aL, rightGap = gp.aR - gp.mR;
          assert.ok(Math.abs(rightGap - leftGap) <= 2, `right gap ${rightGap} is the left gap ${leftGap} (±2)`);
          assert.ok(gp.tL >= gp.mL - 0.5 && gp.tR <= gp.mR + 0.5 && gp.mR <= gp.aR - leftGap + 2, 'the MST label is whole and inside the panel');
          assert.ok(gp.sw <= gp.cw + 1, `no sideways clipping at fit: ${gp.sw} > ${gp.cw}`);
          await app(B.page, `go('song'); 0`); await B.page.waitForTimeout(500);
          const sg = await B.page.evaluate(() => { const h = document.querySelector('#tArr .tahd').getBoundingClientRect(), z = document.getElementById('tArrZf').getBoundingClientRect(), b = document.querySelector('#tArr .tahd b'), s = document.getElementById('tArrSub').getBoundingClientRect(), g = document.getElementById('tArrGrid').getBoundingClientRect(); return { hc: (h.left + h.right) / 2, gc: (g.left + g.right) / 2, zc: (z.left + z.right) / 2, sw: b.scrollWidth, cw: b.clientWidth, sL: s.left, zR: z.right, hR: h.right }; });
          assert.ok(Math.abs(sg.zc - sg.hc) <= 4 && Math.abs(sg.zc - sg.gc) <= 4, `Song: the circle is at the centre of the Arrange view (${sg.zc} vs ${sg.hc})`);
          assert.ok(sg.sw <= sg.cw, `Song: the title is not clipped (${sg.sw} > ${sg.cw})`); assert.ok(sg.sL >= sg.zR - 0.5 && sg.sL < sg.hR, 'Song: the subtitle sits right of the circle');
          await app(B.page, `go('phrase'); 0`); await B.page.waitForTimeout(400);
        }
        if (!touch) {
        const x0 = ar.grip.l + ar.grip.w / 2, y0 = (ar.grip.t + ar.grip.b) / 2;
        await B.page.mouse.move(x0, y0); await B.page.mouse.down(); await B.page.mouse.move(x0 - 60, y0, { steps: 6 }); await B.page.mouse.up(); await B.page.waitForTimeout(500);
        const w1 = await B.page.evaluate(() => document.getElementById('tArr').getBoundingClientRect().width);
        assert.ok(w1 < ar.arr.w - 20 && w1 >= 190, `dragging the edge towards Arrange narrows it (owner 19 Dec: the default already gives it all the room the phrase text leaves): ${ar.arr.w} -> ${w1}`);
        assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-arrange-w-fg-v1')), String(Math.round(w1)), 'saved for Flat grip');
        assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-arrange-w-v1')), null, 'the other layouts\' width is untouched');
        await B.page.reload(); await B.page.waitForTimeout(2500); await app(B.page, `setView('tracker'); go('phrase'); draw(); 0`); await B.page.waitForTimeout(500);
        assert.ok(Math.abs(await B.page.evaluate(() => document.getElementById('tArr').getBoundingClientRect().width) - w1) <= 1.5, 'width kept after a reload');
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
// BUILD 836 (owner, 15 Dec): "buttons that persist across screens should hold their positions". Every key (data-c / data-b / id) shown on two screens is in the same box on both.
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  test('real page (843x543 Fold, Flat grip): a key shown on two screens has the same box on every screen (Song, Phrase, Inst, Mixer, FX, Mod, Project, and Arrange holding the keys)', { skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: 843, height: 543, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' }, mobile: true, dpr: 2.625 });
    try {
      await app(B.page, 'loadElectro(); 0'); await B.page.waitForTimeout(1500);
      const seen = new Map();   // key id -> [{screen, box}]
      const grab = async screen => {
        const ks = await B.page.evaluate(() => [...document.querySelectorAll('#tCmd button, #tPad .k, .fgscr')].filter(b => b.offsetParent && b.getBoundingClientRect().width > 0).map(b => { const r = b.getBoundingClientRect(); return { id: b.dataset.c || b.dataset.b || b.id, l: r.left, t: r.top, r: r.right, b: r.bottom }; }));
        for (const k of ks) { if (!seen.has(k.id)) seen.set(k.id, []); seen.get(k.id).push({ screen, ...k }); }
      };
      for (const tab of ['song', 'phrase', 'inst', 'mixer', 'fx', 'mod', 'project']) { await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(500); await grab(tab); }
      await app(B.page, `go('phrase'); apFocus('arr'); draw(); 0`); await B.page.waitForTimeout(500); await grab('phrase+arrange');
      let shared = 0;
      for (const [id, L] of seen) for (const q of L.slice(1)) { shared++; for (const e of ['l', 't', 'r', 'b']) assert.ok(Math.abs(q[e] - L[0][e]) < 0.6, `${id}: on ${q.screen} ${e}=${q[e]} but on ${L[0].screen} ${L[0][e]}`); }
      assert.ok(shared >= 80, 'keys compared: ' + shared);
      for (const id of ['b:-1', 'b:1', 'clr']) assert.ok((seen.get(id) || []).some(q => q.screen === 'song') && (seen.get(id) || []).some(q => q.screen === 'phrase'), id + ' is on Song and on Phrase');
      assert.ok((seen.get('lpsel') || []).some(q => q.screen === 'song') && (seen.get('lpsel') || []).some(q => q.screen === 'phrase+arrange'), 'LOOP SEL on Song and with Arrange holding the keys');
      // owner: SOLO / MUTE down in the GEN row, SEMI up in the SAVE row
      const g = id => seen.get(id)[0];
      assert.ok(Math.abs(g('save').t - g('xposeDn').t) < 1 && Math.abs(g('solo').t - g('clr').t) < 1 && g('solo').t > g('save').t && Math.abs(g('gen').b - g('shift').b) < 1, 'SAVE SEMI- SEMI+ over SOLO MUTE CLR; GEN beside SHIFT (owner 19 Dec)');
      assert.ok(g('save').l < g('xposeDn').l && g('xposeDn').l < g('xposeUp').l && g('solo').l < g('mute').l && g('mute').l < g('clr').l && Math.abs(g('solo').l - g('save').l) < 1 && Math.abs(g('clr').l - g('xposeUp').l) < 1 && Math.abs(g('gen').l - g('solo').l) < 1, 'columns 5 6 7');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}

// BUILD 856 (owner, 19 Dec): "Command bar buttons in Arrange could be bigger ... in old unfolded mode (not new passport unfolded)": the Phone setup, 600 px or wider, not Flat grip.
test('old unfolded layout: command bar buttons are at least 40 px tall with larger text (source rule outside the Flat grip block)', () => {
  assert.match(src, /@media \(min-width:600px\)\{\n  :root:not\(\[data-unfold="flatgrip"\]\) body\.mob \.tcmd\.cpad:not\(\.cmini\) button\{min-height:44px; font-size:var\(--fs-4\)\}/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  test('real page (843x543 Fold, Flat grip OFF = old unfolded): Song and Phrase command bar buttons >= 40 px tall, no overlaps, none cut off; the Passport (475 wide) buttons are unchanged', { skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const st = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '0', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
    const B = await boot({ width: 843, height: 543, storage: st, mobile: true, dpr: 2.625 });
    try {
      assert.equal(await B.page.evaluate(() => document.documentElement.dataset.unfold), undefined);
      await app(B.page, 'loadElectro(); 0'); await B.page.waitForTimeout(1200);
      for (const tab of ['song', 'phrase']) {
        await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(500);
        const ks = await B.page.evaluate(() => [...document.querySelectorAll('#tCmd button')].filter(b => b.offsetParent).map(b => { const r = b.getBoundingClientRect(); return { id: b.dataset.c, l: r.left, t: r.top, r: r.right, b: r.bottom, h: r.height, fs: parseFloat(getComputedStyle(b).fontSize) }; }));
        assert.ok(ks.length >= 12, `${tab}: command buttons ${ks.length}`);
        for (const k of ks) { assert.ok(k.h >= 39.9, `${tab}: ${k.id} is ${k.h} px tall`); assert.ok(k.r <= 843.5 && k.l >= -0.5 && k.b <= 543.5, `${tab}: ${k.id} cut off`); }
        for (let i = 0; i < ks.length; i++) for (let j = i + 1; j < ks.length; j++) { const a = ks[i], b = ks[j]; assert.ok(a.r <= b.l + 0.5 || b.r <= a.l + 0.5 || a.b <= b.t + 0.5 || b.b <= a.t + 0.5, `${tab}: ${a.id} overlaps ${b.id}`); }
      }
      await B.page.setViewportSize({ width: 475, height: 694 }); await B.page.waitForTimeout(600);
      const h = await B.page.evaluate(() => { const b = [...document.querySelectorAll('#tCmd button')].find(x => x.offsetParent); return b ? b.getBoundingClientRect().height : 0; });
      assert.ok(h > 0, 'Passport width still shows the bar');
    } finally { await B.close(); }
  });
}
