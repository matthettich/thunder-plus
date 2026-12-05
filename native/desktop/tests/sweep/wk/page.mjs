// H9: a Playwright-shaped `page` over the Mac shell's sweep folder (link.mjs), just enough of the API for tests/sweep/layout.mjs and keys.mjs (and the probes beside this file):
//   evaluate, waitForFunction, waitForTimeout, locator(sel, {hasText}).first() / isVisible / click, click, screenshot, keyboard.press / type, goto, reload, setViewportSize, on('pageerror' | 'console').
// Keys and clicks are DOM events made by script by default (deterministic; no defaults like Tab focus or button activation except the few emulated below). With TPD_KEYS=native / TPD_MOUSE=native they
// are real NSEvents sent by the shell (the Option dead keys, the key / code WebKit derives from a keyboard, real pointer events). Page errors and console errors come from a hook the driver injects (INJECT).
import path from 'path';
import { parse, domKey, nsKey } from './keymap.mjs';

export const INJECT = `(() => { if (window.__sweepLog) return; const L = window.__sweepLog = [], push = (t, m) => { if (L.length < 300) L.push([t, String(m).slice(0, 600)]); };
  addEventListener('error', e => { if (e.target && e.target !== window) return; push('pageerror', (e.message || 'error') + ' @' + String(e.filename || '').split('/').pop() + ':' + e.lineno); }, true);
  addEventListener('unhandledrejection', e => push('pageerror', 'unhandledrejection: ' + ((e.reason && e.reason.message) || e.reason)));
  // WebKit writes a color-mix() result as color(srgb r g b), Chrome as rgb(): the sweep's contrast check reads the first three numbers as 0..255. getComputedStyle's color and backgroundColor are therefore answered as rgb() here (the driver's reads only;
  // the app itself copes with both: fxSkinRgb), a Proxy because WebKit's CSSStyleDeclaration keeps those properties off its prototype.
  try { const fix = v => { const m = /^color\\(srgb ([-\\d.e]+) ([-\\d.e]+) ([-\\d.e]+)(?: \\/ ([-\\d.e]+))?\\)$/.exec(v); if (!m) return v; const c = i => Math.round(Math.max(0, Math.min(1, +m[i])) * 255); return m[4] !== undefined && +m[4] < 1 ? 'rgba(' + c(1) + ', ' + c(2) + ', ' + c(3) + ', ' + m[4] + ')' : 'rgb(' + c(1) + ', ' + c(2) + ', ' + c(3) + ')'; };
    const gcs = window.getComputedStyle; if (!window.__gcsPatched) { window.__gcsPatched = 1; window.getComputedStyle = function () { const cs = gcs.apply(this, arguments); return new Proxy(cs, { get(t, p) { const v = Reflect.get(t, p, t); if (p === 'color' || p === 'backgroundColor') return fix(v); return typeof v === 'function' ? v.bind(t) : v; } }); }; } } catch (_) {}
  // keys.mjs counts showSaveFilePicker / showOpenFilePicker calls in window.__picks; the shell's page asks the native dialogs through thunderDesktop.files instead (the Chrome sweep has no thunderDesktop): count those too
  try { const f = window.thunderDesktop && window.thunderDesktop.files; if (f) for (const k of ['open', 'saveAs', 'save', 'outPick']) { const o = f[k]; if (typeof o === 'function') f[k] = function () { window.__picks = (window.__picks || 0) + 1; return o.apply(this, arguments); }; } } catch (_) {}
  for (const k of ['error', 'warn']) { const o = console[k]; console[k] = function (...a) { try { push(k === 'warn' ? 'warning' : 'error', a.map(x => typeof x === 'string' ? x : (x && x.message) || String(JSON.stringify(x))).join(' ')); } catch (_) {} return o.apply(this, a); }; }
})();`;

const fill = (tpl, o) => { const j = JSON.stringify(o); return tpl.replace('__ARG__', () => j); };   // (a function replacer: a `$&` inside the JSON is not a pattern)
const sleep = ms => new Promise(r => setTimeout(r, ms));
const wrap = body => `try { const __v = await (async () => { ${body} })(); return JSON.stringify({ ok: true, v: __v === undefined ? null : __v, log: (window.__sweepLog || []).splice(0) }); }
catch (e) { return JSON.stringify({ ok: false, err: ((e && e.message) || String(e)) + ' :: ' + String((e && e.stack) || '').split('\\n').slice(0, 3).join(' | '), log: (window.__sweepLog || []).splice(0) }); }`;

// the page-side key dispatcher (a string: it runs in the page). P = { mods: ['ctrl', ...], code, key, keyCode }.
const KEY_JS = `const P = __ARG__, t0 = document.activeElement || document.body;
  const F = m => ({ shiftKey: m.has('shift'), ctrlKey: m.has('ctrl'), altKey: m.has('alt'), metaKey: m.has('meta') });
  const ev = (type, o, m, tgt) => { const e = new KeyboardEvent(type, Object.assign({ bubbles: true, cancelable: true, composed: true, view: window, key: o.key, code: o.code, keyCode: o.keyCode, which: o.keyCode, location: o.location || 0 }, F(m))); (tgt || document.activeElement || document.body).dispatchEvent(e); return e; };
  const MOD = { ctrl: ['Control', 'ControlLeft', 17], alt: ['Alt', 'AltLeft', 18], shift: ['Shift', 'ShiftLeft', 16], meta: ['Meta', 'MetaLeft', 91] };
  const held = new Set(); const order = ['ctrl', 'alt', 'shift', 'meta'].filter(x => P.mods.includes(x));
  for (const m of order) { held.add(m); ev('keydown', { key: MOD[m][0], code: MOD[m][1], keyCode: MOD[m][2], location: 1 }, held); }
  const kd = ev('keydown', P, held);
  const printable = P.key.length === 1 && !held.has('ctrl') && !held.has('alt') && !held.has('meta');
  if (!kd.defaultPrevented) {
    const el = document.activeElement || document.body;
    if (printable) { const kp = ev('keypress', { key: P.key, code: P.code, keyCode: P.key.charCodeAt(0) }, held);
      if (!kp.defaultPrevented && (el.matches && el.matches('input:not([type=checkbox]):not([type=radio]):not([type=range]):not([type=button]), textarea, [contenteditable=""], [contenteditable=true]'))) document.execCommand('insertText', false, P.key); }
    else if (P.code === 'Enter' && el.matches && el.matches('button, a[href], summary, input[type=button], input[type=checkbox]')) el.click();
    else if (P.code === 'Tab') { const f = [...document.querySelectorAll('a[href], button:not([disabled]), input:not([disabled]), select, textarea, [tabindex]:not([tabindex="-1"])')].filter(x => x.getClientRects().length); const i = f.indexOf(el), n = f[(i + (held.has('shift') ? -1 : 1) + f.length) % f.length]; if (n) n.focus(); }
  }
  const ku = ev('keyup', P, held);
  if (!ku.defaultPrevented && P.code === 'Space') { const el = document.activeElement; if (el && el.matches && el.matches('button, input[type=button], input[type=checkbox]')) el.click(); }
  for (const m of order.reverse()) { held.delete(m); ev('keyup', { key: MOD[m][0], code: MOD[m][1], keyCode: MOD[m][2], location: 1 }, held); }
  return 1;`;

// resolves a { sel, ht: {s, f} | null, nth } locator in the page; the element's centre after scrolling it into view
const FIND_JS = `const Q = __ARG__; let els = [...document.querySelectorAll(Q.sel)]; if (Q.ht) { const re = new RegExp(Q.ht.s, Q.ht.f); els = els.filter(e => re.test(e.textContent || '')); }
  const el = els[Q.nth || 0]; if (!el) return null;
  const vis = e => { const r = e.getBoundingClientRect(), s = getComputedStyle(e); return r.width > 0 && r.height > 0 && s.visibility !== 'hidden' && s.display !== 'none'; };`;
const CLICK_JS = FIND_JS + `
  if (Q.op === 'visible') return vis(el); if (Q.op === 'count') return els.length;
  if (!vis(el)) throw new Error('element not visible: ' + Q.sel);
  el.scrollIntoView({ block: 'center', inline: 'center' }); const r = el.getBoundingClientRect(), x = r.left + r.width / 2, y = r.top + r.height / 2;
  if (Q.op === 'point') return { x, y };
  const tgt = document.elementFromPoint(x, y) || el, o = (b, extra) => Object.assign({ bubbles: true, cancelable: true, composed: true, view: window, clientX: x, clientY: y, screenX: x, screenY: y, button: 0, buttons: b }, extra);
  const P = (type, b) => tgt.dispatchEvent(new PointerEvent(type, o(b, { pointerId: 1, pointerType: 'mouse', isPrimary: true, width: 1, height: 1, pressure: b ? 0.5 : 0 }))), M = (type, b) => tgt.dispatchEvent(new MouseEvent(type, o(b, { detail: type === 'click' ? 1 : 0 })));
  P('pointerover', 0); P('pointerenter', 0); M('mouseover', 0); M('mouseenter', 0); P('pointermove', 0); M('mousemove', 0);
  P('pointerdown', 1); const md = M('mousedown', 1);
  if (md) { const f = tgt.closest('button, a[href], input, select, textarea, [tabindex]'); if (f && f.focus) f.focus(); else if (document.activeElement && document.activeElement !== document.body) document.activeElement.blur(); }
  P('pointerup', 0); M('mouseup', 0); M('click', 0); return 1;`;

// a mouse click at viewport coordinates, as events made by script (the real NSEvent path is TPD_MOUSE=native)
const MOUSE_JS = `const Q = __ARG__, tgt = document.elementFromPoint(Q.x, Q.y) || document.body, bm = Q.b === 2 ? 2 : 1;
  const o = (b, extra) => Object.assign({ bubbles: true, cancelable: true, composed: true, view: window, clientX: Q.x, clientY: Q.y, screenX: Q.x, screenY: Q.y, button: Q.b || 0, buttons: b }, extra);
  const P = (type, b) => tgt.dispatchEvent(new PointerEvent(type, o(b, { pointerId: 1, pointerType: 'mouse', isPrimary: true, width: 1, height: 1, pressure: b ? 0.5 : 0 }))), M = (type, b, d) => tgt.dispatchEvent(new MouseEvent(type, o(b, { detail: d || 0 })));
  P('pointerover', 0); M('mouseover', 0); P('pointermove', 0); M('mousemove', 0);
  if (Q.op === 'click') { P('pointerdown', bm); const md = M('mousedown', bm, 1);
    if (md && Q.b !== 2) { const f = tgt.closest('button, a[href], input, select, textarea, [tabindex]'); if (f && f.focus) f.focus(); else if (document.activeElement && document.activeElement !== document.body) document.activeElement.blur(); }
    if (Q.b === 2) M('contextmenu', bm); P('pointerup', 0); M('mouseup', 0, 1); if (Q.b !== 2) M('click', 0, 1); }
  return 1;`;

export class WkPage {
  constructor(link) { this.link = link; this.h = {}; this.mouse = { click: (x, y, o) => this._mouseClick(x, y, o), move: (x, y) => this._mouseMove(x, y) }; this.want = { width: 0, height: 0 }; this.keyboard = { press: s => this._press(s), type: (t, o) => this._type(t, o) }; this.keysNative = process.env.TPD_KEYS === 'native'; this.mouseNative = process.env.TPD_MOUSE === 'native'; }
  on(evt, fn) { (this.h[evt] = this.h[evt] || []).push(fn); }
  _log(log) { for (const [type, text] of log || []) { if (type === 'pageerror') for (const f of this.h.pageerror || []) f(new Error(text)); else for (const f of this.h.console || []) f({ type: () => type, text: () => text }); } }
  async _eval(body, timeout) {
    const raw = await this.link.call('eval', { js: wrap(body) }, timeout);
    const a = JSON.parse(raw); this._log(a.log);
    if (!a.ok) throw new Error(a.err.slice(0, 400));
    return a.v;
  }
  async evaluate(fn, arg, timeout) {
    const src = typeof fn === 'function' ? `const __f = ${fn.toString()}; return await __f(${arg === undefined ? '' : JSON.stringify(arg)});` : `return await (${fn});`;
    return this._eval(src, timeout);
  }
  async waitForFunction(fn, arg, { timeout = 30000 } = {}) {
    const t0 = Date.now();
    for (;;) { const v = await this.evaluate(fn, arg, 10000).catch(() => null); if (v) return v; if (Date.now() - t0 > timeout) throw new Error('waitForFunction timed out'); await sleep(100); }
  }
  async waitForTimeout(ms) { await sleep(ms); await this._eval('return 1;', 10000).catch(() => {}); }   // (the answer also carries the page's log)
  locator(sel, o = {}) { return new WkLocator(this, { sel, ht: o.hasText instanceof RegExp ? { s: o.hasText.source, f: o.hasText.flags } : typeof o.hasText === 'string' ? { s: o.hasText.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'), f: 'i' } : null, nth: 0 }); }   // (a string hasText is a case-insensitive substring, as in Playwright)
  click(sel) { return this.locator(sel).first().click(); }
  async screenshot({ path: file }) { await this.link.call('snapshot', { path: path.resolve(file) }); }
  async goto(url) {
    const u = url.replace(/^https?:\/\/[^/]+\//, 'app://thunder/');
    await this.link.call('nav', { url: u }, 90000);
  }
  async reload() { await this.link.call('reload', {}, 90000); }
  async setViewportSize({ width, height }) {
    this.want = { width, height };
    const r = JSON.parse(await this.link.call('size', { w: width, h: height }));
    this.actual = r;
    return r;
  }
  async _press(spec) {
    const { code, mods } = parse(spec), shift = mods.has('shift');
    if (this.keysNative) {
      const { kc, chars, charsIm } = nsKey(code, mods), m = [...mods];
      await this.link.call('key', { down: true, kc, chars, charsIm, mods: m }); await this.link.call('key', { down: false, kc, chars, charsIm, mods: m });
      await this._eval('return 1;', 10000).catch(() => {}); return;
    }
    const k = domKey(code, shift);
    await this._eval(fill(KEY_JS, { mods: [...mods], code, key: k.key, keyCode: k.keyCode }));
  }
  async _mouseMove(x, y) { if (this.mouseNative) await this.link.call('mouse', { t: 'move', x, y }); else await this._eval(fill(MOUSE_JS, { x, y, op: 'move' })); }
  async _mouseClick(x, y, { button = 'left', clickCount = 1 } = {}) {
    const b = button === 'right' ? 2 : 0;
    if (this.mouseNative) { await this.link.call('mouse', { t: 'move', x, y }); await this.link.call('mouse', { t: 'down', x, y, button: b, clicks: 1 }); await this.link.call('mouse', { t: 'up', x, y, button: b, clicks: 1 }); await sleep(30); return; }
    await this._eval(fill(MOUSE_JS, { x, y, op: 'click', b }));
  }
  async _type(text, { delay = 0 } = {}) {
    for (const ch of text) {
      let code, shift = false;
      if (/[a-z]/.test(ch)) code = 'Key' + ch.toUpperCase(); else if (/[A-Z]/.test(ch)) { code = 'Key' + ch; shift = true; } else if (/\d/.test(ch)) code = 'Digit' + ch; else if (ch === ' ') code = 'Space';
      else throw new Error('keyboard.type: no key for ' + JSON.stringify(ch));
      await this._press((shift ? 'Shift+' : '') + code); if (delay) await sleep(delay);
    }
  }
}

class WkLocator {
  constructor(page, q) { this.page = page; this.q = q; }
  first() { return new WkLocator(this.page, { ...this.q, nth: 0 }); }
  async isVisible() { return !!(await this.page._eval(fill(CLICK_JS, { ...this.q, op: 'visible' })).catch(() => false)); }
  async count() { return (await this.page._eval(fill(CLICK_JS, { ...this.q, op: 'count' }))) || 0; }
  async click({ timeout = 5000 } = {}) {
    const t0 = Date.now();
    if (this.page.mouseNative) {
      for (;;) { try { const p = await this.page._eval(fill(CLICK_JS, { ...this.q, op: 'point' })); if (!p) throw new Error('no element: ' + this.q.sel);
        await this.page.link.call('mouse', { t: 'move', x: p.x, y: p.y }); await this.page.link.call('mouse', { t: 'down', x: p.x, y: p.y, button: 0, clicks: 1 }); await this.page.link.call('mouse', { t: 'up', x: p.x, y: p.y, button: 0, clicks: 1 }); await sleep(30); return; }
        catch (e) { if (Date.now() - t0 > timeout) throw e; await sleep(100); } }
    }
    for (;;) { try { const r = await this.page._eval(fill(CLICK_JS, { ...this.q, op: 'click' })); if (r) return; throw new Error('no element: ' + this.q.sel); } catch (e) { if (Date.now() - t0 > timeout) throw e; await sleep(100); } }
  }
}
