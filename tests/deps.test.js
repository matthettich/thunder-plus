// audit H-3: several tests cut functions out of index.html with acorn and skip when it is missing. A skip checks nothing, so
// this test fails loudly instead: run `npm install` (acorn, acorn-walk, eslint, globals are devDependencies).
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const ROOT = path.join(__dirname, '..');
const dirs = [process.env.ACORN, '/opt/npm-tools/node_modules', path.join(ROOT, 'node_modules'), '/usr/lib/node_modules', '/usr/local/lib/node_modules'];
test('acorn is installed (the generator-drift and cut-out-of-index.html tests need it; run `npm install`)', () => {
  assert.ok(dirs.some(d => d && fs.existsSync(path.join(d, 'acorn'))), 'acorn not found: run `npm install` in the repo root');
});
