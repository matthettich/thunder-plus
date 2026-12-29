// LINT SCOPE (audit A6): every worklet a page or sw.js loads is in what tools/lint.mjs lints (tools/lint-files.mjs), so a
// new one cannot be forgotten.
'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const path = require('path');

const ROOT = path.join(__dirname, '..');
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');
const files = () => import('../tools/lint-files.mjs');
const bare = u => u.replace(/\?.*$/, '').replace(/^\.\//, '');

test('every addModule in the pages names something lint covers', async () => {
  const { WORKLET_FILES, CORE, PAGE_PROGRAMS, pagePrograms } = await files();
  const covered = [...WORKLET_FILES, CORE.generated];
  // a variable holding a Blob URL -> the lint program that assembles that Blob (chnURL: chains-worklet.js, fetched whole)
  const blobs = { 'index.html:url': 'cpu-probe', 'index.html:tfxURL': 'track-fx', 'index.html:liveURL': 'bass-live', 'index.html:chnURL': 'chains/chains-worklet.js',
    'index.html:RCD_WORKLET': 'recorder', 'index.html:IOIN_WORKLET': 'io-in', 'index.html:mwSrc': 'master-worklet.js', 'chains/index.html:url': 'chains/chains-worklet.js', 'waves/index.html:url': 'waves/waves-worklet.js' };
  const names = [...PAGE_PROGRAMS.map(p => p.name), ...covered];
  for (const page of ['index.html', 'chains/index.html', 'waves/index.html']){
    const t = read(page);
    const args = [...t.matchAll(/audioWorklet\.addModule\(((?:[^()]|\([^()]*\))*)\)/g)].map(m => m[1].trim()).filter(a => !(page === 'index.html' && a === 'u'))   // (u: addModuleSrc's own, below)
      .concat([...t.matchAll(/(?<!function )addModuleSrc\(\w+, ([^)]+)\)/g)].map(m => m[1].trim()));
    assert.ok(args.length, page + ': no addModule found (has the way worklets are loaded changed?)');
    for (const a of args){
      if (a === 'CORE_URL()') continue;
      const lit = t.match(new RegExp('\\b' + a.replace(/\W/g, '') + " = '([^'?]+\\.js)(\\?[^']*)?'"));
      if (blobs[page + ':' + a]) assert.ok(names.includes(blobs[page + ':' + a]), page + ': ' + a + ' is not linted');
      else { assert.ok(lit, page + ': addModule(' + a + ') is new: add its source to tools/lint-files.mjs'); assert.ok(covered.includes(bare(lit[1])), lit[1] + ' is not linted'); }
    }
  }
  assert.strictEqual(pagePrograms().length, PAGE_PROGRAMS.length + 1, 'every source in index.html is found (and the render worker)');
});

test('every worklet sw.js keeps offline is linted', async () => {
  const { WORKLET_FILES, CORE } = await files();
  const list = [...read('sw.js').matchAll(/'\.\/([^']*(?:worklet|processor|seq-core)[^']*\.js)(?:\?[^']*)?'/g)].map(m => m[1]);
  assert.ok(list.length >= 6, 'worklets in sw.js: ' + list.join(' '));
  for (const f of list) assert.ok(WORKLET_FILES.includes(f) || f === CORE.generated, f + ' is not linted (tools/lint-files.mjs)');
});

test('lint.mjs lints what tools/lint-files.mjs lists', () => {
  const t = read('tools/lint.mjs');
  for (const s of ['...WORKLET_FILES]', 'of pagePrograms()', 'coreProgram()']) assert.ok(t.includes(s), s);
});
