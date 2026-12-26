// N3: live engines on dry notes, end to end (page.mjs): each engine sounds from its first dry.live on, a level change is heard in the held note, a cut is silent, nothing falls back to the page. Exit 1 on a failure.
import { ev, wait, pk, log, errs, page, done } from './page.mjs';
let bad = 0; const ok = (c, ...m) => { console.log(c ? 'ok  ' : 'FAIL', ...m); if (!c) bad++; };
await page.mouse.click(700, 500); await wait(3000); ok(await ev(`NC().dryLiveOk()`), 'the shell says dryLive');
const E = ['pmonol', 'ppolyl', 'bass', 'acid', 'mach', 'vox', 'pcoill', 'wavesl']; await ev(`${JSON.stringify(E)}.forEach((e, k) => { kit.voices[8 + k].engine = e; changed(8 + k); }); wavesChanged(); 0`); await wait(300);
for (let i = 8; i < 8 + E.length; i++) { await ev(`window.__h = holdNote(${i}, 0); 0`); const p = await pk(900); await ev(`releaseNote(window.__h); 0`); await wait(100); ok(p > 0.02, E[i - 8], 'peak', p); }
await ev(`window.__h = holdNote(10, 0); 0`); await wait(300); const a = await pk(400); await ev(`kit.voices[10].level = -30; changed(10); 0`); await wait(250); const b = await pk(400); ok(b < a * 0.15 && b > 0, 'a level change in the held note', a, b);
await ev(`stopVoice(10); hushPad(10); 0`); await wait(200); ok(await pk(400) < 1e-3, 'cut');
const s = JSON.parse(await ev(`JSON.stringify(NC().dryStats())`)); ok(s.failed === 0 && s.noPad === 0 && s.sent >= E.length, JSON.stringify(s)); ok(log.some(l => l[1] === '<' && /"t":"dry.live"/.test(l[2])), 'answered'); console.log(errs);
process.exitCode = bad ? 1 : 0; await done(bad);
