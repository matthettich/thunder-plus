// LOW POWER DEFAULT SKIN (build 780, owner 6 Dec): turning Low power on picks Low power (mustard); a Low power skin already in use is kept,
// and turning Low power off goes back to the skin from before.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const a = src.indexOf("const LP_SKIN_K = "), b = src.indexOf('function setLowPower(');
const code = src.slice(a, b);
const run = start => {
  const store = {}, ctx = { skin: start, applied: [], localStorage: { getItem: k => store[k] ?? null, setItem: (k, v) => { store[k] = String(v); }, removeItem: k => { delete store[k]; } } };
  ctx.applySkin = s => { ctx.applied.push(s); ctx.skin = s; };
  vm.createContext(ctx); vm.runInContext(code, ctx);
  return ctx;
};
test('Low power ON from an ordinary skin picks lowpowermustard, OFF restores the skin', () => {
  const c = run('idm'); c.lpSkin(true); assert.equal(c.skin, 'lowpowermustard'); assert.match(code, /const LP_DEFAULT = 'lowpowermustard'/);
  c.lpSkin(false); assert.equal(c.skin, 'idm');
});
test('Low power ON keeps a Low power skin already chosen', () => {
  for (const s of ['lowpower', 'lowpowerpink', 'lowpowermustard']) { const c = run(s); c.lpSkin(true); assert.equal(c.skin, s); assert.deepEqual(c.applied, []); }
});
