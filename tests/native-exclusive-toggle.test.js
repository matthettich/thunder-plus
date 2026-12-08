// Settings > Audio: the Exclusive mode switch for the native Windows shell (H7-NOTES "N4": dev.open {exclusive}, dev.list devices[].exclusive,
// audio.exclusive / shared / why). Source pins for the page row + a fake thunderCore for the client's dev.open.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), src = H.read('index.html');
const flush = async () => { for (let i = 0; i < 8; i++) await new Promise(r => setImmediate(r)); };

const WIN = { id: 'w', inId: 'in:w', outId: 'out:w', name: 'Speakers (WASAPI)', backend: 'wasapi', inputs: 2, outputs: 2, rates: [48000], isDefaultIn: true, isDefaultOut: true, exclusive: true };
const MAC = { id: 'm', inId: 'in:m', outId: 'out:m', name: 'Mac Speakers', backend: 'coreaudio', inputs: 1, outputs: 2, rates: [48000], isDefaultIn: false, isDefaultOut: false, exclusive: false };
async function rig(devices, reply, audio) {
  const asked = [], sb = { Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, setTimeout, clearTimeout, setInterval, clearInterval };
  sb.window = sb;
  sb.thunderCore = { host: 'desktop', send() {}, on() {}, off() {},
    ask: m => { asked.push(JSON.parse(JSON.stringify(m)));
      if (m.t === 'hello') return Promise.resolve({ t: 'reply', v: 1, core: 'h6-live', caps: { nativeAudio: true, devices: true }, sr: 48000, outLat: 256, host: 'desktop', audio: audio || { open: true, id: 'out:w', sr: 48000, buf: 512 }, input: { open: false } });
      if (m.t === 'dev.list') return Promise.resolve({ ok: true, devices, out: 'out:w', in: '', audio: audio || { open: true, id: 'out:w', sr: 48000, buf: 512 }, input: { open: false } });
      if (m.t === 'dev.open') return Promise.resolve(reply ? reply(m) : { ok: true, audio: { open: true, id: m.out } });
      return Promise.resolve({}); },
    take: () => Promise.resolve({}) };
  vm.createContext(sb); vm.runInContext(CLIENT, sb);
  const aset = { natSr: 0, natBuf: 0 }, host = { S: () => ({}), songVer: () => 1, aset, toast() {}, tpLog() {}, pbLog() {}, now: () => 1, prerender() {}, build: () => 749, vars: () => ({}), title: () => '', blocked: () => '', prep() {}, begin: (m, o) => o || {}, fallback() {}, stopped() {}, h7Ready() {}, midiCfg: () => null };
  await sb.__thunderClient.attach(host); await flush();
  return { NC: sb.__thunderClient, aset, asked };
}

test('the row exists once, hidden, inside Settings > Sound next to the other native device rows', () => {
  assert.equal((src.match(/id="naExclRow"/g) || []).length, 1);
  assert.match(src, /id="naExclRow"[^>]*hidden>/);
  assert.match(src, /Exclusive mode \(lowest latency; other apps go silent\)/);
  const i = src.indexOf('id="naExclRow"'); assert.ok(i > src.indexOf('id="audBufRow"') && i < src.indexOf('id="naInRow"'));
});
test('the row is built only when the chosen output reports exclusive: true', async () => {
  assert.match(src, /xr\.hidden = !C\.devExcl\(\$\('naOut'\)\.value\)/);
  assert.match(src, /if \(!C\) return;\s*\n\s*const st = C\.devState\(\)/, 'not shown without the native client (browser, Electron)');
  const w = await rig([WIN, MAC]);
  assert.equal(w.NC.devExcl('out:w'), true); assert.equal(w.NC.devExcl(''), true, 'the default output is the Windows device');
  assert.equal(w.NC.devExcl('out:m'), false);
  const m = await rig([MAC]); assert.equal(m.NC.devExcl('out:m'), false); assert.equal(m.NC.devExcl(''), false);
});
test('dev.open carries exclusive true / false for a device that can; never for one that cannot', async () => {
  const w = await rig([WIN, MAC]);
  await w.NC.devOpen({ out: 'out:w', exclusive: true }); await w.NC.devOpen({ out: 'out:w', exclusive: false });
  w.aset.natExcl = true; await w.NC.devOpen({ out: 'out:w' });   // the page's saved copy is the default
  const o = w.asked.filter(m => m.t === 'dev.open'); assert.deepEqual(o.map(m => m.exclusive), [true, false, true]);
  await w.NC.devOpen({ out: 'out:m', exclusive: true }); assert.ok(!('exclusive' in w.asked.filter(m => m.t === 'dev.open').pop()), 'a CoreAudio device is never asked');
  assert.match(src, /cfg = \{out, sr, buf, exclusive: !!aset\.natExcl\}/);
  assert.match(src, /aset\.natExcl = !!\$\('naExcl'\)\.checked/);
  assert.match(src, /\$\('naExcl'\)\.addEventListener\('change', \(\) => natAudApply\(\)\)/);
});
test('the status text: Exclusive when granted, Shared (exclusive refused: why) on fallback', () => {
  const ctx = {}; vm.createContext(ctx);
  const fn = src.match(/const natExclText = a => [^\n]*?(?=;   \/\/)/)[0];
  const f = vm.runInContext('(' + fn.replace('const natExclText = ', '') + ')', ctx);
  assert.equal(f({ exclusive: true }), 'Exclusive');
  assert.equal(f({ exclusive: false, shared: true, why: 'device in use' }), 'Shared (exclusive refused: device in use)');
  assert.match(src, /\(a\.exclusive \|\| a\.shared\)\) t \+= ' · ' \+ natExclText\(a\)/);
});
test('an output that fell back to shared is switched off by a later open', async () => {
  const w = await rig([WIN, MAC], null, { open: true, id: 'out:w', exclusive: false, shared: true, why: 'x' });
  await w.NC.devOpen({ out: 'out:m' }); assert.equal(w.asked.filter(m => m.t === 'dev.open').pop().exclusive, false);
});
test('cache busters follow the client change', () => {
  assert.ok(H.read('sw.js').includes("'./thunder-core-client.js?v=30'")); assert.ok(src.includes("s.src = 'thunder-core-client.js?v=30'"));
});
