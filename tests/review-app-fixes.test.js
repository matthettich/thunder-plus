// Review fixes (Dec 2026): source pins so a revert is caught. One test per item.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const app = H.read('index.html'), waves = H.read('waves/index.html'), chains = H.read('chains/index.html'), sw = H.read('sw.js'), main = H.read('electron/main.js'), upd = H.read('electron/updater.js'), kit = H.read('pump/ui/kit.js');
const line = (s, re) => { const m = s.match(re); assert.ok(m, 'not found: ' + re); return m[0]; };
test('backupNow runs one at a time', () => {
  assert.match(app, /async function backupNow\(force\)\{ return bkP = bkP\.then\(\(\) => backupNow0\(force\)\)\.catch\(\(\) => \{\}\); \}/);
  assert.match(app, /var bkBad = false, bkP = Promise\.resolve\(\);/);
  assert.match(app, /async function backupNow0\(force\)\{/);
});
test('FX bar header drag has a pointercancel that removes its listeners', () => {
  assert.match(app, /const cancel = \(\) => \{ removeEventListener\('pointermove', mv, true\); removeEventListener\('pointerup', up, true\); removeEventListener\('pointercancel', cancel, true\);/);
  assert.match(app, /addEventListener\('pointerup', up, true\); addEventListener\('pointercancel', cancel, true\);/);
  assert.match(app, /const up = \(\) => \{ removeEventListener\('pointercancel', cancel, true\);/);
});
test('openMst cancels the old meter frame before starting mwLoop', () => {
  assert.match(app, /mwOpenNow = true; mwBuild\(\); cancelAnimationFrame\(mwRaf\); mwLoop\(\);/);
});
test('resolveSamples re-runs when called mid-resolve', () => {
  assert.match(app, /if \(smpResolving\)\{ smpAgain = true; return; \} smpResolving = true;\n\s*try \{ do \{ smpAgain = false;/);
  assert.match(app, /\} while \(smpAgain\); \} finally \{ smpResolving = false; \}/);
});
test('undo song branch resets undo.busy in finally', () => {
  assert.match(app, /undo\.busy = true; try \{ const n = normSong\(JSON\.parse\(undo\.cur\)\);/);
  assert.match(app, /saveS\(\); \} finally \{ undo\.busy = false; \}/);
});
test('file writes build the blob first and abort the writable on failure', () => {
  assert.match(line(app, /async function writeTo\(h\)\{[^\n]*/), /const b = projBlob\(\), w = await h\.createWritable\(\); try \{ await w\.write\(b\); await w\.close\(\); \} catch\(e\)\{ try \{ await w\.abort\(\); \} catch\(_\)\{\} throw e; \}/);
  assert.match(line(app, /if \(to\.h\)\{ try \{ const w = await to\.h\.createWritable\(\);[^\n]*/), /catch\(e\)\{ try \{ await w\.abort\(\); \} catch\(_\)\{\} throw e; \}/);
});
test('a failed browser recorder open resets RCD', () => {
  assert.match(app, /s\.getTracks\(\)\.forEach\(t => t\.stop\(\)\); if \(RCD\.stream === s\) rcdClose\(\); tpLog\('recorder', e\)/);
});
test('addModule blob URLs are revoked', () => {
  assert.match(app, /async function addModuleSrc\(ctx, src\)\{ const u = URL\.createObjectURL\([^\n]*finally \{ URL\.revokeObjectURL\(u\); \} \}/);
  assert.doesNotMatch(app, /addModule\(URL\.createObjectURL/);
  assert.equal((app.match(/await addModuleSrc\(ctx, /g) || []).length, 3);
  assert.match(app, /addModule\(url\)\.finally\(\(\) => URL\.revokeObjectURL\(url\)\)/, 'CPU probe');
});
test('sfDelete clears every cache and the ready pads; a failed decode is not cached', () => {
  const l = line(app, /async function sfDelete\(id\)\{[^\n]*\n[^\n]*/);
  assert.match(l, /for \(const M of \[SF\.smp, SF\.dec, SF\.bufs\]\)/);
  assert.match(l, /sfReadyPads\.delete\(k\)/);
  assert.match(app, /\.catch\(\(\) => \{ SF\.dec\.delete\(key\); return \{d:new Float32Array\(1\)/);
  assert.doesNotMatch(app, /\.catch\(\(\) => \{ const r = \{d:new Float32Array\(1\)[^\n]*SF\.smp\.set/);
});
test('rebuilt deck / master rows are not tracked in the global rows list', () => {
  assert.doesNotMatch(app, /makeRow\(VP\.level, 'level', getV, \{idp:'dki', on\}\)/);
  assert.match(app, /makeRow\(def, q\.k, getF, \{idp:'dkf' \+ dkFxSel, on, noTrack:true\}\)/);
  assert.match(app, /\{idp:'mw' \+ k, noTrack:true, on:/);
  assert.match(app, /makeRow\(def, k, getV, \{idp:'dki', on, noTrack:true\}\)/);
});
test('waves: title observers dropped when module DOM is rebuilt', () => {
  assert.match(waves, /const dropTitle = n => \{/);
  assert.match(waves, /o\.el\.remove\(\); dropTitle\(o\); nodes\.delete\(id\);/);
  assert.match(waves, /for \(const n of nodes\.values\(\)\)\{ n\.el\.remove\(\); dropTitle\(n\); \}/);
});
test('waves: bend drag and help-pending listeners end on pointercancel', () => {
  assert.match(waves, /window\.addEventListener\('pointercancel', cancel\)/);
  assert.match(chains, /window\.addEventListener\('pointercancel', cancel\)/, 'bendDrag is the same in chains (wc-signals pins it)');
  assert.match(waves, /window\.addEventListener\('pointercancel', cx, true\)/);
});
test('waves: MIDI clock tempo is clamped and reset on start / stop', () => {
  assert.match(waves, /Math\.min\(999, Math\.max\(20, 60000 \/ \(dt \* this\.clock\.ppq\)\)\)/);
  assert.match(waves, /_transport\(kind\)\{ this\._last = 0;/);
  assert.match(waves, /Math\.min\(999, Math\.max\(20, t\.tempo\)\)/);
});
test('electron: only a main-frame navigation resets pageReady / Link', () => {
  assert.doesNotMatch(main, /on\('did-start-loading'/);
  assert.match(main, /on\('did-start-navigation', d => \{ if \(d && d\.isMainFrame && !d\.isSameDocument\) \{ pageReady = false; if \(link\) link\.off\(\);/);
});
test('electron updater cancels the reader on failure', () => {
  assert.match(upd, /\} finally \{ try \{ await rd\.cancel\(\); \} catch \(e3\) \{\}/);
});
test('sw: one cache key per page, only 200 non-redirected responses are stored, writes held by waitUntil', () => {
  assert.match(sw, /const key = new URL\(url\.pathname\.endsWith\('\/index\.html'\) \? url\.pathname : '\.\/', self\.registration\.scope\)\.href;/);
  assert.match(sw, /res\.status === 200 && !res\.redirected\)\{ const copy = res\.clone\(\); e\.waitUntil\(caches\.open\(CACHE\)\.then\(c => c\.put\(key, copy\)\)/);
  assert.match(sw, /if \(res\.status === 200 && !url\.pathname\.includes\('\/sounds\/'\)[^\n]*e\.waitUntil\(/);
  assert.doesNotMatch(sw, /c\.put\(req, copy\)\)\; \}\s*return res; \}\)\s*\.catch/);
});
test('pump window close() clears its long-press and wheel timers', () => {
  assert.match(kit, /clearTimeout\(this\.lpT\); clearTimeout\(this\.wheelTm\); this\.lp = null;[^\n]*\n\s*this\.finishPointer\(0, 0\);/);
});
