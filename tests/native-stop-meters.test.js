// INVESTIGATION (3 Dec, owner: "Mixer meters stay static on Stop" on the Mac native app). draw()'s meter scan runs only while
// `rt && (tp.on || mt - audioWake < 1500)`. A native PLAY never writes audioWake (only pumpRun / corePump / flash / preview do: the
// page's own sequencer), so at STOP, tp.on goes false with audioWake stale and the scan, which holds the decay of every track bar
// and the Mixer's master L / R bars (rt.mlv / rt.mpk), stops at once: they stay painted at the last record's level.
// This test FAILS until STOP (tStop) opens the window (audioWake = now, or a tail flag) so the decay runs after a native run.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const src = H.read('index.html');

test('native STOP: the meter scan stays open long enough for the bars to fall (audioWake is not written by a native PLAY)', () => {
  const gate = (src.match(/if \(rt && \(tp\.on \|\| mt - audioWake < 1500\)[^\n]*\{/) || [])[0];
  assert.ok(gate, 'the draw() meter gate is in index.html');
  // 1. nothing in a native PLAY writes audioWake: its writers are the page sequencer's tick, the core's rows, flash() and preview()
  const writers = [...src.matchAll(/audioWake = performance\.now\(\)/g)].length;
  assert.equal(writers, 4, 'the known writers (flash, pumpRun, coreMsg rows, preview); a new one is fine, update this count');
  // 2. at STOP the scan must still run for a while: tStop (or the gate) has to give it a window that a native run did not leave
  const stop = src.slice(src.indexOf('function tStop(quiet){'), src.indexOf('function tStop(quiet){') + 6000);
  const tail = /audioWake\s*=/.test(stop.slice(0, stop.indexOf('\nfunction ', 10) > 0 ? stop.indexOf('\nfunction ', 10) : stop.length)) || !/tp\.on \|\| mt - audioWake < 1500\)/.test(gate);
  assert.ok(tail, 'after a native STOP (tp.on false, audioWake stale) the meter scan is closed: the track bars and the Mixer master bars freeze at their last level');
});
