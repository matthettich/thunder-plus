// The native branch never edits the shared web files (audit C2): tools/shared-files-check.mjs.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), os = require('os'), { spawnSync } = require('child_process');
const H = require('./helpers'), CHECK = path.join(H.ROOT, 'tools/shared-files-check.mjs');
const run = root => spawnSync(process.execPath, [CHECK, root], { encoding: 'utf8' });

test('shared files: the web files equal the last beta merged in', t => {
  const r = run(H.ROOT);
  assert.equal(r.status, 0, r.stderr + r.stdout);
  if (/SKIP/.test(r.stdout)) t.skip(r.stdout.trim());
});

// A small repo: a "beta" commit (origin/beta) and a native branch on top of it.
function repo(fn){
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'shared-'));
  const git = (...a) => { const r = spawnSync('git', ['-C', tmp, '-c', 'user.name=t', '-c', 'user.email=t@t', '-c', 'commit.gpgsign=false', ...a], { encoding: 'utf8' }); assert.equal(r.status, 0, a.join(' ') + ': ' + r.stderr); };
  const write = (f, s) => { fs.mkdirSync(path.dirname(path.join(tmp, f)), { recursive: true }); fs.writeFileSync(path.join(tmp, f), s); };
  const commit = msg => { git('add', '-A'); git('commit', '-qm', msg); };
  try {
    git('init', '-q');
    write('tools/ship-manifest.json', JSON.stringify({ entries: [{ path: 'index.html', web: true }, { path: 'fonts', web: true }] }));
    write('index.html', 'page\n'); write('fonts/a.woff2', 'font'); write('core/seq-core.js', 'core\n');
    commit('beta'); git('update-ref', 'refs/remotes/origin/beta', 'HEAD');
    return fn({ tmp, git, write, commit });
  } finally { fs.rmSync(tmp, { recursive: true, force: true }); }
}
const passes = (tmp, re) => { const r = run(tmp); assert.equal(r.status, 0, r.stderr); assert.match(r.stdout, re); };
const fails = (tmp, re) => { const r = run(tmp); assert.equal(r.status, 1, r.stdout); assert.match(r.stderr, re); };

test('shared files: a native-only file passes; an edit, a new file or a deletion in a web path fails and is named', () => repo(({ tmp, git, write, commit }) => {
  passes(tmp, /no native\/ folder/);
  write('native/a.cpp', 'x'); commit('native');
  passes(tmp, /equal beta/);
  write('index.html', 'edited\n');
  fails(tmp, /index\.html/);              // not committed yet
  commit('edit'); fails(tmp, /index\.html/);
  git('revert', '--no-edit', 'HEAD'); passes(tmp, /equal beta/);
  write('waves/new.js', ''); fails(tmp, /waves\/new\.js/);
  fs.rmSync(path.join(tmp, 'waves'), { recursive: true });
  fs.rmSync(path.join(tmp, 'fonts/a.woff2')); fails(tmp, /fonts\/a\.woff2/);
}));

test('shared files: no origin/beta is a SKIP that says so; a commit of beta\'s history passes', () => repo(({ tmp, git, write, commit }) => {
  write('native/a.cpp', 'x'); commit('native');
  git('update-ref', 'refs/remotes/origin/beta', 'HEAD');
  passes(tmp, /on beta's own history/);
  git('update-ref', '-d', 'refs/remotes/origin/beta');
  passes(tmp, /SKIP, NOT CHECKED: there is no origin\/beta/);
}));
