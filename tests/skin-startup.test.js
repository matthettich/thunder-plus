// START-UP SKIN (build 746): the saved skin goes on <html> before the body, the page stays hidden (html.booting) until the app has applied the skin and
// the saved screen, with a 3 s safety; rgbOf reads WebKit's color(srgb ...); no unprefixed user-select without a -webkit- twin; the ROWS box has no fill of its own up in the folded top bar.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
test('head script: reads the saved skin, sets data-skin before <body>, adds html.booting with a 3 s removal', () => {
  const i = src.indexOf('<script>'), b = src.indexOf('<body>'), st = src.indexOf('<style>');
  assert.ok(i > 0 && i < b && i < st, 'the first script is in <head>, before the CSS and the body');
  const h = src.slice(i, src.indexOf('</script>', i));
  assert.match(h, /getItem\('thunderplus-skin-v1'\)/); assert.match(h, /setAttribute\('data-skin', k\)/); assert.match(h, /classList\.add\('booting'\)/);
  assert.match(h, /setTimeout\(function\(\)\{ de\.classList\.remove\('booting'\); \}, 3000\)/, 'safety timeout');
  assert.match(src, /html\.booting body\{visibility:hidden\}/); assert.match(src, /html\.booting\{background:var\(--bootbg/);
});
test('head script runs: skin id and base land on <html>, class added, a bad value is ignored', () => {
  const h = src.slice(src.indexOf('<script>') + 8, src.indexOf('</script>'));
  const run = store => { const attrs = {}, cls = new Set(), props = {}; let t = null;
    const de = { setAttribute: (k, v) => attrs[k] = v, style: { setProperty: (k, v) => props[k] = v }, classList: { add: c => cls.add(c), remove: c => cls.delete(c) } };
    const w = { document: { documentElement: de }, localStorage: { getItem: k => store[k] ?? null }, setTimeout: (f, ms) => { t = [f, ms]; return 1; } };
    vm.runInNewContext(h, Object.assign(w, { window: w })); return { attrs, cls, props, t }; };
  const a = run({ 'thunderplus-skin-v1': 'lineart', 'thunderplus-skinbase-v1': 'term', 'thunderplus-skinbg-v1': 'rgb(255, 255, 255)' });
  assert.equal(a.attrs['data-skin'], 'lineart'); assert.equal(a.attrs['data-skinbase'], 'term'); assert.ok(a.cls.has('booting')); assert.equal(a.props['--bootbg'], 'rgb(255, 255, 255)');
  assert.equal(a.t[1], 3000); a.t[0](); assert.ok(!a.cls.has('booting'), 'the timer removes it');
  const b = run({ 'thunderplus-skin-v1': 'x;y', 'thunderplus-skinbg-v1': 'red;}' }); assert.equal(b.attrs['data-skin'], undefined); assert.equal(b.props['--bootbg'], undefined); assert.ok(b.cls.has('booting'));
});
test('the app removes booting after applying the skin and restoring the saved view', () => {
  const v = src.indexOf("const v = localStorage.getItem(VK); if (v !== 'synth') setView("), r = src.indexOf("classList.remove('booting');   // bootDone");
  assert.ok(v > 0 && r > v, 'removal comes after the saved view is restored'); assert.ok(src.indexOf('applySkin(skin);') < r);
  assert.match(src, /localStorage\.setItem\('thunderplus-skinbg-v1', bg\)/); assert.match(src, /localStorage\.setItem\('thunderplus-skinbase-v1'/);
});
test('rgbOf accepts color(srgb r g b [/ a]) as well as rgb() / rgba() / hex', () => {
  const m = src.match(/function rgbOf\(css\)\{[\s\S]*?\n\}\n/)[0];
  const mk = v => ({ fillStyle: '', get fs() { return v; } });
  const call = str => { const ctx = { set fillStyle(x) { if (x !== '#000') this._s = str; }, get fillStyle() { return this._s || '#000'; } };
    const f = new Function('document', m + '; return rgbOf;')({ createElement: () => ({ getContext: () => ctx }) }); return f('x'); };
  assert.deepEqual(call('color(srgb 1 0.5 0)'), [255, 128, 0]); assert.deepEqual(call('color(srgb 0.2 0.4 0.6 / 0.5)'), [51, 102, 153]);
  assert.deepEqual(call('rgb(10, 20, 30)'), [10, 20, 30]); assert.deepEqual(call('rgba(10, 20, 30, 0.5)'), [10, 20, 30]); assert.deepEqual(call('#0a141e'), [10, 20, 30]);
});
test('every unprefixed user-select has a -webkit-user-select twin in the same rule (WKWebView only honours the prefixed one)', () => {
  for (const f of ['index.html', 'chains/index.html', 'waves/index.html']) {
    const s = H.read(f), bad = [];
    for (const mo of s.matchAll(/(?<![-\w])user-select:\s*(\w+)/g)) {
      const a = Math.max(s.lastIndexOf('{', mo.index), s.lastIndexOf('"', mo.index)), e = Math.min(...['}', '"'].map(c => { const x = s.indexOf(c, mo.index); return x < 0 ? 1e9 : x; }));
      if (!s.slice(a, e).includes('-webkit-user-select:' + mo[1])) bad.push(f + ': ' + s.slice(Math.max(0, mo.index - 50), mo.index + 30).replace(/\n/g, ' '));
    }
    assert.deepEqual(bad, []);
  }
});
test('folded top bar: ROWS buttons have no fill of their own (they matched the skin button fill, not the bar)', () => {
  assert.match(src, /body\.mob \.top #tRowsV, body\.mob \.top #tRowsDn, body\.mob \.top #tRowsUp\{background:transparent/);
});
test('MIDI panel: a native shell is not told "This browser"', () => {
  assert.match(src, /'thunderCore' in window \? \(natC\(\) \? 'This app has no MIDI support\.'/); assert.match(src, /: 'This browser has no MIDI support\.'\)\)/);
});
