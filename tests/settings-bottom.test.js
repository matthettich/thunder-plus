// BOTTOM (3 Dec, owner): one Settings choice over INPUT (inMode), KEYS KEYPAD (kpOn) and BOTTOM PANEL (deck.on).
// bottomGet / bottomSet are cut out of index.html and run against stub setters.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const code = (() => { const a = src.indexOf('function bottomGet()'), b = src.indexOf('function projRows(){'); assert.ok(a > 0 && b > a, 'bottom functions found'); return src.slice(a, b); })();
function world(inMode, kpOn, on){
  const ctx = {inMode, kpOn, deck:{on}, calls:[]}; vm.createContext(ctx);
  vm.runInContext(`function setInput(m){ inMode = m; calls.push('input:' + m); } function setKp(v){ kpOn = v; calls.push('kp:' + v); } function setDeck(k, v){ deck[k] = v; calls.push('deck:' + k + ':' + v); }\n` + code, ctx);
  return ctx;
}
const get = (m, k, d) => vm.runInContext('bottomGet()', world(m, k, d));
test('get: pad wins, then keypad, then panel, else nothing', () => {
  for (const k of [false, true]) for (const d of [false, true]) assert.equal(get('pad', k, d), 0);
  assert.equal(get('keys', true, false), 1); assert.equal(get('keys', true, true), 1, 'keys + keypad + panel reads Keypad');
  assert.equal(get('keys', false, true), 2); assert.equal(get('keys', false, false), 3);
});
test('set: every value from every state ends on that value and the three stored keys match the mapping', () => {
  const want = {0:['pad'], 1:['keys', true], 2:['keys', false, true], 3:['keys', false, false]};
  for (const m of ['pad', 'keys']) for (const k of [false, true]) for (const d of [false, true]) for (const v of [0, 1, 2, 3]){
    const w = world(m, k, d); w.v = v; vm.runInContext('bottomSet(v)', w);
    assert.equal(vm.runInContext('bottomGet()', w), v, `${m}/${k}/${d} -> ${v}`);
    const [im, kp, dk] = want[v]; assert.equal(w.inMode, im);
    if (kp !== undefined) assert.equal(w.kpOn, kp); else assert.equal(w.kpOn, k, 'Pad leaves the keypad as it was');
    if (dk !== undefined) assert.equal(w.deck.on, dk); else assert.equal(w.deck.on, d, 'Pad and Keypad leave the panel as it was');
  }
});
test('set only calls the setters whose value changes (no needless redraws)', () => {
  const w = world('keys', true, false); w.v = 1; vm.runInContext('bottomSet(v)', w); assert.deepEqual(w.calls, []);
  const x = world('pad', false, true); x.v = 2; vm.runInContext('bottomSet(v)', x); assert.deepEqual(x.calls, ['input:keys']);
  const y = world('pad', true, true); y.v = 3; vm.runInContext('bottomSet(v)', y); assert.deepEqual(y.calls, ['input:keys', 'kp:false', 'deck:on:false']);
});
test('the row: BOTTOM is a segs row after INPUT, first in Screen → Panels; the old three are skipped; setters toast nothing', () => {
  assert.match(src, /\{l:'BOTTOM', segs:true, get:bottomGet, set:bottomSet, min:0, max:3/);
  assert.ok(src.indexOf("{l:'BOTTOM', segs") > src.indexOf("{l:'INPUT', sec:'Input'"));
  assert.match(src, /\['Panels', \['BOTTOM', 'BOTTOM BAR', 'PERFORM PART',/);
  assert.match(src, /'INPUT', 'KEYS KEYPAD', 'BOTTOM PANEL'\];/);
  for (const f of ['function setInput(', 'function setKp(', 'function setDeck(']) { const a = src.indexOf(f), b = src.indexOf('\n', a); assert.doesNotMatch(src.slice(a, b + 200).split('\n').slice(0, 4).join('\n'), /toast\(/, f); }
  assert.match(src, /'BOTTOM':'Bottom of the screen'/); assert.match(src, /'BOTTOM BAR':'Bottom panel style'/);
});
