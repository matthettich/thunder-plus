// FADE OUT WHEN IDLE (19 Dec): Settings → Sound → "Fade out when idle" Off / 30 s / 1 min / 5 min (default 1 min); after that long with the song stopped and no input,
// the output fades to silence over 2 s and the engine sleeps; any input brings the output back at once. The idle time is shortened here through aset.idleFade.
//   PLAYWRIGHT=/opt/npm-tools/node_modules/playwright/index.mjs node tests/sweep/idle-fade.mjs
import { boot, app } from './ui-lib.mjs';
const B = await boot({ width: 1440, height: 900 }), { page } = B;
let failed = false; const say = (ok, m) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${m}`); if (!ok) failed = true; };
const wait = ms => page.waitForTimeout(ms);
const gain = () => app(page, 'master ? +master.gain.value.toFixed(4) : -1');
try {
  say(await app(page, 'aset.idleFade') === 60, 'default: 1 min');
  await app(page, "setView('settings')").catch(() => {}); 
  const row = await page.evaluate(() => { const r = document.getElementById('idleFadeRow'); return r ? [...r.querySelectorAll('button')].map(b => b.textContent) : null; });
  say(JSON.stringify(row) === JSON.stringify(['Off', '30 s', '1 min', '5 min']), 'the Sound page has the row: ' + JSON.stringify(row));
  await page.evaluate(() => { for (const b of document.querySelectorAll('#segIdleFade button')) if (b.textContent === '30 s') b.click(); });
  say(await app(page, 'aset.idleFade') === 30 && JSON.parse(await app(page, 'localStorage.getItem(AUK)')).idleFade === 30, 'picking 30 s is saved with the audio settings');
  // a real gesture and a sound so the engine is running; the level is read with the 30 s still set (a slow first audio() used up a short time), then the short idle time
  await page.mouse.click(700, 5); await app(page, 'audio(); idleFadeBump(); 1'); await wait(800);
  say(await app(page, "ctx && ctx.state") === 'running', 'engine running');
  say(Math.abs(await gain() - 0.9) < 0.01, 'output at the volume setting: ' + await gain());
  await app(page, 'aset.idleFade = 1; idleFadeWake(); idleFadeBump(); 1');
  await wait(1400);   // idle: 1 s + the check
  await wait(2600);
  say(await gain() === 0, 'faded to silence after the idle time: ' + await gain());
  say(await app(page, 'idleFaded') === true, 'marked faded');
  await wait(600);
  say(await app(page, "ctx.state") === 'suspended', 'engine asleep after the fade: ' + await app(page, 'ctx.state'));
  // input restores the output before the sound: a keydown, then audio()
  await page.keyboard.press('Shift'); await wait(50);
  say(Math.abs(await gain() - 0.9) < 0.01 && await app(page, 'idleFaded') === false, 'a key brings the output back at once: ' + await gain());
  await app(page, 'audio(); 1'); await wait(600);
  say(await app(page, 'ctx.state') === 'running', 'and audio() resumes the engine');
  // never while playing
  await app(page, 'tp.on = true; 1'); await wait(3500);
  say(await gain() > 0.8 && await app(page, 'idleFaded') === false, 'never while the song plays: ' + await gain());
  await app(page, 'tp.on = false; 1');
  // Off: never
  await app(page, 'aset.idleFade = 0; idleFadeBump(); 1'); await wait(3500);
  say(await gain() > 0.8, 'Off: never fades');
  // the page's own players hold it off (a take, the sample browser, a preset preview), and it fades once they have ended
  const fresh = async () => { await app(page, 'aset.idleFade = 1; audio(); idleFadeWake(); idleFadeBump(); 1'); await wait(300); };
  const tone = 'Float32Array.from({length:48000 * 5}, (_, i) => 0.05 * Math.sin(i / 20))';
  const players = [
    ['a take playing back', `RCD.take = {data:${tone}, sr:48000}; RCD.sel = null; RCD.cursor = 0; rcdPlay(); 1`, '!!rcdPrev'],
    ['a sample browser audition', `smbRows = () => [{name:'t'}]; smbOpen = async () => ({buf:stBuf(ctx, ${tone}, null, 48000)}); SMB.sel = 0; SMB.ui = {}; smbAudition(0); 1`, '!!SMB.prev'],
    ['a preset preview', `renderAsync = async (v, sr) => ({data:Float32Array.from({length:(sr || 48000) * 5}, (_, i) => 0.05 * Math.sin(i / 20)), data2:null}); previewVoice(kit.voices[0]); 1`, '!!pbPreview']];
  for (const [name, start, on] of players){
    await fresh(); await app(page, start); await wait(3500);
    say(await app(page, on) === true && await gain() > 0.8 && await app(page, 'idleFaded') === false, `never during ${name}: ${await gain()}`);
    await wait(6000);
    say(await app(page, on) === false && await gain() === 0, `and it fades after ${name} ends: ${await gain()}`);
  }
  await app(page, 'SMB.ui = null; RCD.take = null; 1');
  // clicks and keys inside the editor frames are input, and so is an edit they hand over
  for (const [view, V] of [['chains', 'CH'], ['waves', 'WV']]){
    await fresh(); await app(page, `setView('${view}'); 1`);
    for (let i = 0; i < 100 && !await app(page, `!!(${V}.frame && ${V}.frame.contentDocument && ${V}.frame.contentDocument.readyState === 'complete')`); i++) await wait(200);
    await wait(1500); await fresh();
    for (let i = 0; i < 16; i++){ await app(page, `${V}.frame.contentDocument.body.dispatchEvent(new PointerEvent('pointerdown', {bubbles:true})); 1`); await wait(300); }
    say(await gain() > 0.8 && await app(page, 'idleFaded') === false, `…${view}: clicks in the frame hold it off: ${await gain()}`);
    await wait(4000);
    say(await gain() === 0, `…${view}: left alone, it fades: ${await gain()}`);
    await app(page, `${V}.frame.contentDocument.body.dispatchEvent(new KeyboardEvent('keydown', {key:'Shift', bubbles:true})); 1`); await wait(50);
    say(Math.abs(await gain() - 0.9) < 0.01, `…${view}: a key in the frame brings the output back: ${await gain()}`);
  }
  await app(page, "setView('chains'); 1"); await wait(500); await fresh();
  for (let i = 0; i < 16; i++){ await app(page, "thunderChains.param('none', 'x', 0); 1"); await wait(300); }
  say(await gain() > 0.8 && await app(page, 'idleFaded') === false, 'edits handed over by …chains hold it off: ' + await gain());
  const errs = B.errors.filter(e => !/MIDI|AudioContext was not allowed|favicon|Failed to load resource/i.test(e)); say(!errs.length, 'no page errors ' + errs.slice(0, 2).join(' | '));
} catch (e) { say(false, 'threw ' + e.message); }
await B.close(); process.exit(failed ? 1 : 0);
