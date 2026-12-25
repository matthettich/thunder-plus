// ONE COLOUR PER MODULE (24 Dec 2026, design step 7): a …waves / …chains module is one group colour, title bar and body, with ink text that keeps
// 4.5 : 1 in every skin; square sliders whose filled part follows the value; a module's own help text is in its ?, not on the module.
// The browser part (TP_BROWSER_TESTS=1) puts every module type on the patch and reads every text's resolved colours in every skin.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const EDS = ['chains', 'waves'];
const core = src => { const m = src.match(/const NC_GRP = [\s\S]*?\nfunction ncColours\([\s\S]*?\n\}\n/); assert.ok(m, 'ncColours'); return m[0]; };
const hex = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16));

test('module colour: the same maths in both editors', () => { assert.equal(core(H.read('chains/index.html')), core(H.read('waves/index.html'))); });
for (const ed of EDS){
  const src = H.read(ed + '/index.html');
  test(ed + ': every group colour reads with the hardest inks, and stays a colour', () => {
    const c = vm.createContext({ Math }); vm.runInContext(core(src) + 'this.f = ncColours; this.r = ncRatio;', c);
    const cats = [...src.matchAll(/^  \['[^'§][^']*', '(#[0-9a-f]{6})', \[/gm)].map(m => m[1]); assert.ok(cats.length >= 15);
    // [panel, ink]: white and black pages, a red page, and the pairs that start near 4.5 : 1 (hot pink on black, pink on mint, mustard on lilac)
    for (const [p, i] of [['#ffffff', '#111111'], ['#000000', '#f2f2f2'], ['#000000', '#ff2d78'], ['#e6f8f3', '#d6247e'], ['#e3d9f6', '#8a6400'], ['#c8201f', '#fff4ec'], ['#9bbc0f', '#0f380f']])
      for (const cat of cats){
        const o = c.f(hex(p), hex(i), hex('#7a58c8'), hex(i), hex(cat)), at = p + ' ' + i + ' ' + cat;
        for (const [fg, bg] of [['nfg', 'nbg'], ['nfg', 'ngroove'], ['nmod', 'nbg'], ['nfg', 'nsel']]) assert.ok(c.r(o[fg], o[bg]) >= 4.5, at + ' ' + fg + ' on ' + bg + ' ' + c.r(o[fg], o[bg]).toFixed(2));
        assert.notDeepEqual([...o.nbg], hex(p), at + ': the module is coloured');
      }
  });
  test(ed + ': the slider fill follows every place a value is written', () => {
    assert.match(src, /const show = \(\) => \{ inp\.value = n\.m\.params\[key\]; fill\(\);/);
    assert.match(src, /setParam\(n, key, \+inp\.value, true\); fill\(\);/);   // dragged, wheel, finger
    assert.match(src, /out\.textContent = fmt\(\+n\.m\.params\[key\]\); fill\(\);\n    \};/);   // typed
  });
}

const PW = process.env.PLAYWRIGHT || '/opt/node-tools/node_modules/playwright/index.mjs';
const browser = process.env.TP_BROWSER_TESTS === '1';

// Every visible text in a module, as [ratio, what]. Dimmed looks that mean "off" (bypassed, chain off, set by a macro knob) are left out.
const MEASURE = () => {
  const rgba = s => { const v = (s.match(/-?[\d.]+(e-?\d+)?/g) || []).map(Number); if (!v.length) return [0, 0, 0, 0]; const k = s.startsWith('color(') ? 255 : 1; return [v[0] * k, v[1] * k, v[2] * k, v.length > 3 ? v[3] : 1]; };
  const over = (top, bot) => [0, 1, 2].map(i => top[i] * top[3] + bot[i] * (1 - top[3]));
  const lum = c => c.slice(0, 3).reduce((t, v, i) => { const x = v / 255; return t + [.2126, .7152, .0722][i] * (x <= .04045 ? x / 12.92 : Math.pow((x + .055) / 1.055, 2.4)); }, 0);
  const out = [], bench = rgba(getComputedStyle(document.body).backgroundColor);
  for (const node of document.querySelectorAll('.node[data-nc]')){
    const veil = node.classList.contains('selected') ? getComputedStyle(node, '::after') : null;
    for (const el of node.querySelectorAll('*')){
      const field = el.matches('select, textarea, input:not([type=range]):not([type=checkbox])');
      if (!field && ![...el.childNodes].some(c => c.nodeType === 3 && c.textContent.trim())) continue;
      if (el.matches('option') || !el.getClientRects().length || el.closest('[hidden], .row.setby') || (node.classList.contains('bypassed') && el.closest('.ports, .body'))) continue;
      let op = 1, bg = null; const layers = [];
      for (let a = el; a && a !== node.parentElement; a = a.parentElement){ const cs = getComputedStyle(a); op *= +cs.opacity; const c = rgba(cs.backgroundColor); if (c[3] > 0) layers.push(c); }
      if (!op || getComputedStyle(el).visibility === 'hidden') continue;
      bg = layers.reverse().reduce((b, l) => over(l, b), bench);
      const c = rgba(getComputedStyle(el).color); let fg = over([c[0], c[1], c[2], c[3] * op], bg);
      if (veil){ const v = rgba(veil.backgroundColor); v[3] *= +veil.opacity; fg = over(v, fg); bg = over(v, bg); }
      const x = lum(fg), y = lum(bg);
      out.push([(Math.max(x, y) + .05) / (Math.min(x, y) + .05), node.querySelector('header .t').textContent + ' ' + el.tagName.toLowerCase() + '.' + el.className + ' "' + (el.textContent || el.value || '').trim().slice(0, 24) + '"']);
    }
  }
  return out;
};

test('module colour: every text on every group colour is 4.5 : 1 in every skin; help is behind the ?; cables meet their jacks', { skip: !browser, timeout: 600000 }, async () => {
  const { pathToFileURL } = require('url'), path = require('path');
  process.env.PLAYWRIGHT = PW;
  const L = await import(pathToFileURL(path.join(__dirname, 'sweep/ui-lib.mjs')).href);
  const A = await L.boot({ width: 1200, height: 800 });
  let skins;
  try { skins = JSON.parse(await L.app(A.page, `JSON.stringify(SKINS.map(k => { applySkin(k.id); return [k.id, k.base === 'term' ? termFrameCss() : '']; }))`)); } finally { await A.close(); }
  assert.ok(skins.length > 40, 'skins ' + skins.length);
  const B = await L.boot({ width: 1440, height: 900 });
  try {
    for (const ed of EDS){
      const base = B.url.replace(/index\.html.*$/, ''), page = B.page;
      await page.goto(base + ed + '/index.html'); await page.waitForSelector('.pitem', { state: 'attached' });
      const types = await page.evaluate(() => [...new Set([...document.querySelectorAll('.pitem[data-type]')].map(e => e.dataset.type))]);
      assert.ok(types.length > 60, ed + ' types ' + types.length);
      const mods = types.map((type, i) => ({ id: 'm' + i, type, scope: 'mono', pos: [(i % 12) * 330, Math.floor(i / 12) * 900], collapsed: false, params: {} }));
      const first = t => mods.find(m => m.type === t), lfo = first('lfo'), cables = [];
      for (const [t, k] of [['delay', 'mix'], ['vcf', 'cutoff']]) if (first(t) && lfo) cables.push({ from: [lfo.id, 'out'], to: [first(t).id, 'p:' + k], bend: 0 });
      mods.push({ id: 'c1', type: 'lfo', scope: 'mono', pos: [0, -300], collapsed: true, params: {} });
      const doc = { format: ed === 'chains' ? 'chains.patch' : undefined, meta: { name: 'colour' }, view: { x: 0, y: 0, zoom: 1, ui: 2 }, st2: 1, ti2: 1, voice: { maxVoices: 8 }, modules: mods, cables, groups: [], custom: [], transport: { tempo: 120 } };
      await page.evaluate(([k, d]) => { localStorage.clear(); localStorage.setItem(k, JSON.stringify(d)); }, [ed + '.patch', doc]);
      await page.goto(base + ed + '/index.html'); await page.waitForSelector('.node'); await page.waitForTimeout(1000);
      // one selected module of each kind of look: its dimmed overlay counts too
      await page.evaluate(() => { document.querySelector('.node[data-nc]').classList.add('selected'); const s = document.createElement('style'); s.id = 'tpSkin'; document.head.append(s); });
      assert.equal(await page.locator('.node[data-nc]').count(), mods.length, ed + ': every module has a colour');
      for (const [id, css] of skins){
        await page.evaluate(c => { document.getElementById('tpSkin').textContent = c; }, css);
        const got = await page.evaluate(MEASURE);
        assert.ok(got.length > 500, ed + ' ' + id + ': texts ' + got.length);
        const bad = got.filter(g => g[0] < 4.5);
        assert.deepEqual(bad.slice(0, 8).map(g => g[0].toFixed(2) + ' ' + g[1]), [], `${ed} ${id}: ${bad.length} texts under 4.5 : 1`);
      }
      // HELP: nothing on the module, all of it in the ? (closed until asked for)
      const help = ed === 'chains' ? ['trackIn', /Tracker track 1 in/] : ['out', /comes out on Bus|Comes out on Bus/];
      const sel = `.node[data-id="${first(help[0]).id}"]`;
      assert.equal(await page.locator(sel + ' .status').count(), 0);
      assert.equal(await page.locator('#mhelp:visible').count(), 0);
      await page.evaluate(s => document.querySelector(s + ' .mq').click(), sel);
      assert.match(await page.locator('#mhelp').textContent(), help[1]);
      // every cable ends on its jacks
      const off = await page.evaluate(() => { const w = document.querySelector('.world').getBoundingClientRect(), z = new DOMMatrix(getComputedStyle(document.querySelector('.world')).transform).a;
        const jacks = [...document.querySelectorAll('.jack')].map(j => { const r = j.getBoundingClientRect(); return [(r.x + r.width / 2 - w.x) / z, (r.y + r.height / 2 - w.y) / z]; });
        return [...document.querySelectorAll('svg.cables path.cln')].flatMap(p => [p.getPointAtLength(0), p.getPointAtLength(p.getTotalLength())]).map(q => Math.min(...jacks.map(j => Math.hypot(j[0] - q.x, j[1] - q.y)))); });
      assert.equal(off.length, cables.length * 2); for (const d of off) assert.ok(d < 3, ed + ': a cable end ' + d.toFixed(1) + ' px from a jack');
      assert.deepEqual(B.errors.filter(e => /pageerror/.test(e)), []);
    }
  } finally { await B.close(); }
});
