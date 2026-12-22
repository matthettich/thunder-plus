// THE RENDERS, BIT FOR BIT (audit D5, build 866): renders the end of ELECTRO through the app itself in a real browser (RENDER SONG, STEMS, a phrase, song rows, a phrase to a slot) and keeps what came
// out in a folder. Run it before and after a change that should not be heard:
//   node tests/sweep/render-hash.mjs DIR1    (change the code)    node tests/sweep/render-hash.mjs DIR2 --check DIR1
// Two halves, because the browser's own mix is not repeatable to the last bit on a song of many tracks (the same code run twice differs there):
//   EXACT: everything handed to pass() (events, tracks, length, rate, limiter, master effects, seed, every pad buffer), and the files made from a fixed stand-in for its audio; the MIDI file; the length readouts.
//   AUDIO: the real pass(): the largest difference from the other run's file, in 24-bit steps (0: the same file). Compare it with that of two runs of the same code.
// Math.random is a fixed sequence restarted before each render (RENDER PART had no seed before 22 Dec). The results belong to one machine and browser: do not keep them in the repo. --song FILE: another project.
import fs from 'fs'; import path from 'path'; import { open, dismiss, ROOT } from './seq-lib.mjs';
const arg = k => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : null; }, DIR = process.argv[2]; if (!DIR || DIR.startsWith('--')) { console.error('usage: render-hash.mjs DIR [--check DIR] [--song FILE]'); process.exit(2); }
const A = await open(), { page } = A, run = src => page.evaluate(s => window.__seqTest.ev(s), `(async()=>{${src}\n})()`);
// (the audio threads and the pad workers have a Math.random of their own: the same fixed sequence goes in front of their code)
await page.addInitScript(() => { const seed = 'if (!globalThis.__fixR){ globalThis.__fixR = 1; let s = 77; Math.random = () => { s = Math.imul(s, 1664525) + 1013904223 >>> 0; return s / 4294967296; }; }\n';
  const url = URL.createObjectURL(new Blob([seed], { type: 'text/javascript' })), add = AudioWorklet.prototype.addModule; AudioWorklet.prototype.addModule = async function (...a) { await add.call(this, url); return add.apply(this, a); };
  const B = window.Blob; window.Blob = class extends B { constructor(p, o) { super(p && o && /javascript/.test(o.type || '') && p.length && typeof p[0] === 'string' ? [seed, ...p] : p, o); } }; });
await page.reload(); await page.waitForFunction(() => !!window.__seqTest); await page.waitForTimeout(1500); await dismiss(page);
await page.evaluate(t => window.__seqTest.load(t, 'x.thunder'), fs.readFileSync(arg('--song') || path.join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8')); await page.waitForTimeout(2500);
await run(`window.__hex = async b => [...new Uint8Array(await crypto.subtle.digest('SHA-1', b))].map(x => x.toString(16).padStart(2, '0')).join(''); const hex = window.__hex;
  const wv = wavN, ps = pass, as = assignSample, ch = b => Promise.all(Array.from({length:b.numberOfChannels}, (_, c) => hex(b.getChannelData(c))));
  wavN = (c, sr, b) => { const u = wv(c, sr, b); window.__R.files.push(u); return u; };
  assignSample = (p, d, sr, n, d2, id) => { window.__R.files.push(wv([d, d2], sr, 24)); return as(p, d, sr, n, d2, id); };
  pass = async (evs, keep, N, sr, getB, lim, mfx) => { const pads = {}; for (const e of evs) if (e.type === 'note'){ const k = e.pad + (e.rev ? 'r' : ''), b = pads[k] ? null : getB(e.pad, e.rev, e.st); if (b) pads[k] = await ch(b); }
    window.__R.pass.push({n:evs.length, evs:await hex(new TextEncoder().encode(JSON.stringify(evs))), keep:[...keep].join(), N, sr, lim, mfx, seed:rsActive, prog:!!passProg, pads});
    if (!window.__stub) return ps(evs, keep, N, sr, getB, lim, mfx);
    let s = 9; return [0, 1].map(() => { const d = new Float32Array(N); for (let i = 0; i < N; i++){ s = Math.imul(s, 1664525) + 1013904223 >>> 0; d[i] = i < N * 0.8 ? (s / 4294967296 - 0.5) * 0.7 : 0; } return d; }); };
  pickOut = async () => ({dl:true}); writeOut = async () => {}; ex.sr = 48000; ex.bits = 24; ex.norm = true; rsSet(4242);
  window.__reseed = () => { let s = 0x2545F491; Math.random = () => { let x = s += 0x6D2B79F5; x = Math.imul(x ^ x >>> 15, x | 1); x ^= x + Math.imul(x ^ x >>> 7, x | 61); return ((x ^ x >>> 14) >>> 0) / 4294967296; }; };
  let y = 255; while (y && !S.song[y].some(v => v >= 0)) y--; S.renderFrom = y; window.__last = y; saveSong(); return 1;`);
fs.mkdirSync(DIR, { recursive: true });
const out = {}, at = `setView('tracker'); selA = null; cs.song.y = window.__last; cs.song.x = 0; cTrack = 0; cSect = S.song[window.__last][0]; cPhrase = firstPhrase(cSect);`;
const JOBS = { song: `await renderOut(false)`, stems: `await renderOut(true)`, 'part phrase': `${at} go('phrase'); selA = null; await renderPart('wav')`, 'part song row': `${at} go('song'); selA = null; await renderPart('wav')`,
  'part song row 0': `${at} go('song'); selA = null; cs.song.y = 0; await renderPart('wav')`,
  'part phrase to a slot': `${at} go('phrase'); selA = null; const P = renderPart('pad'); for (let i = 0; i < 100 && !document.querySelector('.ask .askitem'); i++) await new Promise(r => setTimeout(r, 50)); document.querySelector('.ask .askitem').click(); await P` };
for (const stub of [true, false]) for (const [name, src] of Object.entries(JOBS)) {
  const r = await run(`window.__stub = ${stub}; window.__reseed(); window.__R = {files:[], pass:[]}; tStop(); ${src}; const R = window.__R, b64 = u => { let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s); };
    return {pass:R.pass, toast:($('toast') || {}).textContent, sum:await Promise.all(R.files.map(window.__hex)), raw:${stub} ? [] : R.files.map(b64)};`);
  if (stub) out[name] = { pass: r.pass, toast: r.toast, files: r.sum }; else r.raw.forEach((b, i) => fs.writeFileSync(path.join(DIR, `${name} ${i}.wav`), Buffer.from(b, 'base64')));
  process.stderr.write((stub ? 'exact: ' : 'audio: ') + name + '\n');
}
out['MIDI file'] = await run(`S.renderFrom = 0; const E = songMidiEvents(); return {n:E.tr.reduce((a, t) => a + t.length, 0), sum:await window.__hex(new TextEncoder().encode(JSON.stringify(E)))};`);
out['length readouts'] = await run(`lenCache.clear(); const a = songRemain(0), b = songRemain(window.__last); lenTab = null; const T = songLenTab(0), t0 = [T.end, ...T.at]; lenTab = null; await new Promise(r => songLenTabAsync(0, r)); return {a, b, sync:t0, sliced:[lenTab.end, ...lenTab.at]};`);
out['page errors'] = A.errors; await A.close(); fs.writeFileSync(path.join(DIR, 'exact.json'), JSON.stringify(out, null, 1));
const was = arg('--check'); if (was) { let bad = 0; const W = JSON.parse(fs.readFileSync(path.join(was, 'exact.json'), 'utf8'));
  for (const k of new Set([...Object.keys(W), ...Object.keys(out)])) { const same = JSON.stringify(W[k]) === JSON.stringify(out[k]); if (!same) bad++; console.log((same ? 'SAME     ' : 'DIFFERS  ') + 'exact: ' + k); }
  for (const f of fs.readdirSync(was).filter(f => f.endsWith('.wav'))) { const a = fs.readFileSync(path.join(was, f)), b = fs.existsSync(path.join(DIR, f)) ? fs.readFileSync(path.join(DIR, f)) : Buffer.alloc(0); let m = 0, n = 0;
    if (a.length !== b.length) { bad++; m = 'another length'; } else for (let i = 44; i < a.length; i += 3) { const d = Math.abs(a.readIntLE(i, 3) - b.readIntLE(i, 3)); if (d) n++; if (d > m) m = d; }
    console.log(`audio: ${f}: largest difference ${m}${n ? ` in ${n} of ${(a.length - 44) / 3} samples` : ''}`); }
  process.exitCode = bad ? 1 : 0; }
