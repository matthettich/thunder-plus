// CLOUDS MAKE-UP: the Mutable code puts out its dry signal at -9 dB; the track effect (slotRun) makes it up. The real ThunderFx with the real tfx.wasm, as idle-gate.test.js loads them.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), H = require('./helpers');
const HTML = H.read('index.html');

test('source: the track effect and the pad effect both make Clouds up by 2 * sqrt(2)', () => {
  assert.match(HTML, /if \(s\.t === 1\) for \(let k = 0; k < n; k\+\+\)\{ L\[k\] \*= 2\.828427; R\[k\] \*= 2\.828427; \}/);
  assert.match(HTML, /out\[i\] \*= 2\.828427;\s+\/\/ CLOUDS MAKE-UP/);
});

test('source: the …chains and …waves effect() make Clouds up by the same amount', () => {
  for (const f of ['chains/chains-worklet.js', 'waves/waves-worklet.js']) assert.match(H.read(f), /if \(id === 1\) for \(let i = 0; i < ctx\.block; i\+\+\)\{ L2\[i\] \*= 2\.828427; R2\[i\] \*= 2\.828427; \}/, f);
});
