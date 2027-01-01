// MEASURE OUTPUT DELAY, ITS INPUTS (owner: "Measuring output delay thinks it only has two inputs available"). The Inputs list is
// built from the input rcdOpen will open. The real functions are cut out of index.html and run in a vm with fake devices.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const { extract } = require('./helpers/extract');

const DEVS = [{ inId: 'in:mic', name: 'Microphone', inputs: 2, isDefaultIn: true }, { inId: 'in:r8', name: '500R8', inputs: 28 }];
function rig({ shell = null, helper = false, set = {} } = {}) {
  const c = { RCD: { io: null, stream: null, nch: 0 }, rcdSet: Object.assign({ input: 'web1', nchs: {} }, set), aset: {}, IOAPI: helper ? {} : null,
    IOH: { devices: helper ? DEVS : [] }, iohReady: async () => helper, rcdInputs: async () => [{ deviceId: 'web1', label: '500R8 (323a:0010)' }], natIn: () => shell };
  vm.createContext(c);
  vm.runInContext(extract('index.html', ['mltInputs', 'rcdInOpts', 'devHasIn', 'iohInDev', 'natInDev']), c);
  const list = async () => { const r = await c.mltInputs(); return { r, opts: Array.from(c.rcdInOpts(r.n, r.nat), o => o[0]) }; };
  return { c, list };
}
const ALL = 14 + 28;   // every pair and every channel, as Record a sample's Inputs

test('helper: the device the recorder will open (named by the browser pick), not the default input: all 28 inputs', async () => {
  const { r, opts } = await rig({ helper: true }).list();
  assert.equal(r.name, '500R8'); assert.equal(opts.length, ALL); assert.ok(opts.includes('s27') && opts.includes('p26'));
});
test('native desktop app: the shell’s devices are asked for and all 28 inputs offered', async () => {
  let listed = false;
  const shell = { devState: () => ({ devices: listed ? DEVS : [], wantIn: 'in:r8' }), devList: async () => { listed = true; } };
  const { r, opts } = await rig({ shell }).list();
  assert.equal(r.name, '500R8'); assert.equal(r.nat, true); assert.equal(opts.length, ALL);
});
test('no helper (web, phones, helper gone): the browser input, as before', async () => {
  const a = await rig().list(); assert.deepEqual(a.opts, ['p0']); assert.equal(a.r.nat, false);
  const b = await rig({ set: { nchs: { web1: 4 } } }).list(); assert.equal(b.opts.length, 2 + 4);
});
test('an open input’s own channel count wins', async () => {
  const r = rig({ helper: true }); Object.assign(r.c.RCD, { io: { dev: { name: '500R8' } }, nch: 28 });
  assert.equal((await r.list()).opts.length, ALL);
});
