// VIEW TRACE (build 867, code-quality plan D2): did a change to the cursor / paging / Pattern view code change a frame? Plays the same session on the real page (real keys, ELECTRO, the playhead
// put on given song rows) and writes one line a step: the cursor, Arrange's first row and page flag, its real scroll, the open track and phrase, who has the keys, the song row the
// Pattern view shows, and a hash of the text grid, the Arrange grid and the info line. Run it on the old build and the new one: the two files must be the same.
//   node tests/sweep/view-trace.mjs --out=/tmp/view-before.txt          (then the new build with --out=/tmp/view-after.txt, and: diff)
import fs from 'fs'; import path from 'path';
import { boot, app, ROOT } from './ui-lib.mjs';
const arg = (k, d) => { const a = process.argv.find(x => x.startsWith('--' + k + '=')); return a ? a.slice(k.length + 3) : d; };
const SONG = fs.readFileSync(path.join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8'), out = [];
const LAYS = [{ n: 'desktop', w: 1600, h: 1000 }, { n: 'low desktop', w: 1280, h: 620 }, { n: 'narrow', w: 520, h: 900 }];
const LOOK = `(() => { const H = s => { let h = 5381; for (let i = 0; i < s.length; i++) h = (h * 33 ^ s.charCodeAt(i)) >>> 0; return h.toString(16); };
  return [tv, cs.song.x + ',' + cs.song.y, 'top ' + cs.song.top + (cs.song.pg ? ' paged' : ''), 'at ' + Math.round(arrGrid.scrollTop), 'line ' + cs.phrase.x + ',' + cs.phrase.y + ' ' + cs.phrase.top, 't' + cTrack, 'p' + cPhrase, 's' + cSect, 'fx' + cFxT,
    apF || '-', pvActive() && pvLay ? 'shows ' + pvLay.y : '', phShown ? [phShown.x, phShown.y, phShown.p].join(':') : '', tv === 'mixer' ? 'meters' : H(grid.innerHTML), H(arrGrid.innerHTML), H($('tInfo').textContent), H(JSON.stringify(cs))].join(' | '); })()`;
for (const L of LAYS) {
  const B = await boot({ width: L.w, height: L.h, storage: { 'thunderplus-platform-v1': 'desktop' } }), { page } = B;
  await page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), SONG); await page.waitForTimeout(600);
  await app(page, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, 1)`);
  const idle = `workT = arrActT = arrHandT = arrTouchT = navT = arrUserT = -1e9;`;
  const step = async (what, src) => { if (src) await app(page, `(() => { ${src}; return 1; })()`); await page.waitForTimeout(70); out.push(`${L.n} · ${what} | ` + await app(page, LOOK)); };
  const keys = async (...K) => { for (const k of K) { await page.keyboard.press(k); await step(k); } };
  // The playhead on a song row: what one frame does with it, then the transport back as it was (the page's own clock never sees it)
  const play = async rows => { for (const [y, st = 0] of rows) await step('playhead ' + y, `const T = [tp.on, tp.mode, tp.pos]; tp.on = true; tp.mode = 'song'; tp.pos = S.song[${y}].map(c => { const f = c >= 0 ? firstPhrase(c) : -1; return f >= 0 ? {row:${y}, sect:c, phrase:f, step:${st}, cr:0} : null; }); try { followPlay(); draw(); window.__vt = ${LOOK}; } finally { [tp.on, tp.mode, tp.pos] = T; }`).then(async () => out.push('    in play | ' + await app(page, 'window.__vt'))); };
  const last = await app(page, `(() => { let y = 255; while (y > 0 && !S.song[y].some(v => v >= 0)) y--; return y; })()`), R = [0, 6, 14, 22, 30, 45, last, 1].filter(y => y <= last).map((y, i) => [y, i * 2]);
  const start = (tvv, pv) => `apFocus(null); arrBack = null; apPin = false; selA = null; pvSetMode(${pv}); tv = 'song'; cs.song.x = 1; cs.song.y = 2; cs.song.top = 0; cs.song.pg = false; cs.phrase.x = cs.phrase.y = cs.phrase.top = 0; ${idle} draw(); go('${tvv}'); draw()`;
  for (const pv of [false, true]) {
    await step('phrase, pattern ' + pv, start('phrase', pv));
    await keys('Alt+ArrowDown', 'Alt+ArrowDown', 'Alt+Shift+ArrowDown', 'Alt+Shift+ArrowRight', 'ArrowDown', 'ArrowRight', 'Control+Home', 'Control+End', 'Control+Home');
    await keys('Alt+a', 'ArrowDown', 'ArrowDown', 'ArrowRight', 'ArrowRight', 'PageDown', 'PageDown', 'ArrowLeft', 'ArrowUp', 'Alt+a');
    await step('keys to Arrange', `apFocus('arr', true); draw()`); await keys('PageDown', 'ArrowRight', 'ArrowRight', 'ArrowDown');
    await step('the open phrase’s block far off', `cs.song.y = Math.min(200, ${last} + 40); cs.song.top = cs.song.y - 3; draw()`); await step('again', 'draw()'); await step('PIN', 'apPin = true; draw()'); await keys('ArrowUp', 'ArrowRight');
    await step('keys back', 'apPin = false; apFocus(null); draw()'); await keys('Control+z');
    for (const f of [0, 1, 2]) for (const k of [false, true]) { await step(`FOLLOW ${f}${k ? ', Arrange has the keys' : ''}`, start('phrase', pv) + `; followMode = ${f}; followOn = ${f === 2}; fpMem = fpHome = null; ${k ? `apFocus('arr', true); draw();` : ''} ${idle}`); await play(R); await step('after', idle + 'draw()'); }
  }
  for (const grid of [false, true]) { await step('song, plain grid ' + grid, `songGrid = ${grid}; ${start('song', false)}`); await keys('ArrowDown', 'PageDown', 'PageDown', 'ArrowRight', 'ArrowUp', 'PageUp', 'Control+End', 'Control+Home');
    for (const f of [0, 1, 2]) { await step('FOLLOW ' + f, `followMode = ${f}; followOn = ${f === 2}; fpMem = fpHome = null; ${start('song', false)}`); await play(R); } }
  await step('mixer', `songGrid = false; ${start('mixer', false)}`); await keys('ArrowRight', 'ArrowRight', 'Alt+ArrowDown', 'Alt+ArrowDown', 'Alt+a', 'ArrowDown', 'ArrowRight', 'Escape');
  const er = B.errors.filter(e => /pageerror/.test(e)); if (er.length) out.push(L.n + ' ERRORS ' + er.join(' ; '));
  await B.close();
}
fs.writeFileSync(arg('out', '/tmp/view-trace.txt'), out.join('\n') + '\n'); console.log(out.length + ' lines' + (out.some(l => / ERRORS /.test(l)) ? ', with page errors' : ''));
