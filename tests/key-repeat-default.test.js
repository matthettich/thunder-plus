// A HELD KEY MUST NOT REACH THE BROWSER (audit U4). The app acts once, on the first keydown; every auto-repeat of a key it
// uses is still cancelled, or a held F5 reloads the app. The Synth page's handler and the waves / chains frames' handlers are
// cut out and run in Node; the real page run is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (text, re, what) => { const m = text.match(re); assert.ok(m, 'could not find ' + what + ': the code moved, this test needs updating'); return m[0]; };

// a context in which any app function is a logger
function ctx(base) {
  const log = [], fn = name => (...a) => { log.push(name); };
  const c = Object.assign({ log }, base);
  for (const n of ['presetStep', 'play', 'tStart', 'tStop', 'tStopUser', 'setView', 'go', 'arrKeyToggle', 'setSheet', 'stopKey', 'setRec', 'padPress', 'select', 'setOct', 'playNote', 'holdNote', 'releaseNote', 'viewKey', 'setMode']) c[n] = c[n] || fn(n);
  return vm.createContext(c);
}
const key = (o) => { const e = Object.assign({ key: '', code: '', repeat: false, altKey: false, ctrlKey: false, metaKey: false, shiftKey: false, defaultPrevented: false, target: { matches: () => false, closest: () => null } }, o);
  e.preventDefault = () => { e.defaultPrevented = true; }; e.stopPropagation = () => {}; return e; };

function synth(view = 'synth') {
  let h; const code = cut(src, /document\.addEventListener\('keydown', e => \{\n  if \(view === 'tracker'[\s\S]*?\n\}\);\n\nconst keyHeld/, 'the Synth keydown handler').replace(/\n\nconst keyHeld$/, '');
  const c = ctx({ document: { addEventListener: (t, f) => { h = f; }, body: { classList: { contains: () => false } } }, view, typing: () => false, soloMuteKey: () => false, pbOpen: false, tp: { on: false }, cur: 0, rec: { on: false },
    PAGEK: { F2: 'phrase', F3: 'mixer', F4: 'inst' }, VIEWS: ['a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'], songRow: () => 0, nslots: () => 8, padEls: [], kOct: 4, ROOT: 0, scaleKey: n => n, isSyn: () => false, pianoOf: e => e.code === 'KeyZ' ? 0 : undefined, keyHeld: new Map() });
  vm.runInContext(code, c);
  return { log: c.log, press: o => { const e = key(o); h(e); return e; } };
}

const SYNTH_KEYS = [
  ...[2, 3, 4, 5, 6, 7, 8, 9].map(n => ['F' + n, { key: 'F' + n, code: 'F' + n }]),
  ['Space', { key: ' ', code: 'Space' }], ['Shift+Space', { key: ' ', code: 'Space', shiftKey: true }],
  ['Ctrl+Right', { key: 'ArrowRight', ctrlKey: true }], ['Cmd+Left', { key: 'ArrowLeft', metaKey: true }],
  ['Alt+3', { code: 'Digit3', altKey: true }], ['Alt+A', { code: 'KeyA', altKey: true }], ['Alt+S', { code: 'KeyS', altKey: true }],
  ['Shift+2', { code: 'Digit2', shiftKey: true }], ['Right', { key: 'ArrowRight' }], ['octave', { key: '=', code: 'Equal' }], ['a note', { key: 'z', code: 'KeyZ' }],
];
for (const [name, k] of SYNTH_KEYS)
  test('Synth page: a held ' + name + ' acts once and every repeat is cancelled', () => {
    const s = synth(); assert.equal(s.press(k).defaultPrevented, true, 'first press');
    const n = s.log.length; assert.ok(n > 0, 'the first press acts');
    assert.equal(s.press({ ...k, repeat: true }).defaultPrevented, true, 'repeat'); assert.equal(s.log.length, n, 'the repeat does nothing');
  });
test('Synth page: a key it does not use keeps its browser default, held or not; on the tracker it is left to the tracker', () => {
  assert.equal(synth().press({ key: 'F12', code: 'F12', repeat: true }).defaultPrevented, false);
  assert.equal(synth().press({ key: 'Tab', code: 'Tab', repeat: true }).defaultPrevented, false);
  assert.equal(synth('tracker').press({ key: 'F5', code: 'F5', repeat: true }).defaultPrevented, false);
});

test('Alt+8 / 9 / ` (waves, chains, back): a held key is cancelled and switches once', () => {
  let h; const c = ctx({ document: { addEventListener: (t, f) => { h = f; } }, view: 'synth', typing: () => false });
  vm.runInContext(cut(src, /document\.addEventListener\('keydown', e => \{\n  if \(!e\.altKey \|\| e\.ctrlKey[\s\S]*?\n\}, true\);/, 'the view keys'), c);
  const e = key({ code: 'Digit8', altKey: true, repeat: true }); h(e); assert.equal(e.defaultPrevented, true); assert.deepEqual(c.log, []);
});

// The waves and chains screens are frames: their handlers have the keys there, and pass the app's on.
for (const ed of ['waves', 'chains']) {
  const page = H.read(ed + '/index.html');
  const run = (re, what, extra) => {
    let h; const sent = [];
    const c = ctx(Object.assign({ window: { addEventListener: (t, f) => { h = f; } }, document: { querySelector: () => null, getElementById: () => null }, EMBED: true, typing: () => false,
      TW: { appKey: k => { sent.push(k.key); return true; }, viewKey: () => sent.push('view') }, letterKey: e => e.code.slice(3).toLowerCase(), playMode: false,
      learn: null, fileMenu: { hidden: true }, setMenu: { hidden: true }, ctx: { hidden: true } }, extra));
    vm.runInContext(cut(page, re, what), c);
    return { sent, log: c.log, press: o => { const e = key(o); h(e); return e; } };
  };
  test(ed + ' screen: a held app key (F-keys, Ctrl+S) goes to the app once and every repeat is cancelled', () => {
    const r = run(/if \(EMBED\) window\.addEventListener\('keydown', e => \{\n  if \(!TW \|\| !TW\.appKey[\s\S]*?\n\}, true\);/, 'APP KEYS');
    for (const k of [{ key: 'F5', code: 'F5' }, { key: 'F8', code: 'F8' }, { key: 's', code: 'KeyS', ctrlKey: true }]) {
      r.press(k); const n = r.sent.length;
      assert.equal(r.press({ ...k, repeat: true }).defaultPrevented, true, k.key); assert.equal(r.sent.length, n, k.key + ': not sent again');
    }
    assert.equal(r.press({ key: 'F12', code: 'F12', repeat: true }).defaultPrevented, false);
  });
  test(ed + ' screen: held Alt+digit and Alt+E are cancelled and do not act again', () => {
    const v = run(/if \(EMBED\) window\.addEventListener\('keydown', e => \{\n  if \(!e\.altKey[\s\S]*?\n\}, true\);/, 'VIEW KEYS');
    assert.equal(v.press({ code: 'Digit8', altKey: true, repeat: true }).defaultPrevented, true); assert.deepEqual(v.sent, []);
    const m = run(/window\.addEventListener\('keydown', e => \{\n  if \(!e\.altKey \|\| e\.ctrlKey \|\| e\.metaKey \|\| e\.shiftKey \|\| letterKey\(e\) !== 'e'[\s\S]*?\n\}\);/, 'Alt+E');
    assert.equal(m.press({ code: 'KeyE', altKey: true, repeat: true }).defaultPrevented, true); assert.deepEqual(m.log, []);
  });
}
test('chains screen: a held Space plays once and does not scroll the page', () => {
  let h, plays = 0;
  const c = ctx({ window: { addEventListener: (t, f) => { h = f; }, chainsEmbed: { play: () => plays++ } }, document: { querySelector: () => null, getElementById: () => null }, EMBED: true, typing: () => false, learn: null, fileMenu: { hidden: true }, setMenu: { hidden: true }, ctx: { hidden: true } });
  vm.runInContext(cut(H.read('chains/index.html'), /window\.addEventListener\('keydown', e => \{\n  if \(!EMBED \|\| e\.key !== ' '[\s\S]*?\n\}, true\);/, 'the Space key'), c);
  h(key({ key: ' ', code: 'Space' })); const e = key({ key: ' ', code: 'Space', repeat: true }); h(e);
  assert.equal(e.defaultPrevented, true); assert.equal(plays, 1);
});

test('real page: a repeated F5 on the Synth page is cancelled and does not start the song again', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }, async () => {
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1600, height: 1000, storage: { 'thunderplus-platform-v1': 'desktop' } });
  try {
    await app(B.page, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, setView('synth'), document.activeElement && document.activeElement.blur(), 1)`);
    const out = await B.page.evaluate(() => ['F5', 'F7', 'F9'].map(k => { const e = new KeyboardEvent('keydown', { key: k, code: k, repeat: true, bubbles: true, cancelable: true }); document.body.dispatchEvent(e); return [k, e.defaultPrevented]; }));
    assert.deepEqual(out, [['F5', true], ['F7', true], ['F9', true]]);
    assert.equal(await app(B.page, `tp.on`), false, 'the repeats started nothing');
  } finally { await B.close(); }
});
