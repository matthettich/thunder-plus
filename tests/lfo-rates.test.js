// MOD LFO synced rates (build 782): the first nine rates keep their meaning (songs store the index), the appended triplets /
// dotted / odd bar counts have the right period at a given BPM and LPB, the picker order is shortest first, and the core
// (core/seq-core.js, generated) and the page agree.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), core = H.read('core/seq-core.js');
function cut(re, what){ const m = src.match(re); assert.ok(m, 'index.html: could not find ' + what); return m[0]; }
const rates = cut(/^var PERF_SCENES = [^\n]*PLFO_RATES = [^\n]*\n/m, 'PLFO_RATES line');
const names = cut(/var PLFO_RATE_NAMES = [^\n]*\nvar PLFO_RATE_ORDER = [^\n]*\n/, 'PLFO_RATE_NAMES / ORDER');
const lfoBpc = cut(/function lfoBpc\(L, lpb\)\{[^\n]*\n/, 'lfoBpc');
const byName = cut(/function modRateByName\(t\)\{[\s\S]*?\n\s*for \(let i[^\n]*\n/, 'modRateByName');
const c = vm.createContext({});
vm.runInContext(rates + names + lfoBpc + byName, c);
const idx = n => c.PLFO_RATE_NAMES.indexOf(n), bpc = n => c.lfoBpc({ rt: idx(n) }, 8);

test('LFO rates: the original nine keep their index and meaning', () => {
  assert.deepEqual(Array.from(c.PLFO_RATES.slice(0, 9)), [1/8, 1/4, 1/2, 1, 2, 4, 8, 16, 32]);
  assert.deepEqual(Array.from(c.PLFO_RATE_NAMES.slice(0, 9)), ['1/32', '1/16', '1/8', '1/4', '1/2', '1 bar', '2 bars', '4 bars', '8 bars']);
  assert.equal(c.PLFO_RATES.length, c.PLFO_RATE_NAMES.length);
  assert.equal(c.lfoBpc({ rt: 3 }, 8), 1, 'the default rt 3 is still 1/4 = one beat');
});

test('LFO rates: new rates have the right period', () => {
  const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-12, a + ' vs ' + b);
  near(bpc('1/8T'), 1/3); near(bpc('1/4T'), 2/3); near(bpc('1/16T'), 1/6); near(bpc('1/32T'), 1/12); near(bpc('1/2T'), 4/3); near(bpc('1barT'), 8/3);
  near(bpc('1/8D'), 3/4); near(bpc('1/4D'), 3/2); near(bpc('1/2D'), 3); near(bpc('1barD'), 6); near(bpc('1/16D'), 3/8); near(bpc('1/32D'), 3/16);
  for (const [n, bars] of [['1 bar', 1], ['2 bars', 2], ['3 bars', 3], ['4 bars', 4], ['5 bars', 5], ['6 bars', 6], ['7 bars', 7], ['8 bars', 8], ['12bars', 12], ['16bars', 16], ['24bars', 24], ['32bars', 32]]) near(bpc(n), bars * 4);
  // seconds a cycle at 120 BPM: 32 bars = 128 beats = 64 s; 3 bars = 6 s; 1/8T = 1/6 s. SYNC ignores the LPB.
  const sec = (n, bpm) => bpc(n) * 60 / bpm;
  near(sec('32bars', 120), 64); near(sec('3 bars', 120), 6); near(sec('1/8T', 120), 1/6); near(sec('5 bars', 90), 40/3);
  assert.equal(c.lfoBpc({ rt: idx('3 bars') }, 2), c.lfoBpc({ rt: idx('3 bars') }, 16));
});

test('LFO rates: the picker order is shortest first and covers every rate once', () => {
  const o = Array.from(c.PLFO_RATE_ORDER);
  assert.equal(o.length, c.PLFO_RATES.length); assert.equal(new Set(o).size, o.length);
  for (let i = 1; i < o.length; i++) assert.ok(c.PLFO_RATES[o[i]] > c.PLFO_RATES[o[i - 1]], 'strictly increasing at ' + i);
  assert.equal(c.PLFO_RATE_NAMES[o[0]], '1/32T'); assert.equal(c.PLFO_RATE_NAMES[o[o.length - 1]], '32bars');
  for (const n of c.PLFO_RATE_NAMES) assert.ok(n.length <= 6, n + ' fits the 6-wide RATE cell');
});

test('LFO rates: typed names', () => {
  assert.equal(c.modRateByName('3 bars'), idx('3 bars')); assert.equal(c.modRateByName('12 BARS'), idx('12bars'));
  assert.equal(c.modRateByName('1/8t'), idx('1/8T')); assert.equal(c.modRateByName('1 bar d'), idx('1barD'));
  assert.equal(c.modRateByName('1 bar'), 5); assert.equal(c.modRateByName('16'), -1, 'a bare number is lines'); assert.equal(c.modRateByName('x'), -1);
});

test('LFO rates: the generated core has the same table', () => {
  const m = core.match(/var PLFO_RATES = (\[[^\]]*\]);/); assert.ok(m, 'PLFO_RATES in core/seq-core.js');
  assert.deepEqual(Array.from(vm.runInNewContext(m[1])), Array.from(c.PLFO_RATES));
});
