// A TAIL STILL RINGING AT THE LIMIT (audit A2). A render gives effect tails 8 s; one still sounding there stopped dead, as the end fade
// was skipped exactly then. The real renderPipe, with a stand-in for the audio pass.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const X = require('./helpers/extract');
const sr = 1000;

async function render(level){   // level(i, N): the sample the stand-in pass puts at i
  const c = vm.createContext({ ex:{sr, norm:false}, kit:{voices:[{}]}, S:{tfx:[[]], mfx:[], limiter:false}, MT:32,
    walkSong:() => ({seq:{alive:() => true, time:1}, t0:0, run(f){ f({evs:[]}); }}),
    hasTailAny:() => true, chainsFeed:() => false, renderGetB:() => null, isSyn:() => false,
    pass:async (evs, keep, N) => [0, 1].map(() => Float32Array.from({length:N}, (_, i) => level(i, N))) });
  vm.runInContext(X.extract('index.html', 'renderPipe'), c);
  return c.renderPipe({S:c.S, row:0, plan:async () => [0]});
}

test('still ringing at the limit: the length keeps the 8 s, and the last second fades to silence, the stems too', async () => {
  const R = await render(() => 0.5), x = R.chs[0];
  assert.equal(x.length, R.N); assert.ok(R.N >= 9 * sr, 'the song and 8 s of tail');
  assert.equal(x[x.length - 1], 0, 'ends in silence, not mid-tail');
  assert.equal(x[x.length - sr - 1], 0.5, 'untouched before the fade');
  assert.ok(Math.abs(x[x.length - sr / 2] - 0.25) < 0.01, 'a fade, not a step');
  const stem = R.cut([new Float32Array(R.N).fill(0.2)])[0]; assert.equal(stem[stem.length - 1], 0);
});
test('a tail that dies inside the limit is trimmed with the short fade, as before', async () => {
  const R = await render(i => i < 3 * sr ? 0.5 : 0), x = R.chs[0];
  assert.equal(x.length, 3 * sr - 1 + 50); assert.equal(x[x.length - 1], 0); assert.equal(x[x.length - 100], 0.5);
});
