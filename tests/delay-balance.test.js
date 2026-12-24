// Pitch delay: a centred input comes out the same on both sides (the right side used to read 0.7 ms later, between samples: 2.4 dB down on noise, and the echo leaned left).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), H = require('./helpers');
const HTML = H.read('index.html');
const cut = (a, b) => { const i = HTML.indexOf(a); return HTML.slice(i, HTML.indexOf(b, i)); };
const PitchFxCore = new Function(cut('function rvMix', 'const wetPct') + cut('class PitchFxCore', '/* ===ENGINE END') + ';return PitchFxCore;')();

test('pitch delay: left and right are identical for the same input on both, every mode', () => {
  for (let mode = 0; mode < 5; mode++){
    const n = 48000, L = Float32Array.from({length:n}, (_, i) => i < 4800 ? Math.sin(i * i * 0.001) * 0.3 : 0), R = L.slice(), d = new PitchFxCore(48000);
    const p = Object.assign(PitchFxCore.defaults(), {mode, time:200, mix:1});
    for (let o = 0; o < n; o += 128){ const m = Math.min(128, n - o); d.process(L.subarray(o, o + m), R.subarray(o, o + m), m, p); }
    assert.deepEqual(L, R, 'mode ' + mode);
  }
});
