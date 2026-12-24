// TRACKS MOVED WHILE PLAYING (build 884, owner: "the fx didn't apply for at least a pattern"). The MONO / POLY counts change mid-song: the page's sequencer (the
// worklet core runs the same makeSeq) moves each track's run state with it, by S.tid, so the track plays on from where it was at its new number.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('node:vm'), H = require('./helpers');
const src = H.read('index.html'), core = H.read('core/seq-core.js');
test('the sequencer moves a playing track to its new number at the next step', () => {
  for (const [what, text] of [['index.html', src], ['core/seq-core.js', core]]){
    const m = text.match(/\n  let tid = S\.tid \|\| null;\n  const moveTracks = [\s\S]*?\n(?=  api\.step = \(\) => \{\n    moveTracks\(\);)/); assert.ok(m, what + ': moveTracks runs at the top of step()');
    const S = {}, tr = Array.from({ length: 33 }, (_, i) => ({ was: i })), c = { S, tr, NT: 32 }; vm.createContext(c);
    vm.runInContext(m[0].replace(/^  (let|const) /gm, 'var ') + '\nthis.move = moveTracks;', c);
    c.move(); assert.equal(tr[9].was, 9);
    S.tid = Array.from({ length: 32 }, (_, t) => t === 8 ? 15 : t >= 9 && t <= 15 ? t - 1 : t); c.move();
    assert.equal(tr[9].was, 8, what); assert.equal(tr[8].was, 15); assert.equal(tr[32].was, 32);
    c.move(); assert.equal(tr[9].was, 8, 'once');
    delete S.tid; c.move(); assert.deepEqual(tr.map(T => T.was), Array.from({ length: 33 }, (_, i) => i), 'undone: back');
  }
});
