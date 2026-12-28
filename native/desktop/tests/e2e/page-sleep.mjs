// N6 step 2: the page's own audio engine sleeps in a native app (aset.pgSleep), end to end (page.mjs: the real page on the real desktop session). It is made suspended, native sound never wakes it, each fallback does and is heard, and it goes back to
// sleep; with the switch off nothing is different. Prints what a fallback costs from asleep and from running. Exit 1 on a failure.
import { ev, wait, pk, errs, page, done } from './page.mjs';
let bad = 0; const ok = (c, ...m) => { console.log(c ? 'ok  ' : 'FAIL', ...m); if (!c) bad++; }, st = () => ev(`ctx ? ctx.state : 'none'`);
const until = async (s, ms) => { const t = Date.now(); while (Date.now() - t < ms) { if (await ev(s)) return Date.now() - t; await wait(50); } return -1; };
// the page's own output, watched on its master analysers from inside the page: ms from `code` to the first sample over -60 dB
const heard = (code, ms = 6000) => page.evaluate(([c, m]) => new Promise(res => { const E = window.__seqTest.ev, t0 = performance.now(), b = new Float32Array(1024); E(c + '; 0');
  const k = () => { const A = E('rt && rt.man'); if (A) for (const a of A) { a.getFloatTimeDomainData(b); if (b.some(x => Math.abs(x) > 1e-3)) return res(Math.round(performance.now() - t0)); } if (performance.now() - t0 > m) return res(-1); setTimeout(k, 4); }; k(); }), [code, ms]);
await ev(`aset.pgSleep = true; asetSave(); 0`); await page.reload(); await page.waitForFunction(() => window.__seqTest, null, { timeout: 40000 }); await wait(4000);
ok(await ev(`pgRest()`), 'the switch is on and the native engine is there'); ok(await st() === 'none', 'before the first touch: no context');
await page.evaluate(() => { const e = document.querySelector('.tourX, #tourSkip'); if (e) e.click(); }); await page.mouse.click(700, 500); await wait(3500);
ok(await st() === 'suspended' && await ev(`!!rt && bgSus`), 'the first touch: made, suspended', await st());
await ev(`window.__starts = 0; { const s = ctx.resume.bind(ctx); ctx.resume = () => { __starts++; return s(); }; } 0`);
await ev(`play(0); 0`); ok(await pk(700) > 0.01, 'a pad is heard from the native engine'); await ev(`playNote(0, 5); const h = holdNote(8, 0); setTimeout(() => releaseNote(h), 200); 0`); await wait(600); await ev(`audTestTone(); 0`); await wait(400);
ok(await st() === 'suspended' && await ev(`__starts`) === 0, 'and never woke the page\'s'); ok(await until(`hits.every(h => !h || !h.length) && !sndPH.length`, 9000) >= 0, 'the drawn hits run out while it sleeps');
await ev(`tStart('song', {row:0}); 0`); await wait(4000); await ev(`document.dispatchEvent(new Event('visibilitychange')); audioInterrupted(); 0`); await wait(3500);
ok(await ev(`tp.on && !!tp.nc`) && await pk(500) > 0.01, 'a native song plays on (no "interrupted" STOP)'); ok(await st() === 'suspended', 'with the page\'s engine asleep'); await ev(`tStop(); 0`); await wait(800);
// fallbacks
await ev(`window.__can = NC().can; window.__dc = NC().dryOk; window.__no = () => { NC().can = () => false; NC().dryOk = () => false; }; window.__yes = () => { NC().can = __can; NC().dryOk = __dc; }; 0`);
const cost = {}; await ev(`__no(); 0`); cost.pad = await heard(`play(0)`); ok(cost.pad >= 0, 'a pad the page plays is heard', cost.pad, 'ms'); ok(await st() === 'running', 'it woke'); await ev(`__yes(); 0`);
let t = await until(`ctx.state === 'suspended'`, 30000); ok(t >= 0, 'asleep again after', t, 'ms');
await ev(`__no(); 0`); cost.song = await heard(`tStart('song', {row:0})`); ok(cost.song >= 0 && await ev(`tp.on && !tp.nc`), 'a song that falls back, from asleep', cost.song, 'ms'); await wait(6000); ok(await ev(`tp.on`) && await st() === 'running', 'and plays on'); await ev(`tStop(); 0`); await wait(300);
cost.songAwake = await heard(`tStart('song', {row:0})`); await ev(`tStop(); __yes(); 0`); ok(true, 'the same from running', cost.songAwake, 'ms'); t = await until(`ctx.state === 'suspended'`, 40000); ok(t >= 0, 'asleep again after STOP', t, 'ms');
// a live engine starts no source: only preview()'s own wake can wake it. With SLICES and no track, then while Low power is on: its sound must run to its end
await ev(`kit.voices[8].engine = 'bass'; changed(8); window.__pad0 = S.insts[0].pad; S.insts[0].slc = 4; S.insts[0].pad = 8; 0`); await wait(1500); ok(await ev(`isLivePad(8) && ctx.state === 'suspended'`), 'a live pad, the page asleep');
cost.live = await heard(`window.__ph = preview(0, 48, -1, true, null, true)`); ok(cost.live >= 0, 'a held live pad with SLICES, on the page', cost.live, 'ms'); await ev(`previewOff(__ph); S.insts[0].slc = 0; S.insts[0].pad = __pad0; 0`);
await until(`ctx.state === 'suspended'`, 40000); await ev(`setLowPower(true); __no(); smbOpen = async () => ({buf:stBuf(ctx, Float32Array.from({length:48000 * 14}, (_, i) => 0.3 * Math.sin(i / 20)), null, 48000)}); window.__rows = smbRows; smbRows = () => [{name:'a'}]; SMB.ui = SMB.ui || {}; SMB.sel = 0; smbAudition(0); 0`);
await wait(12500); ok(await st() === 'running' && await ev(`!!SMB.prev`), 'Low power: a 14 s sample still plays after 12 s'); await ev(`setLowPower(false); __yes(); 0`); t = await until(`ctx.state === 'suspended'`, 40000); ok(t >= 0, 'then asleep', t, 'ms');
await ev(`preview(0, 48, -1); 0`); ok(await pk(500) > 0.005, 'a plain preview stays native'); t = await until(`ctx.state === 'suspended'`, 40000); ok(t >= 0, 'asleep');
// off again: as before
await ev(`aset.pgSleep = false; asetSave(); audio(); 0`); await wait(500); ok(await st() === 'running' && !(await ev(`pgRest()`)), 'the switch off: always on'); cost.padAwake = await heard(`__no(); play(0); __yes()`); console.log('ms to the first sound on the page\'s engine:', JSON.stringify(cost));
console.log((await ev(`PB.log.filter(l => /page audio|engine (running|susp|asleep)/.test(l)).join('\\n')`))); console.log(errs.slice(0, 5)); await done(bad);
