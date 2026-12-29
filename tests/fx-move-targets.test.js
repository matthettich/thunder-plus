// TARGETS FOLLOW A MOVED EFFECT (audit U3; owner, 28 Dec). LFOs, macros, scenes, LK locks and PERFORM parts name an effect by its
// slot, so dragging it elsewhere left them on whatever slid into the old slot. The real fxMove on the app's own declarations.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const X = require('./helpers/extract');
const eq = (a, b, m) => assert.equal(JSON.stringify(a), JSON.stringify(b), m);

function app(t){
  const saved = [], g = { console, FXSLOTS:8, MT:32, TFX:{}, fxMem:new Map(), cFxT:-1, cFxS:0, dkFbSig:'', perfLive:{sent:new Map([['fx:0:0:0', 1]]), pno:new Map()},
    stemMoved(){}, draw(){}, toast(){}, tfxDef:() => ({n:'fx'}) };
  const id = s => 'fx:' + t + ':' + s + ':1', other = 'fx:' + (t === 3 ? 4 : 3) + ':0:1';
  const A = Array.from({length:8}, (_, k) => k < 4 ? {type:'f' + k} : null);
  g.S = { tfx:Array.from({length:32}, () => new Array(8).fill(null)), mfx:new Array(8).fill(null),
    perf:{ sc:[{n:'', v:{[id(0)]:10, [id(1)]:11, [other]:99, 'vol:3':5}}], mac:[{tg:[{id:id(0)}, {id:id(2)}, {id:other}]}],
      lk:{5:[id(1), null, 'vol:5', id(3)]}, lfo:{[t]:[{id:id(0)}, {id:'fx:' + t + ':2:0:1'}], 7:[{id:id(1)}]} },
    parts:[null, {fx:{[t + ':0']:{type:'f0'}, [t + ':1']:{type:'f1'}, '9:0':{type:'x'}}}] };
  if (t === 32) g.S.mfx = A; else g.S.tfx[t] = A;
  g.fxChanged = () => saved.push(JSON.parse(JSON.stringify(g.S)));
  const P = X.run('index.html', ['perfSlotsMoved', 'fxMove'].filter(n => { try { X.extract('index.html', [n]); return true; } catch(e){ return false; } }), g);
  return {P, id, other, saved, types:() => A.map(f => f ? f.type : '-').join()};
}

for (const t of [2, 32]){
  test((t === 32 ? 'the master' : 'a track') + ': every target follows its own effect, the ones shifted over too', () => {
    const {P, id, other, saved, types} = app(t), pf = P.S.perf;
    P.fxMove(t, 0, 2);
    assert.equal(types(), 'f1,f2,f0,f3,-,-,-,-');
    eq(pf.sc[0].v, {[id(2)]:10, [id(0)]:11, [other]:99, 'vol:3':5});
    eq(pf.mac[0].tg.map(g => g.id), [id(2), id(1), other]);
    eq(pf.lk[5], [id(0), null, 'vol:5', id(3)]);
    eq(pf.lfo[t].map(L => L.id), [id(2), 'fx:' + t + ':1:0:1']);
    assert.equal(pf.lfo[7][0].id, id(0));
    eq(Object.keys(P.S.parts[1].fx).sort(), [t + ':2', t + ':0', '9:0'].sort());
    assert.equal(P.S.parts[1].fx[t + ':2'].type, 'f0'); assert.equal(P.S.parts[1].fx[t + ':0'].type, 'f1');
    assert.equal(P.perfLive.sent.size, 0);
    assert.equal(saved.length, 1, 'one save, so one undo step');
    eq(saved[0].perf, pf, 'the targets are already re-pointed in it');
  });
}
test('neighbours swapping places swap their targets; moving back restores them', () => {
  const {P, id} = app(2), pf = P.S.perf, was = JSON.stringify(pf.mac);
  P.fxMove(2, 1, 0);
  eq(pf.lfo[2][0].id, id(1)); assert.equal(pf.lfo[7][0].id, id(0));
  P.fxMove(2, 0, 1); assert.equal(JSON.stringify(pf.mac), was);
});
