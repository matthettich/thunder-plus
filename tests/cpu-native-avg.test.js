// NATIVE CPU METER (5 Dec 2026, build 754): the header shows the shell's ~1 s AVERAGE (clock event field loadAvg), the panel shows "average X% · peak Y%" and one plain line;
// an older shell that sends only `load` (the peak hold) still works: its figure is shown as before and the panel has no peak line.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), CLIENT = H.read('thunder-core-client.js');
const HK = (src.match(/\n  cpuIn:\(l, a\) => \{[^\n]*\n/) || [])[0], FN = (src.match(/\nfunction ncCpu\(\)\{[^\n]*\n/) || [])[0], PK = (src.match(/\nfunction ncPeak\(\)\{[^\n]*\n/) || [])[0];
const RK = src.match(/function cpuRank\(m\)\{[\s\S]*?\n\}\n/);
assert.ok(HK && FN && PK && RK, 'could not cut the CPU functions out of index.html; this test needs updating');
function page() {
  let t = 0; const sb = { performance: { now: () => t }, isFinite, Math, tp: { on: true, nc: true }, cpu: { nat: null } }; vm.createContext(sb);
  vm.runInContext('const host = {' + HK.replace(/,\s*$/, '') + '};' + FN + PK + RK[0] + '\nthis.ncCpu = ncCpu; this.ncPeak = ncPeak; this.cpuRank = cpuRank; this.host = host;', sb);
  return { sb, at: x => { t = x; } };
}
const meas = (p) => ({ total: p.sb.ncCpu(), peak: p.sb.ncPeak(), parts: [], native: true, drops: 0, late: 0, worstLate: 0, stalls: 0, playing: true, engine: true, latency: 'balanced', lowPower: false, screen: null, seqPage: null });

test('the client passes loadAvg beside load to host.cpuIn', () => {
  assert.match(CLIENT, /host\.cpuIn\(m\.load, m\.loadAvg\)/);
});
test('the header meter is the AVERAGE; the peak is kept for the panel', () => {
  const p = page(); p.sb.host.cpuIn(1.25, 0.4);
  assert.equal(p.sb.ncCpu(), 0.4, 'average, not the 125% peak');
  assert.equal(p.sb.ncPeak(), 1.25);
  p.at(500); p.sb.host.cpuIn(1.25, 0.5); assert.ok(Math.abs(p.sb.ncCpu() - 0.43) < 1e-9, 'eased 0.3 of the way, on the average');
});
test('an older shell (only load): the header shows that one figure as before, and there is no separate peak', () => {
  const p = page(); p.sb.host.cpuIn(0.7);
  assert.equal(p.sb.ncCpu(), 0.7); assert.equal(p.sb.ncPeak(), null);
  p.sb.host.cpuIn(0.5, undefined); p.sb.host.cpuIn(0.5, NaN); p.sb.host.cpuIn(0.5, 'x'); assert.equal(p.sb.ncPeak(), null, 'a junk average is the old shell');
  const r = JSON.parse(JSON.stringify(p.sb.cpuRank(meas(p))));
  assert.match(r.head, /^Native \(beta\): \d+% of real time\./); assert.doesNotMatch(r.head, /peak/);
});
test('the panel text: "average X% · peak Y%" and the plain line', () => {
  const p = page(); p.sb.host.cpuIn(1.2, 0.45);
  const r = JSON.parse(JSON.stringify(p.sb.cpuRank(meas(p))));
  assert.match(r.head, /^Native \(beta\): average 45% · peak 120% of real time\. Short peaks over 100% are absorbed by the buffer; dropouts come when the average stays near or over 100%\./);
  assert.equal(r.bad, false, 'a peak over 100% with a low average is not "not keeping up"');
  assert.match(r.keep, /^The native engine\u2019s dropout history is not shown here yet/, 'native dropouts are unmeasured, not reported as zero');
  p.sb.host.cpuIn(1.3, 1.1); for (let i = 0; i < 30; i++) p.sb.host.cpuIn(1.3, 1.1);
  const r2 = JSON.parse(JSON.stringify(p.sb.cpuRank(meas(p)))); assert.equal(r2.bad, true, 'a sustained average over 100% is'); assert.match(r2.keep, /over 100%/);
});
test('stale or stopped: nothing', () => {
  const p = page(); p.sb.host.cpuIn(1.2, 0.4); p.at(2000); assert.equal(p.sb.ncCpu(), null); assert.equal(p.sb.ncPeak(), null);
  p.at(0); p.sb.host.cpuIn(1.2, 0.4); p.sb.tp.on = false; assert.equal(p.sb.ncPeak(), null);
});
