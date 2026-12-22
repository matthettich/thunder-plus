// What each app ships (audit C3 / F3): tools/ship-check.mjs keeps sw.js, electron/copy-app.js and the native build files in
// step with tools/ship-manifest.json, and the manifest in step with what the pages load.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), os = require('os'), { spawnSync } = require('child_process');
const H = require('./helpers'), CHECK = path.join(H.ROOT, 'tools/ship-check.mjs');
const run = root => spawnSync(process.execPath, [CHECK, '--check', root], { encoding: 'utf8' });
const { entries } = JSON.parse(H.read('tools/ship-manifest.json'));
const CMAKE = 'native/desktop/cmake/copy_web.cmake', GRADLE = 'native/android/app/build.gradle.kts';

// A temp copy of the repo: symlinks, except the files in `edits` (path -> new text). native/ is only what a test puts there.
function withRepo(edits, fn){
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'ship-'));
  const lay = (rel, todo) => {
    for (const n of fs.existsSync(path.join(H.ROOT, rel)) ? fs.readdirSync(path.join(H.ROOT, rel)) : []){
      const r = path.posix.join(rel, n);
      if (r === '.git' || r === 'native' || r === 'electron/app' || todo.includes(r)) continue;
      if (todo.some(t => t.startsWith(r + '/'))) { fs.mkdirSync(path.join(tmp, r)); lay(r, todo); }
      else fs.symlinkSync(path.join(H.ROOT, r), path.join(tmp, r));
    }
  };
  try {
    lay('', Object.keys(edits));
    for (const [f, text] of Object.entries(edits)){ fs.mkdirSync(path.dirname(path.join(tmp, f)), { recursive: true }); fs.writeFileSync(path.join(tmp, f), text); }
    return fn(tmp);
  } finally { fs.rmSync(tmp, { recursive: true, force: true }); }
}
const failsWith = (edits, re) => withRepo(edits, t => { const r = run(t); assert.equal(r.status, 1, r.stdout); assert.match(r.stderr, re); });
const swap = (f, from, to) => { const s = H.read(f); assert.ok(s.includes(from), f + ' has ' + from); return { [f]: s.replace(from, to) }; };

test('ship check: the repo as it is passes', () => { const r = run(H.ROOT); assert.equal(r.status, 0, r.stderr + r.stdout); });

test('ship check: a shell list without the chip engines fails it (audit F3)', () => failsWith(swap('electron/copy-app.js', "'chiplive', ", ''), /copy-app\.js does not copy chiplive/));

test('ship check: a web file dropped from sw.js fails it', () => failsWith(swap('sw.js', "'./chiplive/chip-live-worklet.js?v=", "'./elsewhere.js?v="), /does not precache chiplive\/chip-live-worklet\.js/));

test('ship check: a page loading a file the manifest does not list fails it', () =>
  failsWith({ 'newthing/a.js': '', ...swap('index.html', '<script src="fm-import/', '<script src="newthing/a.js"></script>\n<script src="fm-import/') }, /index\.html loads newthing\/a\.js/));

// Small stand-ins for the two native build files (the real ones are on the native branch).
const nat = entries.filter(e => e.native), dirs = nat.filter(e => fs.statSync(path.join(H.ROOT, e.path)).isDirectory()).map(e => e.path), tops = nat.filter(e => !dirs.includes(e.path)).map(e => e.path);
const cmake = without => 'set(PARTS ' + nat.map(e => e.path).filter(p => p !== without && p !== 'lxr').join(' ') + ')\nif(X)\n  list(APPEND PARTS lxr)\nendif()\n';
const gradle = (without, exclude) => 'val t = tasks.register<Copy>("copyWebAssets") {\n    from(repoRoot) {\n        include(' + tops.filter(p => p !== without).map(p => `"${p}"`).join(', ') +
  ')\n        include(' + dirs.filter(p => p !== without).map(p => `"${p}/**"`).join(', ') + ')   // folders\n        exclude(' + exclude.map(x => `"${x}"`).join(', ') + ')\n    }\n}\n';
const EXC = ['lxr/src/**', 'lxr/README.md', '**/node_modules/**'];

test('ship check: native build files that cover the manifest pass; a missing folder or an excluded licence fails', () => {
  withRepo({ [CMAKE]: cmake(), [GRADLE]: gradle(null, EXC) }, t => { const r = run(t); assert.equal(r.status, 0, r.stderr); assert.doesNotMatch(r.stdout, /skipped/); });
  failsWith({ [CMAKE]: cmake('fm-import'), [GRADLE]: gradle(null, EXC) }, /copy_web\.cmake leaves out fm-import/);
  failsWith({ [CMAKE]: cmake(), [GRADLE]: gradle('fm-import', EXC) }, /build\.gradle\.kts leaves out fm-import/);
  failsWith({ [CMAKE]: cmake(), [GRADLE]: gradle(null, ['**/*.md']) }, /build\.gradle\.kts leaves out .*FluidR3Mono_License\.md/);
});

test('copy-app.js: the shell app gets the chip engines and the native client, and a missing part stops it', () => {
  const src = H.read('electron/copy-app.js');
  withRepo({ 'electron/copy-app.js': src }, t => {
    const r = spawnSync(process.execPath, [path.join(t, 'electron/copy-app.js')], { encoding: 'utf8' }); assert.equal(r.status, 0, r.stderr);
    for (const f of ['thunder-core-client.js', 'chiplive/chip-live-worklet.js', 'nuked-opl3/nuked-opl3.wasm', 'nuked-opn2/nuked-opn2.wasm', 'nuked-opm/nuked-opm.wasm', 'ymfm/ymfm.wasm', 'fm-import/fm-import.js'])
      assert.ok(fs.existsSync(path.join(t, 'electron/app', f)), f);
  });
  withRepo({ 'electron/copy-app.js': src.replace("'ymfm', ", '') }, t => {
    const r = spawnSync(process.execPath, [path.join(t, 'electron/copy-app.js')], { encoding: 'utf8' }); assert.equal(r.status, 1); assert.match(r.stderr, /ymfm\/ymfm\.wasm/);
  });
});
