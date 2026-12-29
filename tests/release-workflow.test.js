// The desktop release workflow (.github/workflows/desktop.yml): which versions are published as pre-releases (audit E1).
// The decision is shell inside the YAML: it is cut out and run with bash.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
const H = require('./helpers');
const yml = fs.readFileSync(path.join(H.ROOT, '.github/workflows/desktop.yml'), 'utf8').replace(/\r/g, '');

// What the release step decides for a tag and the "Beta" box, as the runner sees it.
function decide(tag, ticked) {
  const m = /\n( +)# WHICH KIND[\s\S]*?\n +# END WHICH KIND[^\n]*\n/.exec(yml);
  assert.ok(m, 'the release step has its WHICH KIND block');
  const script = m[0].replace(new RegExp('^' + m[1], 'gm'), '') + '\nprintf "%s" "$PRE"';
  return execFileSync('bash', ['-e', '-c', script], { env: { PATH: process.env.PATH, TAG: tag, TICKED: ticked ? 'true' : 'false' } }).toString();
}
const PRE = '--prerelease --latest=false';
// TAG as the workflow makes it: "v" + the typed version, or the pushed tag's name.
const CASES = [
  ['pushed v925 (stable)', 'v925', false, ''],
  ['pushed v1.3.14 (stable)', 'v1.3.14', false, ''],
  ['pushed v925-beta', 'v925-beta', false, PRE],
  ['pushed v925-beta.2', 'v925-beta.2', false, PRE],
  ['pushed v1.3.14-rc.1 (any suffix)', 'v1.3.14-rc.1', false, PRE],
  ['manual 925-beta, box unticked', 'v925-beta', false, PRE],
  ['manual stable', 'v925', false, ''],
  ['manual stable version with the box ticked', 'v1.3.14', true, PRE],
  ['build metadata with a hyphen is not a suffix', 'v1.3.14+build-2', false, ''],
];
for (const [what, tag, ticked, want] of CASES)
  test('release kind: ' + what, () => assert.equal(decide(tag, ticked), want));

test('release kind: the flags reach gh, for a new release and for one that exists already', () => {
  assert.match(yml, /gh release create "\$TAG" [^\n]*\$PRE\n/);
  assert.match(yml, /gh release edit "\$TAG" --repo "\$RELEASE_REPO" \$PRE/);
  assert.match(yml, /TICKED: \$\{\{ github\.event_name == 'workflow_dispatch' && inputs\.prerelease \}\}/);
});
test('release kind: the beta icon follows the same rule (a typed or pushed version with a suffix)', () => {
  const line = /\n +THUNDER_BETA: ([^\n]*)/.exec(yml)[1];
  assert.ok(line.includes("contains(inputs.version, '-')"), 'typed version');
  assert.ok(line.includes("contains(github.ref_name, '-')"), 'pushed tag');
});

// PUBLISHING WAITS FOR THE TESTS (audit E8). A small reader for the workflow's layout: the jobs, each with its lines.
function jobs(text) {
  const out = {}; let cur = null;
  for (const l of text.slice(text.indexOf('\njobs:\n') + 7).split('\n')) {
    const m = /^  ([\w-]+):\s*$/.exec(l);
    if (m) out[cur = m[1]] = ''; else if (cur) out[cur] += l + '\n';
  }
  return out;
}
const needs = body => { const m = /^    needs: *\[?([^\]\n#]*)/m.exec(body); return m ? m[1].split(',').map(s => s.trim()).filter(Boolean) : []; };
const testsYml = fs.readFileSync(path.join(H.ROOT, '.github/workflows/tests.yml'), 'utf8').replace(/\r/g, '');

test('release gate: every job that publishes a release needs the tests job', () => {
  const j = jobs(yml), publish = Object.keys(j).filter(n => /gh release (create|upload)/.test(j[n]));
  assert.deepEqual(publish, ['release']);
  const gate = Object.keys(j).find(n => /^    uses: \.\/\.github\/workflows\/tests\.yml\s*$/m.test(j[n]));
  assert.ok(gate, 'a job runs tests.yml');
  assert.ok(needs(j.release).includes(gate), 'release needs it'); assert.ok(needs(j.release).includes('build'), 'and the build');
  assert.doesNotMatch(j.release, /^    if:.*(always\(\)|failure\(\)|cancelled\(\))/m, 'no status function that would publish after a failure');
  assert.doesNotMatch(j[gate], /continue-on-error/);
});
test('release gate: tests.yml can be called, and a push on the same branch cannot cancel a release\'s tests', () => {
  assert.match(testsYml, /^on:\n(?:  .*\n)*?  workflow_call:/m);
  assert.match(testsYml, /group: tests-\$\{\{ github\.workflow == 'Tests' && github\.ref \|\| github\.run_id \}\}/);
  assert.match(testsYml, /^name: Tests$/m);
});
