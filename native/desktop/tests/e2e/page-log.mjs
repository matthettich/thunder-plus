// N6 step 1: the playback report names every sound the page still plays itself in a native app (build 919), end to end (page.mjs: the real page on the real desktop session). What the native engine plays writes nothing; each fallback writes what and why;
// nothing comes out as 'unlabelled'. Exit 1 on a failure.
import { ev, wait, pk, errs, page, done } from './page.mjs';
let bad = 0; const ok = (c, ...m) => { console.log(c ? 'ok  ' : 'FAIL', ...m); if (!c) bad++; };
const lines = () => ev(`webReport()`), rows = async () => (await lines()).split('\n').filter(l => /^  /.test(l));
await page.mouse.click(700, 500); await wait(3500); ok(/made at [\d.]+ s by the first touch/.test(await lines()), (await lines()).split('\n').pop());
// the native engine plays all of these
await ev(`play(0); playNote(1, 3); { const h = holdNote(8, 0); setTimeout(() => releaseNote(h), 150); } 0`); await wait(500); await ev(`preview(0, 48, -1); 0`); await wait(300); await ev(`audTestTone(); 0`); await wait(600); await ev(`previewVoice(JSON.parse(JSON.stringify(voiceToJSON(kit.voices[0])))); 0`); await wait(900);
await ev(`tStart('song', {row:0}); 0`); await wait(2500); ok(await ev(`tp.on && !!tp.nc`) && await pk(400) > 0.01, 'a native song'); await ev(`tStop(); 0`); await wait(500); ok((await rows()).length === 0, 'native sounds: none in the list', JSON.stringify(await rows()));
// fallbacks, one of each
await ev(`window.__can = NC().can; window.__dc = NC().dryOk; NC().can = () => false; NC().dryOk = () => false; 0`);
await ev(`play(0); playNote(1, 3); 0`); await wait(300); await ev(`preview(0, 48, -1); 0`); await wait(200); await ev(`audTestTone(); 0`); await wait(600); await ev(`tStart('song', {row:0}); 0`); await wait(3000); ok(await ev(`tp.on && !tp.nc`), 'a song on the page'); await ev(`tStop(); NC().can = __can; NC().dryOk = __dc; 0`);
let r = await rows(); console.log(r.join('\n')); for (const w of [/Synth page pad 00/, /Synth page pad 01/, /preview, instrument/, /test tone/, /the song/]) ok(r.some(l => w.test(l)), String(w)); ok(!r.some(l => /unlabelled/.test(l)), 'nothing unlabelled');
// the waves editor's own keys, and the net
await ev(`setView('waves'); 0`); await wait(5000); await ev(`WV.frame.contentWindow.eval("engNote(true, 60, 1)"); 0`); await wait(600); await ev(`WV.frame.contentWindow.eval("engNote(false, 60)"); setView('synth'); 0`); ok((await rows()).some(l => /waves editor key/.test(l)), 'the waves editor');
await wait(400); await ev(`(function someNewThing(){ const s = ctx.createBufferSource(); s.buffer = ctx.createBuffer(1, 480, 48000); s.connect(master); s.start(); })(); 0`); r = await rows(); ok(r.some(l => /unlabelled sound · someNewThing/.test(l)), 'a source nobody named', r.filter(l => /unlab/.test(l)).join());
console.log((await lines()).split('\n').pop()); console.log(errs.slice(0, 5)); await done(bad);
