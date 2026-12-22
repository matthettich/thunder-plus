#!/usr/bin/env node
// SHARED FILES CHECK (audit C2): the web app's files are edited on `beta` only. On the native branch (a tree with native/) they
// must be byte-identical to the last `beta` commit merged into it: the working tree against merge-base(origin/beta, HEAD).
// The files: every `web` entry of tools/ship-manifest.json, plus the list below. It passes trivially on a tree without native/
// and on a commit of beta's own history; it SKIPS (exit 0, "SKIP" in the output) when git cannot say what to compare with.
// Usage: node tools/shared-files-check.mjs [repoRoot]
import fs from 'node:fs'; import path from 'node:path'; import url from 'node:url'; import { spawnSync } from 'node:child_process';
const ROOT = path.resolve(process.argv[2] || path.join(path.dirname(url.fileURLToPath(import.meta.url)), '..'));
const EXTRA = ['index.html', 'sw.js', 'thunder-core-client.js', 'core', 'chains', 'waves', 'chiplive', 'master-worklet.js',
  'tools/make-core.mjs', 'tools/make-fx-cores.mjs', 'tools/sync-shared.py', 'tools/akwf-tables.mjs'];   // the generators that write web files
const git = (...a) => spawnSync('git', ['-C', ROOT, ...a], { encoding: 'utf8', maxBuffer: 1 << 26 });
const done = msg => { console.log('shared files check: ' + msg); process.exit(0); };
const skip = why => done('SKIP, NOT CHECKED: ' + why);

if (!fs.existsSync(path.join(ROOT, 'native'))) done('not the native branch (no native/ folder): nothing to check');
const top = git('rev-parse', '--show-toplevel');
if (top.status !== 0 || fs.realpathSync(top.stdout.trim()) !== fs.realpathSync(ROOT)) skip('this tree is not a git checkout');
const shallow = git('rev-parse', '--is-shallow-repository').stdout.trim() === 'true' ? ' (this is a shallow clone)' : '';
const fetch = '; fetch it with: git fetch origin beta';
if (git('rev-parse', '--verify', '-q', 'origin/beta^{commit}').status !== 0) skip('there is no origin/beta here' + shallow + fetch);
// during a merge of beta, what is being merged counts too
const heads = ['HEAD', ...(git('rev-parse', '--verify', '-q', 'MERGE_HEAD').status === 0 ? ['MERGE_HEAD'] : [])];
if (heads.length === 1 && git('merge-base', '--is-ancestor', 'HEAD', 'origin/beta').status === 0) done('HEAD is on beta\'s own history: nothing to check');
const mb = git('merge-base', 'origin/beta', ...heads);
if (mb.status !== 0 || !mb.stdout.trim()) skip('no merge-base of HEAD and origin/beta' + shallow + fetch + ' (with enough history)');
const base = mb.stdout.trim();

// the manifest as it is now and as it was on beta, so an entry taken out here is still checked
const paths = new Set(EXTRA);
for (const text of [fs.readFileSync(path.join(ROOT, 'tools/ship-manifest.json'), 'utf8'), git('show', base + ':tools/ship-manifest.json').stdout])
  if (text) for (const e of JSON.parse(text).entries) if (e.web) paths.add(e.path);

const lines = r => { if (r.status !== 0){ console.error('shared files check: git failed: ' + r.stderr); process.exit(1); } return r.stdout.split('\0').filter(Boolean); };
const changed = [...new Set([...lines(git('diff', '--name-only', '--no-renames', '-z', base, '--', ...paths)),
  ...lines(git('ls-files', '--others', '--exclude-standard', '-z', '--', ...paths))])].sort();
if (changed.length){
  console.error('shared files check: ' + changed.length + ' web file(s) differ from beta ' + base.slice(0, 9) + '\n  ' + changed.join('\n  ') +
    '\nMake the change on `beta`, then merge `beta` into `native`. These files are never edited on `native`.');
  process.exit(1);
}
done('the web files equal beta ' + base.slice(0, 9));
