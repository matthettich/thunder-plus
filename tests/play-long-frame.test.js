// NO LONG FRAME AT PLAY (build 826; owner, Windows desktop, 14 Dec: one 120-240 ms main-thread frame right after PLAY).
// Trace (headless, ELECTRO): the first PLAY of a session spent ~280-330 ms of its first long task in songLenTab (the header's LEFT / TO
// readout: a whole simulated pass of the song, run by the first draw after PLAY). It is now worked out in 8 ms slices (songLenTabAsync),
// started while stopped (lenPrewarm), and PLAY itself never runs it. Nothing audible or scheduled depends on it. Undo: HANDOVER 15 Dec.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, what + ' moved'); return m[0]; };

test('source: tickLen (playing) and ncLenTxt never run the whole-song pass synchronously; the stopped branch prewarms', () => {
  const tl = cut(/\nfunction tickLen\(now\)\{[\s\S]*?\n\}\n/, 'tickLen');
  assert.match(tl, /if \(!lenTabOk\(top\)\)\{ if \(!tp\.lenWait\)\{ tp\.lenWait = 1; songLenTabAsync\(top,/);
  assert.ok(tl.indexOf('lenTabOk(top)') < tl.indexOf('songLenTab(top)'), 'the sync call comes only after the ready check');
  assert.match(tl, /\n    lenPrewarm\(\);\n/);
  const nc = cut(/\nfunction ncLenTxt\(\)\{[\s\S]*?\n\}\n/, 'ncLenTxt');
  assert.match(nc, /if \(!lenTabOk\(top\)\)\{ songLenTabAsync\(top,[^\n]*return null; \}/);
  // no other caller of the sync pass
  assert.equal((src.match(/songLenTab\(/g) || []).length, 3, 'definition + the two guarded calls');
});
test('source: tStart does not call songLenTab / songRemain itself', () => {
  const ts = cut(/\nfunction tStart\(mode, o\)\{[\s\S]*?\n\}\n/, 'tStart');
  assert.doesNotMatch(ts, /songLenTab\(|songRemain\(/);
});
test('the sliced build gives the same table as the synchronous one, in several slices, and an edit while it runs only makes it stale', async () => {
  const body = [cut(/const lenTabOk = [^\n]*/, 'lenTabOk'), cut(/function songLenTab\([\s\S]*?\n\}\n/, 'songLenTab'), cut(/function songLenTabAsync\([\s\S]*?\n\}\n/, 'songLenTabAsync')].join('\n');
  let steps = 0, perfT = 0;
  const mk = () => { let i = 0; return { time: 10, alive: () => i < 60, step: () => { steps++; perfT += 3; const r = { t: 10 + i * 0.5, line: 0.5, pos: [{ row: Math.floor(i / 4) }, null, { row: Math.floor(i / 4) }] }; i++; return r; } }; };
  const c = { performance: { now: () => perfT }, makeSeq: mk, MT: 16, COARSE: false, tp: { on: false }, songVer: 1, S: {}, lenTab: null, setTimeout: (f) => { c.q.push(f); return 1; }, q: [] };
  vm.createContext(c); vm.runInContext('let lenBuild = null, lenTab = null, songVer = 1, S = {};\n' + body + '\nthis.sync = songLenTab; this.async = songLenTabAsync; this.get = () => lenTab; this.edit = () => songVer++;', c);
  const want = c.sync(0); const ref = { end: want.end, at: [...want.at] };
  vm.runInContext('lenTab = null', c); steps = 0;
  let done = 0; c.async(0, () => done++); let slices = 0;
  while (c.q.length && slices < 100) { c.q.shift()(); slices++; }
  assert.equal(done, 1); assert.ok(slices > 3, 'ran in slices: ' + slices); assert.equal(steps, 60);
  const got = c.get(); assert.equal(got.end, ref.end); assert.deepEqual([...got.at], ref.at);
  // an edit in the middle: the table still lands (stamped with the version it started on), and a second wait on the same job shares it
  vm.runInContext('lenTab = null', c); done = 0; c.async(0, () => done++); c.async(0, () => done++); c.q.shift()(); c.edit();
  while (c.q.length) c.q.shift()(); assert.equal(done, 2); assert.equal(c.get().v, 1);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: the longest main-thread task within 500 ms after the first PLAY of ELECTRO is well under the 450 ms it was; the first note keeps its lead; LEFT fills in', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const longest = [], leads = [];
  for (let k = 0; k < 3; k++) {
    const B = await boot({ width: 1600, height: 1000 }), pg = B.page;
    try {
      await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E); await pg.waitForTimeout(1800);   // (the prewarm waits 600 ms after the last redraw, then idles)
      await pg.evaluate(() => { window.__lt = []; window.__t0 = 0; new PerformanceObserver(l => { for (const e of l.getEntries()) window.__lt.push([e.startTime, e.duration]); }).observe({ entryTypes: ['longtask'] }); });
      await pg.evaluate(() => { window.__t0 = performance.now(); });
      await pg.keyboard.press('Space'); await pg.waitForTimeout(700);
      const r = await pg.evaluate(() => ({ lt: window.__lt.map(([s, d]) => [s - window.__t0, d]), on: window.__seqTest.ev('tp.on'), lead: window.__seqTest.ev('tp.t0 - ctx.currentTime'), txt: document.getElementById('tLen').dataset.t || '' }));
      assert.equal(r.on, true);
      longest.push(Math.max(0, ...r.lt.filter(x => x[0] < 500).map(x => x[1]))); leads.push(r.lead);
      assert.match(r.txt, /^(LEFT|TO) \d+:\d\d$/, 'the readout is filled in: ' + r.txt);
    } finally { await B.close(); }
  }
  longest.sort((a, b) => a - b);
  assert.ok(longest[1] < 320, 'median longest task after PLAY ' + longest.join(',') + ' ms (was ~450 before the change on this machine)');
  // the first note: the start time is the clock + 80 ms (+150 ms when engine nodes were made); a pass of the song in front of it would have eaten that lead
  for (const l of leads) assert.ok(l < 0.6, 'start lead ' + l);
});
