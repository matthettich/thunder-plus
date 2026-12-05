// NATIVE APPS START NATIVE (build 757, owner 5 Dec: "the Android, Mac and Windows apps must start on the native engine every time they open").
// Inside a shell (window.thunderCore) the engine is Native at every launch; an explicit old-engine pick lasts for the run (ncSess, in memory, never stored);
// a browser / Electron keeps the old rule (Native only on the owner's pick). The client asks the page (host.nativeWanted) when it is given one.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), CLIENT = H.read('thunder-core-client.js');

// the page's decision, cut out of index.html and run against a fake window / aset
function page(win, aset) {
  const a = src.indexOf('var ncSess = null;'), b = src.indexOf('const NC = () => window.__thunderClient');
  assert.ok(a > 0 && b > a, 'the ncWantNative block is in index.html');
  const sb = { window: win, aset }; vm.createContext(sb);
  vm.runInContext(src.slice(a, b) + '\nthis.ncWantNative = ncWantNative; this.setSess = v => { ncSess = v; };', sb);
  return sb;
}

test('in a shell Native is the default at every launch, whatever was stored', () => {
  for (const stored of ['core', 'page', 'native', undefined]) {
    const aset = { core: stored }, p = page({ thunderCore: {} }, aset);
    assert.equal(p.ncWantNative(), true, 'stored ' + stored);
    assert.notEqual(aset.core, 'native', 'a stored native pick is turned back to the old engine kind');
  }
});

test('an explicit old-engine pick lasts for this run only: a new launch (fresh page state) is Native again', () => {
  const aset = { core: 'core' }, p = page({ thunderCore: {} }, aset);
  p.setSess('old'); assert.equal(p.ncWantNative(), false);
  p.setSess(null); assert.equal(p.ncWantNative(), true);
  // what the Settings row stores for the old pick is aset.core, which no launch reads as "the choice"
  aset.core = 'page'; assert.equal(page({ thunderCore: {} }, aset).ncWantNative(), true);
});

test('a browser / Electron (no thunderCore) is unchanged: Native only on the owner\'s pick', () => {
  assert.equal(page({}, { core: 'core' }).ncWantNative(), false);
  assert.equal(page({}, { core: 'page' }).ncWantNative(), false);
  assert.equal(page({}, { core: 'native' }).ncWantNative(), true);
  assert.equal(page({ thunderDesktop: {} }, { core: 'core' }).ncWantNative(), false);
});

test('the page wires it: the client host, the Settings row, no stored session pick', () => {
  assert.ok(/nativeWanted:\(\) => ncWantNative\(\)/.test(src), 'attach passes nativeWanted');
  assert.ok(/if \(window\.thunderCore\)\{ ncSess = v === 'native' \? null : 'old';/.test(src), 'the row sets the session pick in an app');
  assert.ok(!/localStorage[^\n]*ncSess|ncSess[^\n]*localStorage/.test(src), 'ncSess is never stored');
  assert.ok(src.includes("window.__ncBoot = () => { if (window.thunderCore || aset.core === 'native') loadClient(); };"), 'the client file loads in every shell (and on a browser pick)');
  assert.ok(/the apps start on it every time/.test(src), 'the help text says so');
  assert.equal((src.match(/aset\.core === 'native'/g) || []).length, 8, "aset.core === 'native': the comment, ncWantNative's browser branch, the load-time clean-up, the row's getter (a browser pick), the unchanged __ncBoot line");
});

test('the client asks host.nativeWanted() when the page gives one; without it the old rule stands', async () => {
  const mk = (hostName, host) => { const sb = { window: null, Promise, Error, JSON, Object, Array, isFinite, Date, setTimeout, clearTimeout, setInterval, clearInterval };
    sb.window = sb; sb.thunderCore = { host: hostName, send() {}, ask: () => Promise.resolve({ t: 'reply', v: 1, core: 'r', caps: { nativeAudio: true }, sr: 48000, outLat: 0, host: hostName }), on() {}, off() {} };
    vm.createContext(sb); vm.runInContext(CLIENT, sb); const NC = sb.__thunderClient; return NC.attach(Object.assign({ S: () => ({}), songVer: () => 1, toast() {}, tpLog() {}, pbLog() {}, now: () => 1000, prerender() {}, build: () => 757 }, host)).then(() => NC); };
  let want = true; const NC = await mk('mac', { aset: { core: 'core' }, nativeWanted: () => want });
  // the engine is not beating yet, so can() ends on "not running" either way; the reason tells whether the Sequencer setting was the refusal
  NC.can('song', {}); assert.ok(!/Sequencer setting/.test(NC.diag()), 'wanted: not refused for the setting');
  want = false; assert.equal(NC.can('song', {}), false); assert.ok(/Sequencer setting/.test(NC.diag()), 'old engine picked: refused for the setting');
  const N2 = await mk('mac', { aset: { core: 'core' } }); N2.can('song', {}); assert.ok(/Sequencer setting/.test(N2.diag()), 'no nativeWanted: a Mac needs the owner\'s pick');
});

test('the build is 757 everywhere and CHANGES leads with it', () => {
  assert.ok(+/const BUILD = (\d+);/.exec(src)[1] >= 757);
  assert.ok(/thunderplus-v\d+/.test(H.read('sw.js')));
  assert.ok(/thunder-core-client\.js\?v=19/.test(src) && /thunder-core-client\.js\?v=19/.test(H.read('sw.js')));
});
