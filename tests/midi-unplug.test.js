// AN INPUT THAT GOES AWAY LETS ITS KEYS GO (audit U2): unplugging a controller, closing its port or switching the MIDI engine with a
// key or the sustain pedal down left the note sounding, as its note-off could no longer arrive. The real input functions, in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const X = require('./helpers/extract');
const code = X.extract('index.html', ['onMidi', 'midiHeld', 'kb', 'kbActive', 'kbOff', 'kbCC', 'susUp', 'hookInputs', 'midiAccessDrop']
  .concat(['midiKeyUp', 'midiInGone', 'midiFrom'].filter(n => { try { X.extract('index.html', [n]); return true; } catch(e){ return false; } })));

function rig(keys){
  const off = [], port = id => ({id, name:id, state:'connected', connection:'open', onmidimessage:null});
  const c = { midi:{inId:'', inCh:-1, learn:false, keys, cc:{}, notes:[], vel:true, access:null}, view:'tracker', lxp:{mode:0}, console,
    idleFadeWake(){}, clkFrom:() => false, ccMove:() => false, tpLog(){}, performance:{now:() => 0}, ctx:{}, audio(){}, msend(){}, mx:{used:new Set(), ccv:new Map()},
    kbOn(n){ c.kbHeld.set(n, {n}); }, recOff(){}, previewOff:h => off.push(h.n), releaseNote:h => off.push(h.n), kbGear:() => null,
    nslots:() => 16, isSyn:() => true, cur:8, holdNote:(i, semis) => ({n:semis + 60}), play(){},
    moPorts(){}, miPorts(){}, pgKeep(){}, midiStatus(){}, ncMidiClose(){}, nmClose(){} };
  vm.createContext(c); vm.runInContext(code + '\n;this.kb = kb; this.hookInputs = hookInputs; this.midiAccessDrop = midiAccessDrop;', c);
  c.kbHeld = c.kb.held;
  const a = port('a'), b = port('b'), inputs = new Map([['a', a], ['b', b]]);
  c.midi.access = {inputs}; c.hookInputs();
  const send = (p, ...data) => p.onmidimessage({data, timeStamp:1});
  return {c, a, b, inputs, off, send};
}
const sorted = a => [...a].sort((x, y) => x - y);

for (const [name, keys] of [['the pads', 0], ['Keys play', 1]]){
  test(name + ': unplugging an input lets go of the keys it holds, and no other', () => {
    const r = rig(keys);
    r.send(r.a, 0x90, 60, 100); r.send(r.b, 0x90, 64, 100);
    r.inputs.delete('a'); r.c.hookInputs({port:Object.assign(r.a, {state:'disconnected'})});
    assert.deepEqual(r.off, [60]);
    r.send(r.b, 0x80, 64, 0); assert.deepEqual(sorted(r.off), [60, 64], 'the other input still works');
  });
  test(name + ': a port that closes, or stays listed as disconnected, counts as gone', () => {
    for (const change of [{connection:'closed'}, {state:'disconnected'}]){
      const r = rig(keys);
      r.send(r.a, 0x90, 60, 100);
      r.c.hookInputs({port:Object.assign(r.a, change)});
      assert.deepEqual(r.off, [60], JSON.stringify(change));
    }
  });
  test(name + ': switching the MIDI engine lets every MIDI key go', () => {
    const r = rig(keys);
    r.send(r.a, 0x90, 60, 100); r.send(r.b, 0x90, 64, 100);
    r.c.midiAccessDrop();
    assert.deepEqual(sorted(r.off), [60, 64]);
  });
}
test('the sustain pedal of an input that went away is lifted, and what it held ends', () => {
  const r = rig(1);
  r.send(r.a, 0xB0, 64, 127); r.send(r.a, 0x90, 60, 100); r.send(r.a, 0x80, 60, 0);
  assert.deepEqual(r.off, [], 'held by the pedal');
  r.inputs.delete('a'); r.c.hookInputs();
  assert.deepEqual(r.off, [60]); assert.equal(r.c.kb.sus, false);
});
test('a port change that takes no input away releases nothing', () => {
  const r = rig(1);
  r.send(r.a, 0xB0, 64, 127); r.send(r.a, 0x90, 60, 100);
  r.c.hookInputs({port:{connection:'open'}});
  assert.deepEqual(r.off, []); assert.equal(r.c.kb.sus, true);
});
