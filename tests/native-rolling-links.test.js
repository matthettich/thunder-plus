// Audit N8: a manual run of a native workflow from any branch replaced the fixed test download links. Only pushes to `native` and manual runs ON `native` may publish to them.
// The workflow files are read here (no YAML package: jobs are the 2-space keys under `jobs:`, a job's condition is its 4-space `if:`), and each condition is evaluated for the four ways a run can start.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const fs = require('fs'), path = require('path');
const here = fs.existsSync(path.join(__dirname, '..', 'native')), opt = { skip: !here && 'no native/ folder in this tree' };

function jobs(file) {
  const out = {};
  const body = H.read('.github/workflows/' + file).replace(/\r\n/g, '\n').split(/^jobs:\n/m)[1];
  let name = null;
  for (const line of body.split('\n')) {
    const k = /^  ([A-Za-z0-9_-]+):\s*$/.exec(line);
    if (k) { name = k[1]; out[name] = { text: '', cond: '' }; continue; }
    if (!name) continue;
    if (/^\s*#/.test(line)) continue;   // a comment above the next job names --clobber too
    out[name].text += line + '\n';
    const c = /^    if: \$\{\{ (.*) \}\}\s*$/.exec(line);
    if (c) out[name].cond = c[1];
  }
  return out;
}
// only ==, !=, &&, ||, () and quoted strings appear in these conditions
const runs = (cond, event_name, ref) => !!new Function('github', 'return (' + cond.replace(/==/g, '===').replace(/!=/g, '!==') + ')')({ event_name, ref });

for (const file of ['native-android.yml', 'native-desktop.yml']) {
  test(file + ': every job that replaces a rolling link runs only for native', opt, () => {
    const rolling = Object.entries(jobs(file)).filter(([, j]) => /gh release upload[^\n]*--clobber/.test(j.text));
    assert.equal(rolling.length, 1, 'jobs that replace a fixed link: ' + rolling.map(r => r[0]).join(', '));
    for (const [name, j] of rolling) {
      assert.ok(j.cond, name + ' has no if:');
      assert.equal(runs(j.cond, 'push', 'refs/heads/native'), true, name + ': push to native');
      assert.equal(runs(j.cond, 'workflow_dispatch', 'refs/heads/native'), true, name + ': manual run on native');
      assert.equal(runs(j.cond, 'workflow_dispatch', 'refs/heads/work'), false, name + ': manual run on another branch');
      assert.equal(runs(j.cond, 'pull_request', 'refs/pull/1/merge'), false, name + ': pull request');
    }
  });
}
test('no other workflow replaces those links', opt, () => {
  for (const f of fs.readdirSync(path.join(__dirname, '..', '.github/workflows'))) {
    if (f === 'native-android.yml' || f === 'native-desktop.yml') continue;
    assert.doesNotMatch(H.read('.github/workflows/' + f), /(android-beta-test|desktop-native-test)\b/, f);
  }
});
