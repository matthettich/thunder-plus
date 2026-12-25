// Build 906: the Piano's hammer thump against its strings, and Partials' release from the level at note off.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const html = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
const { PianoCore, PartialsCore, KeysUtil } = new Function('const stereoTrim = L => L; const songBpm = () => 120;' + html.slice(html.indexOf('class BassCore {'), html.indexOf('const XENG = {')) + '; return {PianoCore, PartialsCore, KeysUtil};')();
// (the renders before finish: no peak-normalising, no drive)
const raw = f => { const own = KeysUtil.finish; KeysUtil.finish = o => o; try { return f(); } finally { KeysUtil.finish = own; } };
// thump alone (the render less the render without it) against the strings alone: RMS of the first 20 ms
const knock = (o, sr) => raw(() => { const s = PianoCore.render({ ...o, thump: 0 }, sr, 0.05), x = PianoCore.render(o, sr, 0.05); let a = 0, b = 0;
  for (let i = 0; i < Math.round(sr * 0.02); i++){ a += (x[i] - s[i]) ** 2; b += s[i] ** 2; } return Math.sqrt(a / b); });

test('Piano: the knock is 0.5 to 1 of the strings at the default in every octave, 2 to 3 at full thump, at any sample rate', () => {
  for (const sr of [44100, 48000, 96000]) for (const oct of [0, 1, 2, 3, 4, 5]){
    const d = knock({ oct }, sr), full = knock({ oct, thump: 1 }, sr);
    assert.ok(d > 0.5 && d < 1, `default, oct ${oct}, ${sr}: ${d}`);
    assert.ok(full > 2 && full < 3, `thump 1, oct ${oct}, ${sr}: ${full}`);
  }
});

test('Partials: no jump at note off; the release starts from the level the note had', () => {
  const sr = 48000, h = 2;
  for (const sus of [0, 0.3, 1]){
    const a = raw(() => PartialsCore.render({ sus, decay: 0.5 }, sr, h)), rms = from => { let t = 0; for (let i = from; i < from + 960; i++) t += a[i] * a[i]; return Math.sqrt(t / 960); };
    const q = rms(h * sr + 64) / rms(h * sr - 1024);
    assert.ok(q < 1.2, `sustain ${sus}: ${q} times as loud just after note off`);
  }
});
