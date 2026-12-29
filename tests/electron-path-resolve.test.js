// E10: the allow-list checked a normalised path while fs opened the page's own spelling, where "dir/link/.." follows the link first.
// Now a path is resolved once (links and ".." gone), that is checked, and exactly that is opened.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), os = require('os');
const H = require('./helpers'), A = require(path.join(H.ROOT, 'electron/path-allow.js')), boot = require('./helpers/desk-main');
const skip = process.platform === 'win32' && 'needs symlinks';
// root/allowed/{s.thunder, link -> root/outside/deep}, root/outside/{s.thunder, deep/}, root/allowed-evil/s.thunder
function tree() {
  const r = fs.realpathSync(fs.mkdtempSync(path.join(os.tmpdir(), 'res-'))), j = (...p) => path.join(r, ...p);
  for (const d of ['allowed', 'outside/deep', 'allowed-evil']) fs.mkdirSync(j(d), { recursive: true });
  for (const d of ['allowed', 'outside', 'allowed-evil']) fs.writeFileSync(j(d, 's.thunder'), d);
  fs.symlinkSync(j('outside', 'deep'), j('allowed', 'link'));
  return { r, j, sneaky: j('allowed') + '/link/../s.thunder' };   // as text: allowed/s.thunder; to the file system: outside/s.thunder
}
const read = (m, p) => m.handlers['thunder:file-read'](m.ev, p), save = (m, p, t) => m.handlers['thunder:file-save'](m.ev, p, t);
function app() { const m = boot(); m.drop = p => m.page('thunder:path-drop', p); return m; }

test('"link/.." reads and writes the approved file, never the one beside the link’s target', { skip }, async () => {
  const { j, sneaky } = tree(), m = app(); m.drop(j('allowed', 's.thunder'));
  assert.equal((await read(m, sneaky)).text, 'allowed');
  assert.equal((await save(m, sneaky, 'new')).ok, true);
  assert.equal(fs.readFileSync(j('outside', 's.thunder'), 'utf8'), 'outside'); assert.equal(fs.readFileSync(j('allowed', 's.thunder'), 'utf8'), 'new');
});
test('render write and "show in folder" use the resolved path too', { skip }, async () => {
  const { j } = tree(), m = app(), a = j('allowed', 'r.wav'), sneaky = j('allowed') + '/link/../r.wav';
  m.drop(j('allowed', 's.thunder')); const L = A.createAllowList({ file: '' }); L.allow(a); assert.deepEqual(L.pick(sneaky, 'out'), { at: a });
  const main = H.read('electron/main.js');
  assert.match(main, /const \{ at, bad \} = allow\.pick\(f, 'out'\)[^\n]*\n\s*await fs\.promises\.writeFile\(at, /);
  assert.match(main, /showItemInFolder\(at\)/);
});
test('a link that points outside, and a linked parent, are refused unless that real file was picked', { skip }, async () => {
  const { j } = tree(), m = app(); m.drop(j('allowed', 's.thunder'));
  fs.symlinkSync(j('outside', 's.thunder'), j('allowed', 'out.thunder')); fs.symlinkSync(j('outside'), j('allowed', 'dir'));
  for (const p of [j('allowed', 'out.thunder'), j('allowed', 'dir', 's.thunder')]) assert.match((await read(m, p)).error || '', /^not allowed/, p);
  // the approved file later swapped for a link to somewhere else: no longer the file that was approved
  fs.rmSync(j('allowed', 's.thunder')); fs.symlinkSync(j('outside', 's.thunder'), j('allowed', 's.thunder'));
  assert.match((await read(m, j('allowed', 's.thunder'))).error, /^not allowed/);
  assert.match((await save(m, j('allowed', 's.thunder'), 'pwn')).error, /^not allowed/); assert.equal(fs.readFileSync(j('outside', 's.thunder'), 'utf8'), 'outside');
});
test('a picked link, and a file picked through a linked folder, work: the target is written and the link stays', { skip }, async () => {
  const { j } = tree(), m = app(); fs.symlinkSync(j('outside'), j('allowed', 'dir')); fs.symlinkSync(j('outside', 's.thunder'), j('allowed', 'l.thunder'));
  m.drop(j('allowed', 'l.thunder'));
  assert.deepEqual(await save(m, j('allowed', 'l.thunder'), 'T'), { ok: true, path: j('allowed', 'l.thunder') }, 'the page keeps its own spelling');
  assert.equal(fs.lstatSync(j('allowed', 'l.thunder')).isSymbolicLink(), true); assert.equal(fs.readFileSync(j('outside', 's.thunder'), 'utf8'), 'T');
  m.drop(j('allowed', 'dir', 's.thunder')); assert.equal((await read(m, j('allowed', 'dir', 's.thunder'))).text, 'T');
});
test('a new file in a picked place is written; a sibling folder with the same prefix is not allowed', { skip }, async () => {
  const { j } = tree(), m = app(), fresh = j('allowed', 'new.thunder');
  m.drop(fresh); assert.equal((await save(m, fresh, 'N')).ok, true); assert.equal(fs.readFileSync(fresh, 'utf8'), 'N');
  m.drop(j('allowed', 's.thunder')); assert.match((await read(m, j('allowed-evil', 's.thunder'))).error, /^not allowed/);
});
test('a dangling link is never written through', { skip }, async () => {
  const { j } = tree(), w = j('allowed', 'd.wav'); fs.symlinkSync(j('outside', 'made.wav'), w);
  const L = A.createAllowList({ file: '' }); L.allow(w); assert.match(L.pick(w, 'out').bad, /^not allowed/);
});
test('a list kept by an earlier build (paths through a linked folder) still opens', { skip }, () => {
  const { j } = tree(); fs.symlinkSync(j('outside'), j('allowed', 'dir'));
  fs.writeFileSync(j('list.txt'), j('allowed', 'dir', 's.thunder') + '\n');
  assert.deepEqual(A.createAllowList({ file: j('list.txt') }).pick(j('allowed', 'dir', 's.thunder'), 'proj'), { at: j('outside', 's.thunder') });
});
