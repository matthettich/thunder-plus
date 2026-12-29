// The native goldens' pinned web copy against the repository root (audit C7): native/tools/web-ref-check.mjs. Native branch only.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), os = require('os'), { spawnSync } = require('child_process');
const H = require('./helpers'), CHECK = path.join(H.ROOT, 'native/tools/web-ref-check.mjs');
const run = root => spawnSync(process.execPath, [CHECK, root], { encoding: 'utf8' });
const skip = !fs.existsSync(CHECK) && 'no native/ folder in this tree (the check is for the native branch)';

test('web pin: every pinned file equals the root, or its drift is recorded', { skip }, () => { const r = run(H.ROOT); assert.equal(r.status, 0, r.stderr); });

test('web pin: a new web change to a pinned file or excerpt fails, also where drift is already recorded', { skip }, () => {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'webref-'));
  try {
    for (const d of ['native/tests/web-ref', 'core', 'chains']) fs.cpSync(path.join(H.ROOT, d), path.join(tmp, d), { recursive: true });
    fs.copyFileSync(path.join(H.ROOT, 'index.html'), path.join(tmp, 'index.html'));
    const edit = (f, from, to) => { const p = path.join(tmp, f), s = fs.readFileSync(p, 'utf8'); assert.ok(s.includes(from), f + ' has ' + from); fs.writeFileSync(p, s.replace(from, to)); return () => fs.writeFileSync(p, s); };
    const passes = () => { const r = run(tmp); assert.equal(r.status, 0, r.stderr); };
    passes();
    for (const [f, from, to, re] of [
      ['core/seq-core.js', 'SPACE_SIZE_MAX = 0.90', 'SPACE_SIZE_MAX = 0.80', /core\/seq-core\.js (has changed AGAIN|differs from the pin)/],
      ['index.html', 'const OS_RAMPS = ', 'const OS_RAMPS =  ', /stretch-excerpt\.js/],
      ['index.html', 'function busPlan(){', 'function busPlan(){ /* x */', /chains-wiring-excerpt\.js/],
    ]){
      const undo = edit(f, from, to), r = run(tmp);
      assert.equal(r.status, 1, f + ': ' + r.stdout); assert.match(r.stderr, re);
      undo(); passes();
    }
  } finally { fs.rmSync(tmp, { recursive: true, force: true }); }
});
