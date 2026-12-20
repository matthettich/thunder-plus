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
  // a short idle time for the test, then a real gesture and a sound so the engine is running
  await app(page, 'aset.idleFade = 1; 1'); await page.mouse.click(700, 5); await app(page, 'audio(); idleFadeBump(); 1'); await wait(800);
  say(await app(page, "ctx && ctx.state") === 'running', 'engine running');
  say(Math.abs(await gain() - 0.9) < 0.01, 'output at the volume setting: ' + await gain());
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
  const errs = B.errors.filter(e => !/MIDI|AudioContext was not allowed|favicon|Failed to load resource/i.test(e)); say(!errs.length, 'no page errors ' + errs.slice(0, 2).join(' | '));
} catch (e) { say(false, 'threw ' + e.message); }
await B.close(); process.exit(failed ? 1 : 0);
