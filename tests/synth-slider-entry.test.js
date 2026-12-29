// SYNTH SLIDER ENTRY (14 Nov, owner): double-click types a number into a Synth page slider; reset is Alt-click and right-click > Reset to
// default; a clicked slider takes the arrow keys (1% of the travel; Shift: a tenth of that) and keeps them from the tracker / pad list until Escape lets go.
// The code under test is cut out of index.html and run in a vm with a tiny fake DOM (no browser), as the other UI tests do.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i >= 0 && j > i, 'moved: ' + a); return src.slice(i, j); };

class El {
  constructor(tag) { this.tag = tag; this.L = {}; this.children = []; this.style = {}; this.attrs = {}; this.className = ''; this.value = ''; this.min = ''; this.max = ''; this.step = ''; this.textContent = ''; this.isConnected = true; this.focused = false;
    this.classList = { contains: c => this.className.split(' ').includes(c), add: c => { this.className += ' ' + c; } }; }
  get firstChild() { return null; } get lastChild() { return null; }
  addEventListener(t, f) { (this.L[t] = this.L[t] || []).push(f); }
  fire(t, e = {}) { e = Object.assign({ target: this, stopPropagation() { this.stopped = true; }, preventDefault() { this.prevented = true; }, altKey: false, shiftKey: false, ctrlKey: false, metaKey: false }, e); (this.L[t] || []).forEach(f => f(e)); return e; }
  append(...c) { this.children.push(...c); c.forEach(x => { if (x) x.parent = this; }); } replaceChildren(...c) { this.children = c; c.forEach(x => { x.parent = this; }); this.textContent = ''; }
  insertBefore(c) { this.children.push(c); }
  querySelector(sel) { return sel === 'input' ? this.children.find(c => c.tag === 'input') || null : null; }
  setAttribute(k, v) { this.attrs[k] = v; } getAttribute(k) { return this.attrs[k]; } hasAttribute(k) { return k in this.attrs; }
  focus() { this.focused = true; } blur() { this.focused = false; this.fire('blur'); } select() { this.selected = true; }
  matches(s) { return s === 'input[type=range]' && this.tag === 'input' && this.type === 'range'; }
  closest(s) { return this.matches(s) ? this : null; }
  dispatchEvent(ev) { return this.fire(ev.type, ev); }
}
function world(def = { l: 'Cutoff', min: 20, max: 20000, d: 1000, c: 'log', f: v => Math.round(v) + ' Hz' }, extra = '') {
  const obj = { f: 1000 }, log = { changed: 0, menu: null, focusKeys: [] };
  const docL = {};
  const c = { Math, JSON, String, Number, Array, Object, Event: class { constructor(t) { this.type = t; } }, MouseEvent: class { constructor(t) { this.type = t; } },
    console, parseFloat, isNaN, performance: { now: () => 0 }, clearTimeout() {}, setTimeout: f => 0, MODK: 'Ctrl', MACK: false,
    el: (tag, cls, txt) => { const e = new El(tag); if (cls) e.className = cls; if (txt != null) e.textContent = txt; return e; },
    setText: (e, s) => { e.textContent = String(s); }, pct: v => Math.round(v * 100) + '%', clamp: (v, a, b) => Math.max(a, Math.min(b, v)),
    changed: () => { log.changed++; }, cur: 0, rows: [], sxMenu: (x, y, t, items) => { log.menu = items; }, rowLabel: () => '', setLearn() {}, midi: {}, renderPads() {}, ccBadges() {}, midiStatus() {},
    document: { addEventListener: (t, f) => { (docL[t] = docL[t] || []).push(f); }, createElement: t => new El(t), activeElement: null },
    ctxPress: e => e.button === 2, resetClick: () => false };
  vm.createContext(c);
  const code = [cut('const toPos = (d, v)', '/* ---------- state ---------- */'), cut('/* The stored value whose readout', "const rows = [];"), cut('const rows = [];', 'function makeSeg('),
    cut('const sliderOk =', '/* ONE RULE FOR VALUE CONTROLS'), cut('function sliderSet(r, v){', '/* WHEEL (27 Oct'), cut('/* SLIDER KEYS', '/* WHEEL (27 Oct')].join('\n');
  vm.runInContext(code + '\nthis.api = {makeRow, rowParse, snapDef, fromPos, toPos, sliderNudge, sliderKey, sliderSet, rowTypeBox};', c);
  const row = c.api.makeRow(def, 'f', () => obj, { idp: 't', on: () => { log.changed++; } });
  return { c, row, obj, log, docL };
}
const R = (def, txt) => world(def).c.api.rowParse(def, txt, def.f);
const hzf = v => v < 1000 ? Math.round(v) + ' Hz' : (v / 1000).toFixed(v < 10000 ? 2 : 1) + ' kHz';
const HZ = { l: 'Cutoff', min: 20, max: 20000, d: 1000, c: 'log', f: hzf }, DB = { l: 'Level', min: -60, max: 6, d: 0 }, PC = { l: 'Mix', min: 0, max: 1, d: 0.5 }, INT = { l: 'Octave', min: -4, max: 4, d: 0, c: 'int' };

test('typed values: the unit shown or the bare number, both work', () => {
  assert.equal(R(HZ, '440'), 440); assert.equal(R(HZ, '440 Hz'), 440); assert.equal(R(HZ, '440hz'), 440); assert.equal(R(HZ, '2 kHz'), 2000); assert.equal(R(HZ, '2,5 kHz'), 2500);
  assert.equal(R(DB, '-6.0 dB'), -6); assert.equal(R(DB, '−6'), -6); assert.equal(R(DB, '+3 dB'), 3);
  assert.equal(R(PC, '35%'), 0.35); assert.equal(R(PC, '35'), 0.35); assert.equal(R(PC, '0.35'), 0.35);
  assert.equal(R({ l: 'Time', min: 0, max: 5, d: 0.1, f: v => Math.round(v * 1000) + ' ms' }, '250 ms'), 0.25);
  assert.equal(R(HZ, 'abc'), null); assert.equal(R(HZ, ''), null);
});
test('typed values are clamped to the range and snapped to the step a drag lands on', () => {
  assert.equal(R(HZ, '5'), 20); assert.equal(R(HZ, '99999'), 20000); assert.equal(R(DB, '-200'), -60); assert.equal(R(DB, '12 dB'), 6); assert.equal(R(PC, '250%'), 1);
  assert.equal(R(INT, '2.6'), 3, 'a whole-number row rounds'); assert.equal(R(INT, '9'), 4); assert.equal(R(INT, '-9'), -4);
  assert.equal(R(HZ, '440.4 Hz'), 440, 'the log curve lands on whole Hz above 10'); assert.equal(R(HZ, '55.5'), 56);
  assert.equal(R({ l: 'x', min: 0, max: 4, d: 0, c: 'half' }, '1.3'), 1.5);
});
test('number entry opens on double-click of the slider, its name and its value; it is pre-filled and selected; Enter applies through the row\'s own handler', () => {
  const w = world(), { row, obj, log } = w, d = row.def; row.refresh();
  assert.equal(row.out.textContent, '1000 Hz');
  row.inp.fire('dblclick'); assert.equal(log.changed, 0, 'a double-click no longer resets or changes anything');
  const box = row.out.children[0]; assert.ok(box && box.tag === 'input', 'the field replaces the readout'); assert.equal(box.value, '1000 Hz'); assert.ok(box.selected && box.focused);
  box.value = '2 kHz'; const ev = box.fire('keydown', { key: 'Enter' }); assert.ok(ev.stopped, 'keys typed there never reach the tracker');
  assert.equal(obj.f, 2000); assert.equal(log.changed, 1, 'one change = the same on() call a drag makes (undo, MOD, learn hang off it)'); assert.equal(row.out.textContent, '2000 Hz');
  assert.ok(row.inp.focused, 'the slider keeps the keys afterwards');
  for (const t of ['lab', 'out']) { const x = world(); x.row.refresh(); x.row[t].fire('dblclick'); assert.ok(x.row.out.children[0], t + ' double-click opens it too'); assert.equal(x.obj.f, 1000); }
});
test('Escape cancels; leaving the field unchanged cancels (no change, no undo step); an unparseable entry is dropped', () => {
  let w = world(); w.row.refresh(); w.row.inp.fire('dblclick'); let box = w.row.out.children[0]; box.value = '3000'; box.fire('keydown', { key: 'Escape' });
  assert.equal(w.obj.f, 1000); assert.equal(w.log.changed, 0); assert.equal(w.row.out.textContent, '1000 Hz');
  w = world(); w.row.refresh(); w.row.inp.fire('dblclick'); box = w.row.out.children[0]; box.blur(); assert.equal(w.log.changed, 0, 'blur without a change');
  w = world(); w.row.refresh(); w.row.inp.fire('dblclick'); box = w.row.out.children[0]; box.value = 'xyz'; box.blur(); assert.equal(w.log.changed, 0); assert.equal(w.obj.f, 1000);
  w = world(); w.row.refresh(); w.row.inp.fire('dblclick'); box = w.row.out.children[0]; box.value = '1500'; box.blur(); assert.equal(w.obj.f, 1500, 'blur with a new value applies it (as before)');
});
test('reset: a double-click no longer resets; the right-click menu\'s Reset to default and Alt-click do', () => {
  const w = world(); const { row, obj, log } = w; obj.f = 4000; row.refresh();
  row.inp.fire('dblclick'); row.lab.fire('dblclick'); row.out.fire('dblclick'); assert.equal(obj.f, 4000);
  row.r.fire('contextmenu', { clientX: 1, clientY: 1 }); const it = log.menu.find(x => x && x.l === 'Reset to default'); assert.ok(it && !it.off);
  assert.ok(log.menu.find(x => x && x.l === 'Type a value…'));
  it.f(); assert.equal(obj.f, 1000); assert.equal(log.changed, 1);
  /* Alt-click: the document's pointerdown handler on a slider */
  const x = world(); x.obj.f = 4000;
  const blk = cut("document.addEventListener('pointerdown', e => {\n  const r = sliderAt(e);", "/* ===== FILE DROP");
  const ctx = Object.assign({}, x.c, { sldReset: r => r._reset(), sliderAt: e => e.target, sliderOk: () => true, sliderTip() {}, dragMul: () => 1, addEventListener() {}, removeEventListener() {} });
  vm.createContext(ctx); vm.runInContext(blk, ctx);
  const h = x.docL.pointerdown[0]; x.row.inp._reset = x.row.inp._reset;
  h({ target: x.row.inp, button: 0, pointerType: 'mouse', altKey: true, preventDefault() {}, stopPropagation() {}, clientX: 0, clientY: 0, pointerId: 1 });
  assert.equal(x.obj.f, 1000, 'Alt-click resets'); assert.equal(x.log.changed, 1);
});
test('two-state rows (nothing to type) keep double-click on the name as reset', () => {
  const w = world({ l: 'Reverse', min: 0, max: 1, d: 0, c: 'int', f: v => v ? 'on' : 'off' }); w.obj.f = 1; w.row.r.classList.add('two'); w.row.lab.fire('dblclick'); assert.equal(w.obj.f, 0);
});
test('arrows on a focused slider: 1% of the travel, Shift a tenth of that; whole-number rows still change by one; Up / Down match; bounds hold', () => {
  const w = world(); const { row, obj, log } = w; row.refresh(); const p0 = +row.inp.value;
  let e = row.inp.fire('keydown', { key: 'ArrowRight' }); assert.ok(e.prevented && e.stopped, 'the arrow stays with the slider');
  assert.equal(+row.inp.value, p0 + 10); assert.equal(log.changed, 1, 'through the same input handler a drag uses');
  row.inp.fire('keydown', { key: 'ArrowLeft', shiftKey: true }); assert.equal(+row.inp.value, p0 + 10 - 1);
  row.inp.fire('keydown', { key: 'ArrowUp' }); assert.equal(+row.inp.value, p0 + 9 + 10);
  const wi = world(INT); wi.obj.f = 0; wi.row.refresh(); wi.row.inp.fire('keydown', { key: 'ArrowRight' }); assert.equal(wi.obj.f, 1, 'a whole-number row moves by one, not by a no-op slider step');
  wi.row.inp.fire('keydown', { key: 'ArrowLeft', shiftKey: true }); assert.equal(wi.obj.f, 0, 'Shift on a whole-number row: at least one unit back');
  const wb = world(PC); wb.obj.f = 1; wb.row.refresh(); wb.row.inp.fire('keydown', { key: 'ArrowRight' }); assert.equal(wb.obj.f, 1);
});
test('Escape on a focused slider lets go of it; Ctrl / Alt arrows are not taken', () => {
  const w = world(); w.row.inp.focused = true; const e = w.row.inp.fire('keydown', { key: 'Escape' }); assert.equal(w.row.inp.focused, false); assert.ok(e.stopped);
  const p = +w.row.inp.value; const e2 = w.row.inp.fire('keydown', { key: 'ArrowRight', ctrlKey: true }); assert.ok(!e2.prevented); assert.equal(+w.row.inp.value, p);
});
test('source pins: arrows are stopped on the slider and skipped by the Synth page\'s pad stepping; focus ring on a clicked slider; docs say the new gestures', () => {
  assert.match(src, /inp\.addEventListener\('keydown', e => sliderKey\(e, inp\)\)/);
  assert.match(src, /if \(!e\.target\.matches\('input\[type=range\]'\)\)\{ e\.preventDefault\(\); if \(rp\) return; select\(\(cur \+ step/, 'pad stepping leaves a focused slider alone');
  assert.match(src, /input\[type=range\]:focus\{outline:2px solid var\(--acc\)/);
  assert.match(src, /inp\.addEventListener\('dblclick', dbl\)/); assert.doesNotMatch(src, /inp\.addEventListener\('dblclick', reset\)/);
  assert.doesNotMatch(src.slice(0, src.indexOf('const CHANGES')), /double-click or Alt-click to reset/);
  const tracker = cut("function trackerKeyDown(e0){\n  const e = noAltGr(e0);", 'if (fileKeys(e))');
  assert.match(tracker, /typing\(e\)/);
  const rd = H.read('README.md'); assert.doesNotMatch(rd, /Double-click any slider \(or its name\) to put it back/);
});

const SW = { l: 'Time', min: 0.001, max: 5, d: 0.25, c: 'lin', f: v => (v < 1 ? Math.round(v * 1000) + ' ms' : v.toFixed(2) + ' s') };   /* stores seconds, prints ms or s by size */
const MSN = { l: 'Time', min: 20, max: 2000, d: 380, c: 'log', f: v => Math.round(v) + ' ms' };   /* stores milliseconds (the Pitch delay) */
const MSW = { l: 'Time', min: 0.1, max: 3000, d: 8, c: 'log', f: v => v < 10 ? v.toFixed(1) + ' ms' : v < 1000 ? Math.round(v) + ' ms' : (v / 1000).toFixed(2) + ' s' };   /* stores ms, switches to s by size */
const KHZ = { l: 'Freq', min: 0.02, max: 20, d: 1, c: 'lin', f: v => (v * 1000 < 1000 ? Math.round(v * 1000) + ' Hz' : v.toFixed(2) + ' kHz') };   /* stores kHz */
test('time and frequency units are converted into what the row stores (read from its own readout)', () => {
  assert.equal(R(SW, '500 ms'), 0.5); assert.equal(R(SW, '0.5 s'), 0.5); assert.equal(R(SW, '2 s'), 2); assert.equal(R(SW, '0.5'), 0.5, 'bare: the row\'s own unit');
  assert.equal(R(MSN, '500 ms'), 500); assert.equal(R(MSN, '0.5 s'), 500); assert.equal(R(MSN, '1.5 s'), 1500); assert.equal(R(MSN, '300'), 300);
  assert.equal(R(MSW, '500 ms'), 500); assert.equal(R(MSW, '0.5 s'), 500); assert.equal(R(MSW, '2 s'), 2000); assert.equal(R(MSW, '0.3 ms'), 0.3, 'the 0.1 minimum row');
  assert.equal(R(KHZ, '440 Hz'), 0.44); assert.equal(R(KHZ, '2 kHz'), 2); assert.equal(R(KHZ, '2'), 2);
  assert.equal(R(HZ, '500 ms'), 500, 'a unit that does not match the readout is a bare number'); assert.equal(R(MSN, '440 Hz'), 440);
  assert.equal(R({ l: 'x', min: 0, max: 10, d: 1, f: v => 'n' + v }, '5 ms'), 5, 'unknown unit: bare');
});
test('an explicit % on the voice Level row (-36..+6 dB) maps like the bare number: 0% = -36, 50% = -15, 100% = +6', () => {
  const L = { l: 'Level', min: -36, max: 6, d: 0, f: v => v.toFixed(1) + ' dB' };
  assert.equal(R(L, '0%'), -36); assert.equal(R(L, '50%'), -15); assert.equal(R(L, '100%'), 6); assert.equal(R(L, '50'), -15); assert.equal(R(L, '-6 dB'), -6);
  assert.equal(R(PC, '35%'), 0.35);
});
test('IME: while composing, Enter and Escape in the entry field do nothing (the keys still do not leave the field)', () => {
  const w = world(); w.row.refresh(); w.row.inp.fire('dblclick'); const box = w.row.out.children[0]; box.value = '2000';
  const e = box.fire('keydown', { key: 'Enter', isComposing: true }); assert.ok(e.stopped); assert.equal(w.obj.f, 1000); assert.ok(w.row.out.children[0] === box, 'still open');
  box.fire('keydown', { key: 'Enter' }); assert.equal(w.obj.f, 2000);
});
test('docs say two-state rows and the mod-sequence steps still reset on a double-click', () => {
  assert.match(H.read('README.md'), /two-state buttons[^.]*mod-sequence step sliders[^.]*still reset/);
  assert.match(src, /two-state buttons[^.]*mod-sequence step sliders[^.]*still reset/);
});
test('units are read through the row\'s own readout: a 2x seconds row (a 2 s sample) and a (0.05 + v*v*5) ms row (CodeRabbit on 606)', () => {
  const LS = { l: 'Loop start', min: 0, max: 1, d: 0, c: 'lin', f: v => (2 * v).toFixed(3) + ' s' };
  assert.equal(R(LS, '500 ms'), 0.25); assert.equal(R(LS, '1 s'), 0.5); assert.equal(R(LS, '0.25'), 0.25, 'bare stays the row\'s own unit');
  const CW = { l: 'Click width', min: 0, max: 1, d: 0.2, c: 'lin', f: v => (0.05 + v * v * 5).toFixed(2) + ' ms' };
  assert.equal(R(CW, '1.30 ms'), 0.5); assert.ok(R(CW, '0.05 ms') < 0.04, 'the bottom of its range'); assert.equal(R(CW, '99 ms'), 1, 'past the end: clamped');
  const down = { l: 'x', min: 0, max: 10, d: 1, c: 'lin', f: v => (10 - v) + ' s' }; assert.equal(R(down, '4 s'), 6, 'a falling readout');
  const wobble = { l: 'x', min: 0, max: 10, d: 1, c: 'lin', f: v => Math.abs(v - 5) + ' s' }; assert.equal(R(wobble, '2 s'), 2, 'not steady: bare number');
  assert.equal(R({ l: 'x', min: 0, max: 5, d: 1, c: 'lin', f: v => (v < 1 ? 'off' : v + ' s') }, '2 ms'), 1, 'a word at the bottom end: the row starts where the numbers do');
  let len = 4; const LL = { l: 'Loop', min: 0, max: 1, d: 0, c: 'lin', f: v => (len * v).toFixed(3) + ' s' };
  assert.equal(R(LL, '1 s'), 0.25); len = 2; assert.equal(R(LL, '1 s'), 0.5, 'read at the moment of typing');
});
test('a readout with the Unicode minus is read as negative; a word at an end of the range ("Open", "Off") leaves the rest invertible (CodeRabbit on 607)', () => {
  const SS = { l: 'Shift', min: -1, max: 1, d: 0, c: 'lin', f: v => (v < 0 ? '−' : v > 0 ? '+' : '') + Math.round(Math.sign(v) * v * v * 2000) + ' Hz' };
  assert.equal(R(SS, '-440 Hz'), -0.469); assert.equal(R(SS, '−440 Hz'), -0.469); assert.equal(R(SS, '+440 Hz'), 0.469);
  const hz = v => (v < 1000 ? Math.round(v) + ' Hz' : (v / 1000).toFixed(v < 10000 ? 2 : 1) + ' kHz');
  const LP = { l: 'Cutoff', min: 20, max: 20000, c: 'log', d: 20000, f: v => (v >= 19900 ? 'Open' : hz(v)) };
  assert.equal(hz(R(LP, '1 kHz')), '1.00 kHz'); assert.equal(hz(R(LP, '19 kHz')), '19.0 kHz'); assert.equal(LP.f(R(LP, '30 kHz')), 'Open', 'past the numbers: the top of the row');
  const HP = { l: 'HP cutoff', min: 20, max: 20000, c: 'log', d: 20, f: v => (v <= 20.5 ? 'Open' : hz(v)) }; assert.equal(R(HP, '200 Hz'), 200);
  assert.equal(R({ l: 'x', min: 0, max: 10, d: 1, c: 'lin', f: v => 'Off' }, '3 s'), 3, 'no number anywhere: bare');
  assert.equal(R({ l: 'x', min: 0, max: 10, d: 1, c: 'lin', f: v => (v === 0 ? 'Off' : v === 10 ? 'Max' : v + ' s') }, '3 s'), 3);
  assert.equal(R({ l: 'x', min: 0, max: 10, d: 1, c: 'lin', f: v => (v >= 3 && v <= 4 ? 'Thru' : v + ' s') }, '8 s'), 8, 'a word in the middle: bare');
});
test('SWEEP: every row in index.html whose readout prints ms / s / Hz / kHz round-trips (format, type it back, same text)', () => {
  const sc = { Math, String, Number, Array, Object, JSON, parseFloat, isNaN, isFinite, console }; vm.createContext(sc);
  for (const m of src.matchAll(/^const (\w+) = ((?:\(?\w*\)?|\(\w+(?:, \w+)*\)) => [^\n]*);$/gm)) { try { vm.runInContext(`var ${m[1]} = ${m[2]};`, sc); } catch (e) { /* a helper that needs the page */ } }
  vm.runInContext(cut('const toPos = (d, v)', '/* ---------- state ---------- */') + cut('/* The stored value whose readout', 'function rowTypeBox(') + cut('function pctBase', 'const rows = [];'), sc);
  const rows = []; for (const m of src.matchAll(/\{l:'([^']*)', min:(-?[0-9.e]+), max:(-?[0-9.e]+)[^{}]*?\bf:[^{}]*?\}/g)) { try { rows.push(vm.runInContext('(' + m[0] + ')', sc)); } catch (e) { /* a row that needs the page */ } }
  /* Cannot round-trip, and why: Filter is one slider for two filters (LP below the middle, Off, HP above), so its readout is not one steady curve and a typed Hz has no single stored value. */
  const KNOWN = new Set(['Filter']);
  const U = /(-?[0-9]*\.?[0-9]+)\s*(khz|hz|ms|s)\b/i; let withUnit = 0, checks = 0; const bad = [];
  for (const d of rows) {
    let any = false;
    for (const p of [0.1, 0.3, 0.5, 0.7, 0.9]) {
      let x, t1; try { x = sc.fromPos(d, p); t1 = String(d.f(x)); } catch (e) { continue; }
      if (!U.test(t1.replace('−', '-')) || x < d.min || x > d.max) continue;   /* (a curve that rounds below its own minimum is not a typed-value problem) */
      any = true; checks++;
      let t2; try { t2 = String(d.f(sc.rowParse(d, t1, d.f))); } catch (e) { t2 = 'ERR ' + e.message; }
      if (t2 !== t1 && !KNOWN.has(d.l)) bad.push(`${d.l} ${d.min}..${d.max}: "${t1}" came back "${t2}"`);
    }
    if (any) withUnit++;
  }
  assert.ok(withUnit > 150 && checks > 700, 'the sweep found its rows: ' + withUnit + ' rows, ' + checks + ' checks');
  assert.deepEqual(bad, []);
});
