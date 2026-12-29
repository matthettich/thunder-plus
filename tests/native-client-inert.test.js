// PC1 of the native page client (docs/port/N2-PAGE-CLIENT.md sections 4.3 and 5): with no window.thunderCore and Settings > Audio > Sequencer
// not on "Native core (test)", the page behaves as before: no branch is taken, nothing is fetched, no new global appears at load.
// Parts (a) behaviour of the pieces cut out of index.html, (b) source guards that count the branches, (c) loadClient is never called with the switch off.
// Also: the client's hello handshake against a fake thunderCore, and the service worker entry.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html'), sw = H.read('sw.js');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, 'not found: ' + (what || re)); return m[0]; };

// The pieces PC1 adds or touches, as they stand in index.html.
const LOADER = cut(/\/\* NATIVE CORE CLIENT \(PC1[\s\S]*?document\.head\.appendChild\(s\); \};\n/, 'the NC / NCON / loadClient block');
const SRGUESS = cut(/let srGuess = 48000;\ntry \{[\s\S]*?\n\} catch\(e\)\{\}\n/, 'the srGuess block');
const PADSR = cut(/const padSR = [^\n]*\n/, 'padSR');
// build 688: the call site is a boot function the main script defines (the page's last script, outside that scope, calls it: tests/last-script-scope.test.js)
const CALL = cut(/\nwindow\.__ncBoot = \(\) => \{ if \(window\.thunderCore \|\| aset\.core === 'native'\) loadClient\(\); \};[^\n]*\n/, 'the loadClient call site').trim() + '\nwindow.__ncBoot();';

// A page-like sandbox: `window` is the sandbox itself, so window.thunderCore / window.__thunderClient are plain properties of it.
function rig({ core = 'core', thunderCore = null, rate = 0, withCtx = null } = {}) {
  const log = { ac: 0, scripts: [], appended: [], fetches: 0, creates: [], tp: [] };
  const sb = { aset: { core, rate }, BUILD: 678, tpLog: (...a) => log.tp.push(a.join(' ')), latOf: () => 'interactive', ctx: withCtx,
    fetch: () => { log.fetches++; return Promise.reject(new Error('no network in tests')); },
    XMLHttpRequest: function () { log.fetches++; },
    AudioContext: function () { log.ac++; this.sampleRate = 44100; this.close = () => Promise.resolve(); },
    document: { createElement: tag => { log.creates.push(tag); const e = { tag }; if (tag === 'script') log.scripts.push(e); return e; }, head: { appendChild: e => log.appended.push(e) } },
    Promise, Error, JSON, Object, Array, isFinite };
  sb.window = sb; if (thunderCore) sb.thunderCore = thunderCore;
  vm.createContext(sb); sb.__log = log;
  return sb;
}
const run = (sb, code) => vm.runInContext(code, sb);

// ---- (a) behaviour with the switch off -----------------------------------------------------------------------------------------------
test('(a) switch off, no thunderCore: NCON() is false and nothing exists on the page object after the block runs', () => {
  const sb = rig(); const before = Object.keys(sb).sort();
  run(sb, LOADER);
  assert.deepEqual(Object.keys(sb).sort(), before, 'const declarations add no property to window');
  assert.equal(sb.__thunderClient, undefined);
  assert.equal(run(sb, 'NCON()'), false); assert.equal(run(sb, 'NC()'), undefined);
  assert.equal(sb.__log.creates.length, 0, 'defining the loader creates no element'); assert.equal(sb.__log.fetches, 0);
});
test('(a) switch off: padSR() is what it was (the context rate, else the guess)', () => {
  const off = rig(); run(off, LOADER + 'let srGuess = 48000;\n' + PADSR);
  assert.equal(run(off, 'padSR()'), 48000);
  off.ctx = null; run(off, 'srGuess = 44100'); assert.equal(run(off, 'padSR()'), 44100);
  const live = rig({ withCtx: { sampleRate: 96000 } }); run(live, LOADER + 'let srGuess = 48000;\n' + PADSR); assert.equal(run(live, 'padSR()'), 96000);
  // the old line and the new line differ only in the NCON() arm
  assert.equal(PADSR.trim(), "const padSR = () => NCON() ? NC().sr : ctx ? ctx.sampleRate : srGuess;");
});
test('(a) srGuess: switch off makes the throw-away AudioContext exactly as before; thunderCore or the native pick skips it', () => {
  const off = rig(); run(off, SRGUESS); assert.equal(off.__log.ac, 1); assert.equal(run(off, 'srGuess'), 44100);
  const fixed = rig({ rate: 96000 }); run(fixed, SRGUESS); assert.equal(fixed.__log.ac, 0, 'aset.rate wins as before'); assert.equal(run(fixed, 'srGuess'), 96000);
  const shell = rig({ thunderCore: {} }); run(shell, SRGUESS); assert.equal(shell.__log.ac, 0); assert.equal(run(shell, 'srGuess'), 48000);
  const pick = rig({ core: 'native' }); run(pick, SRGUESS); assert.equal(pick.__log.ac, 0);
});
test('(a) while on, padSR() is the engine rate with no AudioContext made', () => {
  const sb = rig({ core: 'native' }); run(sb, LOADER + SRGUESS + PADSR);
  sb.__thunderClient = { on: true, sr: 44100 }; assert.equal(run(sb, 'padSR()'), 44100); assert.equal(sb.__log.ac, 0);
  sb.__thunderClient.on = false; assert.equal(run(sb, 'padSR()'), 48000);
});
test('(a) the Settings value "Native (beta)" (was "Native core (test)") is listed only where window.thunderCore exists; the saved default and the old setter text are unchanged', () => {
  const seg = cut(/const updCore = makeSeg\([^\n]*\n[^\n]*\n[^\n]*\n[^\n]*\n[^\n]*\n/, 'updCore');
  assert.match(seg, /\[\['core', 'Tight timing'\], \['page', 'Classic'\]\]\.concat\(window\.thunderCore \? \[\['native', 'Native \(beta\)'\]\] : \[\]\)/);
  assert.match(seg, /\(\) => window\.thunderCore && ncWantNative\(\) \? 'native' : aset\.core === 'native' \? 'native' : coreWanted\(\) \? 'core' : 'page'/);   // (1 Dec) Android plays native by default (wanted()): the row says so
  assert.match(seg, /'Engine: Classic, from the next PLAY\.', 2500\)/);
  assert.match(src, /const d = \{sink:'', lat:'interactive', rate:0, vol:90, psLive:'auto', pdc:false, core:'core',/, 'aset.core defaults to core');
  // run the segment's option list in a sandbox
  const opts = (thunderCore) => { const sb = rig({ thunderCore }); let got; sb.makeSeg = (h, o) => { got = o.map(x => x[0]); return () => {}; }; sb.$ = () => ({}); sb.coreWanted = () => true; sb.coreLoad = () => {}; sb.toast = () => {}; sb.asetSave = () => {};
    run(sb, seg + ';'); return got; };
  assert.equal(opts(null).join(), 'core,page');
  assert.equal(opts({}).join(), 'core,page,native');
});

// ---- (b) source guards -----------------------------------------------------------------------------------------------------------
test('(b) branch count: PC1 + PC3 own rows 1, 2, 3, 4, 5, 6, 15, 16, 17 and 18 of N2-PAGE-CLIENT 4.3 (and the two media-session guards), PC2 adds 7, 8 (two), 9, 10 (two); a new NCON() / tp.nc use needs a row there and a change here', () => {
  const at = re => (src.split('\n').map((l, i) => re.test(l) ? i + 1 : 0).filter(Boolean));
  assert.equal((src.match(/\bNCON\(\)/g) || []).length, 55, 'NCON() occurrences: build 920 page audio sleeps (pgRest, and the first touch waits for the hello when the switch is on: 2); build 919 the page audio log (webWhyOff, webWhyTrack, webWhySong: asked only after a fallback); build 914 sfWanted, sfPreparePad and sfDelete (N5, own SoundFonts: one guarded call each when a font was loaded or dropped); build 913 natClipSoon and natClipDrop (N4, the buffer player: one guarded ask each); build 911 dryLiveEdit (N3: an edit of a pad that is live on dry notes: one guarded ask); build 909 dryC and dryLvl (dry notes: one guarded ask each); build 900 stemNeedsPage (a song with a STEM stays on the page engine until the client says it has STEM: one guarded ask); macros M3 thunderChains.params (several values of a macro at once, each as chainParam: one guarded line beside the one in param); build 823 pbStatsTxt (the page context playback stats left out of the clock line while the native engine is on: a report guard, no audio); build 808 renderNative (the export on the engine: one guarded ask of the client, false = the page renders as before); build 805 ncLinkFollowOk, ncLinkFollowOn (Ableton Link on the engine: guarded asks of the client, false without the cap), ncTrackAn (the engine\'s per-track spectrum: one guarded call, null = the page\'s own analyser) and the Link switch\'s linkFollowSync hook; build 803 ncWavesEdit (waves live edits while a native run plays: one guarded call to the client, off without the cap), build 802 ncScopeAn (the scope / spectrum screens ask the client for the engine\'s master samples; one guarded call, null = the page\'s own analyser), build 801 ncHandNote (hand-played notes: asks the client whether the core plays this key; one guarded call, null = the page plays it as before), build 799 ncClockFollowOk and the MIDI clock in checkbox (MIDI CLOCK FOLLOW: lifts the block with caps.clockFollow / sends a changed setting through the client\'s own clockFollowSync; read only / one client call), build 777 lowLatRow (the web Low latency row shows where no native client is on; read only), build 775 ncLowLatOk (LOW LATENCY: Settings shows the row only where the engine has it; read only), build 771 ncCountInOk (REC-NATIVE: the client can send the count-in; read only), build 755 PumpFX.hold (a LEARN / hold has no pump slot on a native run: it returns false so the window says so, no engine call), build 724 metSync (the click setting, only through the client\'s own metroSync), ncMeters (build 722, the draw() meter feed), the hush in tStart (the page engine never starts over a native run the page lost track of); DIAG-1 nativeWhyShow and the tStart report line (both only read, both inside the `thunderCore || native` guard); PC7 natC() (the one gate of Settings > Audio, the recorder and MIDI on the desktop shell); padSR (PC1), tStart (4), saveSong (6), resetAudio (17); coreBuf, coreKit, coreKitCheck, coreVar, setSong, setKit (PC2); mfSet, the OUT bar drag, pdcSet, thunderChains.param (PC4); fxDynNodeOf (M5)');
  assert.equal((src.match(/\bNC\(\)/g) || []).length, 62, 'NC() occurrences: build 919 the page audio log (webWhyOff, webWhyDry, webWhyDryPv, webWhyTrack, webWhyClip, webWhySong); build 914 sfWanted, sfPreparePad, sfDelete (fonts, on their NCON() lines); build 913 natClipSoon and natClipDrop (on their NCON() lines); build 911 dryLiveEdit (N3); build 909 dryC, dryLvl (on their NCON() lines) and drySay (only after a dry note went); build 900 stemNeedsPage (stemOk, on its NCON() line); macros M3 thunderChains.params (chainParam, on its NCON() line); build 808 renderNative (renderOk / render / renderCancel, on its NCON() line); build 805 ncLinkFollowOk (linkFollowOk), ncLinkFollowOn (linkFollowOn), ncTrackAn (scopeAn) and the Link switch hook (linkFollowSync), all on their NCON() lines; build 803 ncWavesEdit (wavesEdit, on the NCON() line), build 802 ncScopeAn (scopeAn, on the NCON() line), build 801 ncHandNote (noteOn / noteOnOk, on the NCON() line) and previewOff (noteOff), build 799 ncClockFollowOk and the MIDI clock in checkbox (clockFollowOk / clockFollowSync), build 797 ncCtxClk (1, read-only: the native sample rate for the report line), build 786 REC-NATIVE (b) rcdSongStopAt (clockInfo) and rcdNatCut (nsOfPage) (2), build 775 ncLowLatOk and the Settings row\'s lowLatSync (2), build 771 ncCountInOk (1), build 769 PumpFX.hold (2: NC().fxHoldOn, the shell takes holds with caps.fxHold); build 761 nativeClockText (1, read-only report block); build 724 metSync (2), updCore\'s getter (none since build 757: ncWantNative decides); DIAG-1 nativeDiag (2) and the tStart report line (why); PC7 natC(); padSR, tStart x3 (can, start, hush), tStop (5), saveSong, resetAudio, corePost (16); coreBuf, coreKit, coreKitCheck, setSong, setKit, newKit (PC2); mfSet, the OUT bar drag, pdcSet, param (PC4)');
  assert.equal((src.match(/\btp\.nc\b/g) || []).length, 71, 'tp.nc: audit S9 loopQReached (a native run\'s rows are timed on the page clock: 1), build 920 page audio sleeps (pgNeed, pgNow, bgIdle, audioInterrupted, tStart: 5); build 919 webNet (the page audio net says nothing while the page\'s own engine plays a song: 1); build 809 host.pagePlaying (the client keeps link.follow off while the page\'s own engine plays: 1); build 805 lkFollows, lkNat (the page does no Link work while a native run follows Link: 2) and ncTrackAn (1); build 803 ncWavesEdit (edits go to the engine only on a native run: 1), build 802 ncScopeAn (the scope / spectrum screens use the engine\'s samples only on a native run: 1) and deckScope (goes live on a native run with no page context: 1), build 798 setLxp (the LIVE TRANSPOSE mode change tells the native engine: 1), build 797 (glitchScan, the CPU tooltip count, the psFallback check, modScBeat, the beats display, dkFxPat, ncCtxClk: 7 sites, 11 with their comments: the page context is not read on a native run), build 796 dropNote (the Safest-buffer tip stays quiet on a native run: 1), build 786 REC-NATIVE (b) (rcdStep, rcdStart, rcdCutAt, rcdSongStopAt x2: 4), build 771 REC-NATIVE (host.countIn, recLive and recOff read the press on the native playhead\'s clock: 3), build 755 PumpFX.hold (same line as its NCON()), ncPeak (5 Dec, the CPU meter peak), ncMeters (build 722), N3 (pad flashes: blinkMs, heardNow, the scope line and sndFrame\'s live test, notesWant, note: 6 more), PC5 (the playhead: host.row, frame()\'s drain / hear / song-wrap guard / alive() guard, tickDots: 7 more), the header countdown (played, pos, tickLen with its comment), perfPush, perfFill (15), corePost (16), tStop x2 (5), msMeta x2 (code and comment) and bgPlay (the one media session), the ncSongHost comment, ncCpu (build 717: the CPU meter reads the engine\'s load only while a native run plays)');
  for (const [re, fn] of [[/^function perfPush\(\)/, 'perfPush'], [/^function perfFill\(/, 'perfFill'], [/^const corePost = /, 'corePost'], [/^\s*if \(tp\.nc\)\{ tp\.nc = false;/, 'tStop'], [/const ms = navigator\.mediaSession; if \(!ms \|\| !bgOn/, 'msMeta'], [/^\s*if \(on && tp\.nc\) return;/, 'bgPlay']]) assert.equal(at(re).length, 1, fn);
  assert.equal(at(/\btp\.nc\b/).length, 64, 'tp.nc on 64 lines (audit S9 loopQReached: 1; build 920 page audio sleeps: 5; build 919 webNet; build 809 host.pagePlaying; build 805 lkFollows, lkNat, ncTrackAn; build 803 ncWavesEdit; build 802 ncScopeAn and deckScope; build 798 setLxp; build 797 glitchScan, tooltip, psFallback check, modScBeat, beats display, dkFxPat, ncCtxClk and its comment; build 796 dropNote; build 786 REC-NATIVE (b): rcdStep, rcdStart, rcdCutAt, rcdSongStopAt x2; build 771 REC-NATIVE: host.countIn, recLive, recOff; PumpFX.hold, build 755; ncPeak; ncMeters, N3: blinkMs, heardNow, the scope line, sndFrame\'s live test, notesWant, note; ncCpu; PC5: row, the frame() drain, hear, the song-wrap guard, the alive() guard, tickDots; the header countdown: played, pos, tickLen; M5: fxDynNodeOf, chains and master meters) (the tp literal and begin() say nc: without the tp. prefix)');
  for (const fn of ['coreBuf', 'coreKit', 'coreKitCheck', 'coreVar']) assert.ok(new RegExp('NCON\\(\\)[^\\n]*', 'm').test(cut(new RegExp('function ' + fn + '\\([^\\n]*(\\n[^\\n]*)?', 'm'), fn)), fn + ' has its branch');
  assert.equal((src.match(/\bncPadApi\b/g) || []).length, 13, 'ncPadApi: build 914 the three NC().fonts calls (N5); build 911 the live branch of dryPlay (N3); build 909 dryPlay; its definition, the five PC2 calls (coreVar does not need it), and PC3\'s padApi line (typeof test and call)');
  assert.equal((src.match(/\bloadClient\b/g) || []).length, 2, 'loadClient: its declaration and its one call site');
  assert.equal((src.match(/window\.thunderCore/g) || []).length, 22, 'build 920 page audio sleeps (pgRest, the first touch, the settings row: 3); window.thunderCore: build 919 webOn (the page audio log does nothing without it); build 757 (4: the ncWantNative block\'s comment, its test, the load-time clean-up, the Settings row\'s setter); build 756 dbgTC (the debug panel tab setting and Open debug panel row only send fire-and-forget messages through it, no branch on it at load: no PLAY path or client load depends on it); build 723 NATIVE_SHELL and the service worker register guard (no service worker in the shells); DIAG-1 nativeDiag (3) and the tStart report line; window.thunderCore: PC7 IOAPI (the Electron helper path is for Electron only: the desktop shell has thunderDesktop.io too); the loader comment, srGuess, updCore (options, get, comment), the call site');
  assert.equal((src.match(/aset\.core === 'native'/g) || []).length, 8, "aset.core === 'native': build 757 (ncWantNative's browser branch, its comment, the load-time clean-up, the row's getter for a browser pick; the getter's Android clause went); DIAG-1 nativeDiag, nativeWhyShow, the tStart report line; srGuess, updCore's getter, the call site");
  assert.ok(/else if \(!\(window\.thunderCore \|\| aset\.core === 'native'\)\)\{ const AC = /.test(SRGUESS), 'branch 2');
  // the PC3 branches say what they are: tStart's is the first thing after the render prep and before the first PLAY's audio warm-up (rtInit)
  const ts = src.slice(src.indexOf('function tStart(mode, o){'), src.indexOf('function tStart(mode, o){') + 6000);
  assert.ok(ts.indexOf("if (NCON() && NC().can(mode, o)){ NC().start(mode, o); return; }") > 0 && ts.indexOf("if (NCON() && NC().can(mode, o))") < ts.indexOf('rtInit()'), 'the native branch comes before rtInit() (no AudioContext for a native PLAY)');
  assert.ok(/function saveSong\(\)\{[^\n]*try \{ if \(NCON\(\)\) NC\(\)\.edit\(\); \} catch\(e\)\{(?: tpLog\('[^']*', e\); )?\}/.test(src), 'saveSong publishes through the client, after coreSong');
  assert.ok(/const corePost = \(m, tr\) => \{ if \(tp\.nc\) return NC\(\)\.legacy\(m\); try \{ core\.node\.port/.test(src), 'corePost: the JS core body is unchanged behind the tp.nc line');
});
test('(b) PC4: the four live-edit branches (mfSet, the OUT bar drag, pdcSet, param) are one guarded line each, and the host gives the client its three hooks', () => {
  assert.ok(/function mfSet\(t, v\)\{[^\n]*if \(rt\) rt\.pl\.applyMix\(\); try \{ if \(NCON\(\)\) NC\(\)\.edit\(\); \} catch\(e\)\{\}/.test(src), 'mfSet: after the old line, in a try');
  assert.ok(/  S\.mout = v; moApply\(\); try \{ if \(NCON\(\)\) NC\(\)\.edit\(\); \} catch\(e\)\{\} draw\(\); moToast\(\);/.test(src), 'the master OUT bar drag (moApply itself is untouched)');
  assert.ok(/function pdcSet\(v\)\{[^\n]*asetSave\(\); moFxAt = -1e9; try \{ if \(NCON\(\)\) NC\(\)\.edit\(\); \} catch\(e\)\{\}\n/.test(src), 'pdcSet');
  assert.ok(/\n    if \(NCON\(\)\) NC\(\)\.chainParam\(id, name, value\);[^\n]*\n    if \(!rt \|\| !rt\.pl\) return;/.test(src), 'thunderChains.param: after the patch update, before the rt guard (branch 13)');
  assert.equal((src.match(/\.chainParam\(/g) || []).length, 2, 'param, and params (macros M3)'); assert.equal((src.match(/NC\(\)\.edit\(\)/g) || []).length, 4, 'saveSong, mfSet, moApply, pdcSet');
});
test('(b) __thunderClient appears only inside the loader block; thunder-core-client.js only in comments and loadClient\'s one src line', () => {
  const lines = src.split('\n'), start = lines.findIndex(l => l.startsWith('/* NATIVE CORE CLIENT (PC1')), endIdx = lines.findIndex((l, i) => i > start && l.includes('document.head.appendChild(s); };'));
  assert.ok(start > 0 && endIdx > start);
  lines.forEach((l, i) => {
    if (l.includes('__thunderClient')) assert.ok(i >= start && i <= endIdx, 'line ' + (i + 1) + ' mentions __thunderClient outside the loader: ' + l.slice(0, 80));
    if (l.includes('thunder-core-client.js')) assert.ok(/^\/\*/.test(l) || /^\s*s\.src = 'thunder-core-client\.js\?v=60';/.test(l) || /^\s*s\.onerror/.test(l), 'line ' + (i + 1) + ' names the client file: ' + l.slice(0, 80));
  });
  assert.equal(lines.filter(l => /^\s*s\.src = /.test(l) && l.includes('thunder-core-client.js')).length, 1);
});
test('(b) the call site is guarded by the switch and the shell, and is the only call; the loader makes one script element', () => {
  assert.equal(CALL.split(';')[0], "window.__ncBoot = () => { if (window.thunderCore || aset.core === 'native') loadClient()");
  assert.equal((src.match(/\bloadClient\(\)/g) || []).length, 1);
  assert.equal((LOADER.match(/createElement\(/g) || []).length, 1);
});
test('(b) nothing the generated cores read changed: make-core --check passes', () => {
  const r = require('child_process').spawnSync(process.execPath, ['tools/make-core.mjs', '--check'], { cwd: require('path').resolve(__dirname, '..') });
  assert.equal(r.status, 0, String(r.stdout) + String(r.stderr));
});

// ---- (c) nothing is loaded with the switch off --------------------------------------------------------------------------------------
test('(c) switch off, no thunderCore: the call site does not call loadClient; no script element, no fetch', () => {
  const sb = rig(); let called = 0; run(sb, LOADER);
  sb.loadClient = () => { called++; };   // a spy in front of the real one
  run(sb, CALL + ';'); assert.equal(called, 0);
  const real = rig(); run(real, LOADER + CALL + ';');
  assert.equal(real.__log.creates.length, 0); assert.equal(real.__log.appended.length, 0); assert.equal(real.__log.fetches, 0);
});
test('(c) with the shell or the native pick the loader makes one script for the client file, and not a second time', () => {
  for (const o of [{ thunderCore: {} }, { core: 'native' }]) {
    const sb = rig(o); run(sb, LOADER + CALL + ';'); assert.equal(sb.__log.creates.join(), 'script');
    assert.equal(sb.__log.scripts[0].src, 'thunder-core-client.js?v=60'); assert.equal(sb.__log.appended.length, 1);
    sb.__thunderClient = {}; run(sb, 'loadClient()'); assert.equal(sb.__log.creates.length, 1, 'already loaded: nothing more');
  }
});
test('(c) a load error leaves the page as it was: onerror only logs', () => {
  const sb = rig({ core: 'native' }); run(sb, LOADER + CALL + ';'); sb.__log.scripts[0].onerror();
  assert.equal(run(sb, 'NCON()'), false); assert.match(sb.__log.tp.join('|'), /did not load/);
});

// ---- the client file and sw.js --------------------------------------------------------------------------------------------------
function clientRig(thunderCore, hostExtra = {}) {
  const sb = { window: null, Promise, Error, JSON, Object, Array, isFinite, setTimeout, clearTimeout, setInterval, clearInterval }; sb.window = sb; if (thunderCore) sb.thunderCore = thunderCore;
  vm.createContext(sb); vm.runInContext(H.read('thunder-core-client.js'), sb, { filename: 'thunder-core-client.js' });
  const host = Object.assign({ tpLog: (...a) => (sb.__tp = sb.__tp || []).push(a.join(' ')), build: () => 678, prerender: () => { sb.__pre = (sb.__pre || 0) + 1; } }, hostExtra);
  return { sb, host };
}
const fakeCore = reply => { const sent = []; return { sent, ask: (m) => { sent.push(m); return reply instanceof Error ? Promise.reject(reply) : Promise.resolve(reply); } }; };
test('client: hello handshake turns it on only for v 1 + caps.nativeAudio + a sample rate, then re-renders pads once', async () => {
  const tc = fakeCore({ t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true }, sr: 44100, outLat: 256, host: 'android' }); const { sb, host } = clientRig(tc);
  assert.equal(sb.__thunderClient.on, false); assert.equal(await sb.__thunderClient.attach(host), true);
  assert.equal(JSON.stringify(tc.sent), JSON.stringify([{ t: 'hello', v: 1, live: true, app: 678 }])); assert.equal(sb.__thunderClient.on, true); assert.equal(sb.__thunderClient.sr, 44100); assert.equal(sb.__pre, 1);
  sb.__thunderClient.detach(); assert.equal(sb.__thunderClient.on, false);
});
test('client: every failure leaves it off and the page untouched', async () => {
  const cases = [[null, 'no window.thunderCore'], [fakeCore({ v: 2, caps: { nativeAudio: true }, sr: 48000 }), 'bridge version'], [fakeCore({ v: 1, caps: { nativeAudio: false }, sr: 48000 }), 'no native audio'],
    [fakeCore({ v: 1, caps: { nativeAudio: true } }), 'no sample rate'], [fakeCore(new Error('ask timeout')), 'hello failed'], [fakeCore(null), 'empty']];
  for (const [tc, why] of cases) { const { sb, host } = clientRig(tc); assert.equal(await sb.__thunderClient.attach(host), false); assert.equal(sb.__thunderClient.on, false); assert.match(sb.__thunderClient.reason, new RegExp(why)); assert.equal(sb.__pre, undefined); }
});
test('client: defines only window.__thunderClient, and loading it twice keeps the first', () => {
  const { sb } = clientRig(null); const first = sb.__thunderClient; vm.runInContext(H.read('thunder-core-client.js'), sb); assert.equal(sb.__thunderClient, first);
  assert.deepEqual(Object.keys(sb).filter(k => !['window', 'Promise', 'Error', 'JSON', 'Object', 'Array', 'isFinite', 'setTimeout', 'clearTimeout', 'setInterval', 'clearInterval'].includes(k)), ['__thunderClient']);
});
test('sw.js: the client is an OPTIONAL entry (a missing file cannot fail the install), the file exists, and BUILD matches the cache', () => {
  const fs = require('fs'), path = require('path');
  const opt = (sw.match(/const OPTIONAL = \[([^\]]*)\]/) || [])[1] || '', files = (sw.match(/const FILES = \[[\s\S]*?\];/) || [])[0] || '';
  assert.ok(opt.includes("'./thunder-core-client.js?v=60'")); assert.ok(!files.includes('thunder-core-client.js'));
  assert.ok(fs.existsSync(path.resolve(__dirname, '..', 'thunder-core-client.js')));
  assert.ok(src.includes("s.src = 'thunder-core-client.js?v=60'"), 'the page and the service worker name the same URL');
  const b = src.match(/const BUILD = (\d+);/)[1]; assert.ok(sw.includes("'thunderplus-v" + b + "'"));
});
test('build 723: the web path still reaches the native begin() only through NCON() && can(); the service worker lines are guarded by the shell test', () => {
  assert.ok(src.includes("if (NCON() && NC().can(mode, o)){ NC().start(mode, o); return; }"), 'tStart: the native branch is the first thing after prerender');
  assert.equal((src.match(/host\.begin|begin:\(mode, o, seq\)/g) || []).length, 1, 'one begin(), the native host\'s');
  assert.ok(/navigator\.serviceWorker\.register\('sw\.js'\)/.test(src) && src.includes("location.protocol === 'https:' && !(window.thunderCore || window.thunderDesktop || location.hostname === 'appassets.androidplatform.net')"));
});
