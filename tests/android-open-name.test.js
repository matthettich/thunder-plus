// Build 773 (5 Dec): Save on Android still suggested "Song 1". The page's entry point for a song picked with the system file picker is the hidden <input type=file id=projIn> 'change' event
// (the app's WebChromeClient.onShowFileChooser answers the WebView; the page gets a File and no handle or path). That handler and loadProjFile / shellPickedName are cut out of index.html and run in a vm
// with a fake input, so the REAL handler is what is driven. The shell (native: WebFiles.kt) tells the page the provider's DISPLAY_NAME through ThunderDl.pickedName() (JSON {name, size}, once per pick);
// it is used when its size is the file's, else the File's own name. A recovery copy restored at launch keeps the file name. Opt-in (TP_BROWSER_TESTS=1): the same in a real page with the shell faked.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const line = start => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); return src.slice(i, src.indexOf('\n', i)); };
const block = (start, end) => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); const j = src.indexOf(end, i); assert.ok(j > i, 'missing end: ' + end); return src.slice(i, j); };
const code = [block('function shellPickedName(f)', 'async function loadProjFile('), block('async function loadProjFile(', 'async function openProj('), line("$('projIn').addEventListener('change'")].join('\n');
function rig(shell) {
  const loads = [], listeners = {};
  const ctx = vm.createContext({ JSON, String, Promise, tpLog() {}, window: shell === undefined ? {} : { ThunderDl: shell },
    $: id => ({ addEventListener: (t, f) => { listeners[id + ':' + t] = f; } }), loadProjText: async (text, name, where) => { loads.push({ text, name, where }); return true; } });
  vm.runInContext(code, ctx);
  const pick = async (file) => { const input = { files: [file], value: 'x' }; listeners['projIn:change']({ target: input }); await new Promise(r => setImmediate(r)); assert.equal(input.value, '', 'the input is cleared so the same file can be picked again'); };
  return { loads, pick };
}
const file = (name, size = 10) => ({ name, size, text: async () => 'T:' + name });

test('the picked File is loaded under the name the shell gave (the provider\'s DISPLAY_NAME), not the engine\'s own', async () => {
  const R = rig({ pickedName: () => JSON.stringify({ name: 'acid.thunder', size: 10 }) });
  await R.pick(file('1000012345'));
  assert.equal(R.loads.length, 1); assert.equal(R.loads[0].name, 'acid.thunder'); assert.deepEqual(JSON.parse(JSON.stringify(R.loads[0].where)), { file: true }, 'no handle, no path: projLooseSet takes the name');
});
test('a shell answer for another size (a stale pick) is not used; an unknown size (-1) is; no answer, no function, bad JSON: the File\'s own name', async () => {
  const a = rig({ pickedName: () => JSON.stringify({ name: 'old.thunder', size: 99 }) }); await a.pick(file('acid.thunder')); assert.equal(a.loads[0].name, 'acid.thunder');
  const b = rig({ pickedName: () => JSON.stringify({ name: 'acid.thunder', size: -1 }) }); await b.pick(file('msf:1234')); assert.equal(b.loads[0].name, 'acid.thunder');
  const c = rig({ pickedName: () => '' }); await c.pick(file('acid.thunder')); assert.equal(c.loads[0].name, 'acid.thunder');
  const d = rig({}); await d.pick(file('acid.thunder')); assert.equal(d.loads[0].name, 'acid.thunder', 'an older shell has no pickedName');
  const e = rig(undefined); await e.pick(file('acid.thunder')); assert.equal(e.loads[0].name, 'acid.thunder', 'a browser has no shell');
  const f = rig({ pickedName: () => '{nope' }); await f.pick(file('acid.thunder')); assert.equal(f.loads[0].name, 'acid.thunder');
  const g = rig({ pickedName: () => { throw new Error('binder'); } }); await g.pick(file('acid.thunder')); assert.equal(g.loads[0].name, 'acid.thunder');
});
test('page wiring: the change handler asks the shell, loadProjText keeps the file name for a file without handle or path, the recovery restore keeps it', () => {
  assert.match(src, /loadProjFile\(f, null, shellPickedName\(f\)\)/);
  assert.match(src, /if \(where && where\.file && !where\.path && !where\.h && name\) projLooseSet\(name\);/);
  assert.match(src, /restore:async \(text, name\) => \{[^\n]*const keep = projLoose;[^\n]*projLooseSet\(keep\.f\)/);
});

let PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('a real page with a faked Android shell: pick acid.thunder (inner name "Song 1" and "My Tune"), Save suggests acid.thunder, also after a reload; a picker rename sticks', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 412, height: 900, mobile: true });
  try {
    const text = await app(B.page, 'projText()');
    const pick = async (fname, inner, shellName) => {
      await B.page.evaluate(n => { window.ThunderDl = { begin: () => '', reportsResult: () => true, pickedName: () => n ? JSON.stringify({ name: n, size: -1 }) : '' }; }, shellName);
      const t = JSON.parse(text); t.song.name = inner;
      await B.page.setInputFiles('#projIn', { name: fname, mimeType: 'application/octet-stream', buffer: Buffer.from(JSON.stringify(t)) });
      await B.page.waitForTimeout(1500);
      return await app(B.page, 'JSON.stringify({s:S.name, pn:projName()})').then(JSON.parse);
    };
    assert.deepEqual(await pick('acid.thunder', 'Song 1', ''), { s: 'acid', pn: 'acid.thunder' });
    assert.deepEqual(await pick('acid.thunder', 'My Tune', ''), { s: 'My Tune', pn: 'acid.thunder' });
    assert.deepEqual(await pick('1000012345', 'Song 1', 'night drive.thunder'), { s: 'night drive', pn: 'night drive.thunder' }, 'the shell\'s name wins over the engine\'s');
    await B.page.reload(); await B.page.waitForTimeout(3000);
    assert.equal(await app(B.page, 'projName()'), 'night drive.thunder', 'kept across a relaunch');
    // a save reported under another name (renamed in the picker): the next Save suggests it
    const asked = await app(B.page, `(async () => { window.ThunderDl = { begin: () => 'd1', reportsResult: () => true }; const orig = deliver; deliver = async (n) => { setTimeout(() => window.__tpSaveDone('Renamed.thunder', 'saved', ''), 20); }; const ok = await deliverProj(); deliver = orig; return JSON.stringify({ok, pn:projName(), s:S.name}); })()`);
    const r = JSON.parse(asked); assert.equal(r.ok, true); assert.equal(r.pn, 'Renamed.thunder');
  } finally { await B.close(); }
});
