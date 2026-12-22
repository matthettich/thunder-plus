// THE WHOLE EDITOR PAGE IN NODE (build 861): runs every script of chains/index.html or waves/index.html against a small stand-in DOM, so a test can use the editor's real
// code (normalize, buildNode, pasteGraph, undo, menus) with no browser. The stand-in keeps a real element tree (parsed from the page's own markup), classes, attributes,
// listeners and simple selectors; it has no layout (every rectangle is 0 x 0) and no audio, so geometry and sound stay with the browser tests.
//   const E = editorPage('chains', {patch, embed: {...the host's thunderChains}, text: page source from elsewhere});
//   E.ev('doc.modules.length'), E.nodeEl('m1'), E.doc() (a plain copy), E.store (localStorage as an object), E.tick() (runs the timers that are due)
'use strict';
const vm = require('vm');
const { read } = require('../helpers.js'), { parse } = require('./extract.js');

const VOID = new Set('area br col embed hr img input link meta source track wbr path rect circle line polyline'.split(' '));
const dash = k => k.replace(/[A-Z]/g, c => '-' + c.toLowerCase());
class El {
  constructor(tag, page) { this.tagName = String(tag).toUpperCase(); this.localName = tag; this.kids = []; this.at = {}; this.on = {}; this.parentNode = null; this.page = page; this._text = null; this.hidden = false; this.value = ''; this.checked = false; this.disabled = false;
    const cs = new Set(); this.cs = cs; const me = this;
    this.classList = { add: (...a) => a.forEach(c => cs.add(c)), remove: (...a) => a.forEach(c => cs.delete(c)), contains: c => cs.has(c), toggle: (c, on) => { const v = on === undefined ? !cs.has(c) : !!on; v ? cs.add(c) : cs.delete(c); return v; } };
    this.style = { setProperty(k, v) { this[k] = v; }, removeProperty(k) { delete this[k]; }, getPropertyValue(k) { return this[k] || ''; } };
    this.dataset = new Proxy({}, { get: (_, k) => typeof k === 'string' ? me.at['data-' + dash(k)] : undefined, set: (_, k, v) => { me.at['data-' + dash(k)] = String(v); return true; }, has: (_, k) => ('data-' + dash(k)) in me.at });
  }
  get className() { return [...this.cs].join(' '); } set className(v) { this.cs.clear(); String(v).split(/\s+/).filter(Boolean).forEach(c => this.cs.add(c)); }
  setAttribute(k, v) { if (k === 'class') this.className = v; else { this.at[k] = String(v); if (k === 'value') this.value = String(v); if (k === 'hidden') this.hidden = true; } }
  getAttribute(k) { return k === 'class' ? this.className : k in this.at ? this.at[k] : null; } hasAttribute(k) { return k in this.at; } removeAttribute(k) { delete this.at[k]; if (k === 'hidden') this.hidden = false; }
  get id() { return this.at.id || ''; } set id(v) { this.at.id = v; }
  get children() { return this.kids.filter(k => k instanceof El); } get childNodes() { return this.kids; } get firstChild() { return this.kids[0] || null; } get lastChild() { return this.kids[this.kids.length - 1] || null; } get firstElementChild() { return this.children[0] || null; }
  get options() { return this.children; }
  get isConnected() { let e = this; while (e.parentNode) e = e.parentNode; return e === this.page.root; }
  get textContent() { return this._text != null ? this._text : this.kids.map(k => k instanceof El ? k.textContent : k.data).join(''); } set textContent(v) { for (const k of this.kids) k.parentNode = null; this.kids = []; this._text = String(v == null ? '' : v); }
  set innerHTML(v) { this.textContent = ''; this._text = null; grow(this, String(v), this.page); } get innerHTML() { return this.textContent; }
  _in(list, i) { for (let k of list) { if (k == null) continue; if (!(k instanceof El) && !(k && k.leaf)) k = { leaf: true, data: String(k) }; if (k.parentNode) { const L = k.parentNode.kids, j = L.indexOf(k); if (j >= 0) { L.splice(j, 1); if (L === this.kids && j < i) i--; } } k.parentNode = this; this.kids.splice(i++, 0, k); } if (this.kids.length) this._text = null; }
  append(...a) { this._in(a, this.kids.length); } appendChild(a) { this.append(a); return a; } prepend(...a) { this._in(a, 0); } before(...a) { this.parentNode._in(a, this.parentNode.kids.indexOf(this)); } after(...a) { if (this.parentNode) this.parentNode._in(a, this.parentNode.kids.indexOf(this) + 1); }
  insertBefore(a, b) { this._in([a], b ? this.kids.indexOf(b) : this.kids.length); return a; } replaceChildren(...a) { this.textContent = ''; this._text = null; this.append(...a); }
  replaceWith(...a) { this.after(...a); this.remove(); } remove() { if (this.parentNode) { this.parentNode.kids = this.parentNode.kids.filter(k => k !== this); this.parentNode = null; } } removeChild(a) { a.remove(); return a; }
  contains(o) { for (let e = o; e; e = e.parentNode) if (e === this) return true; return false; }
  addEventListener(t, f) { (this.on[t] = this.on[t] || []).push(f); } removeEventListener(t, f) { this.on[t] = (this.on[t] || []).filter(q => q !== f); }
  dispatchEvent(e) { this.page.fire(this, e.type, e); return true; } click() { this.page.fire(this, 'click'); }
  matches(s) { return s.split(/,(?![^(]*\))/).some(q => hit(this, q.trim())); } closest(s) { for (let e = this; e instanceof El; e = e.parentNode) if (e.matches(s)) return e; return null; }
  querySelectorAll(s) { const out = [], walk = e => { for (const k of e.children) { if (k.matches(s)) out.push(k); walk(k); } }; walk(this); return out; } querySelector(s) { return this.querySelectorAll(s)[0] || null; }
  getBoundingClientRect() { return { left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0, x: 0, y: 0 }; }
  get offsetWidth() { return 0; } get offsetHeight() { return 0; } get clientWidth() { return 0; } get clientHeight() { return 0; } get scrollWidth() { return 0; } get scrollHeight() { return 0; }
  getContext() { return new Proxy({}, { get: (t, k) => k in t ? t[k] : () => ({ addColorStop() {}, width: 0, data: [] }), set: (t, k, v) => { t[k] = v; return true; } }); }
  focus() {} blur() {} select() {} setPointerCapture() {} releasePointerCapture() {} scrollIntoView() {} setSelectionRange() {}
}
// One compound selector per step ("a .b > .c"): tag, #id, .class, [attr], [attr="v"], :not(...), :scope
function hit(el, sel) {
  const steps = sel.replace(/\s*>\s*/g, ' > ').split(/\s+(?![^[]*\])(?![^(]*\))/), one = (e, q) => {
    let ok = e instanceof El; q = q.replace(/:not\(([^)]*)\)/g, (_, n) => { if (ok && e.matches(n)) ok = false; return ''; }).replace(/\[([\w-]+)(?:="?([^"\]]*)"?)?\]/g, (_, k, v) => { if (ok && (v === undefined ? !e.hasAttribute(k) : e.getAttribute(k) !== v)) ok = false; return ''; });
    if (!ok) return false; if (/^:scope$/.test(q)) return true; if (/:/.test(q)) return false;
    const tag = /^[\w-]+/.exec(q); if (tag && tag[0].toUpperCase() !== e.tagName) return false;
    for (const [, k, n] of q.matchAll(/([.#])([\w-]+)/g)) if (k === '.' ? !e.cs.has(n) : e.id !== n) return false; return true; };
  const go = (e, i) => { if (!one(e, steps[i])) return false; if (i === 0) return true; if (steps[i - 1] === '>') return steps[i - 2] === ':scope' || go(e.parentNode, i - 2); for (let p = e.parentNode; p instanceof El; p = p.parentNode) if (go(p, i - 1)) return true; return false; };
  return go(el, steps.length - 1);
}
function grow(root, html, page) {
  const st = [root];
  for (const [, com, close, tag, attrs, self, txt] of html.matchAll(/(<!--[\s\S]*?-->|<!doctype[^>]*>)|<(\/?)([a-zA-Z][\w-]*)((?:"[^"]*"|'[^']*'|[^"'>])*?)(\/?)>|([^<]+)/gi)) {
    const top = st[st.length - 1]; if (com) continue; if (txt) { if (txt.trim()) top.append(txt); continue; }
    if (close) { const i = st.map(e => e.localName).lastIndexOf(tag.toLowerCase()); if (i > 0) st.length = i; continue; }
    const e = new El(tag.toLowerCase(), page); for (const [, k, a, b, c] of attrs.matchAll(/([\w:-]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g)) e.setAttribute(k, a ?? b ?? c ?? '');
    top.append(e); if (!self && !VOID.has(tag.toLowerCase())) st.push(e);
  }
}

function editorPage(ed, o = {}) {
  const src = o.text || read(ed + '/index.html'), page = {}, store = {}, timers = new Map(); let tid = 0, now = 1000;
  const root = page.root = new El('html', page);
  page.fire = (el, type, extra = {}) => { let stop = false; const e = Object.assign({ type, target: el, button: 0, buttons: 0, clientX: 0, clientY: 0, pointerId: 1, pointerType: 'mouse', isPrimary: true, isTrusted: false, key: '', preventDefault() {}, stopPropagation() { stop = true; }, stopImmediatePropagation() { stop = true; } }, extra);
    for (let t = el; t && !stop; t = t.parentNode) { e.currentTarget = t; for (const f of [...((t.on && t.on[type]) || [])]) f.call(t, e); } if (!stop) for (const f of [...(win.on[type] || [])]) f(e); return e; };
  grow(root, src.replace(/<script\b[\s\S]*?<\/script>|<style\b[\s\S]*?<\/style>/g, '').replace(/^[\s\S]*?<body[^>]*>/, '<head></head><body>').replace(/<\/html>\s*$/, ''), page);
  const pick = t => root.children.find(e => e.localName === t), win = { on: {} };
  const document = Object.assign(new El('#document', page), { documentElement: root, body: pick('body'), head: pick('head'), activeElement: null, hidden: false, visibilityState: 'visible', createElement: t => new El(t, page), createElementNS: (_, t) => new El(t, page),
    createTextNode: s => ({ leaf: true, data: String(s) }), createComment: () => { const e = new El('#comment', page); return e; }, getElementById: id => root.querySelector('#' + id), elementFromPoint: () => null, elementsFromPoint: () => [] });
  document.querySelectorAll = s => root.querySelectorAll(s); document.querySelector = s => root.querySelector(s);
  if (o.patch) store[ed + '.patch'] = JSON.stringify(o.patch);
  const obs = class { observe() {} unobserve() {} disconnect() {} }, never = () => new Promise(() => {});
  const g = { document, console: { log() {}, warn() {}, error() {} }, navigator: { userAgent: 'node', platform: 'Linux', maxTouchPoints: 0 }, location: { search: '', href: 'http://x/' + ed + '/index.html', pathname: '/' + ed + '/index.html', hash: '' }, innerWidth: 1400, innerHeight: 900, devicePixelRatio: 1,
    localStorage: { getItem: k => k in store ? store[k] : null, setItem: (k, v) => { store[k] = String(v); }, removeItem: k => { delete store[k]; } }, matchMedia: () => ({ matches: false, addEventListener() {}, addListener() {} }),
    setTimeout: (f, ms) => { timers.set(++tid, { f, at: now + (+ms || 0) }); return tid; }, clearTimeout: i => timers.delete(i), setInterval: () => ++tid, clearInterval() {}, requestAnimationFrame: () => ++tid, queueMicrotask, cancelAnimationFrame() {},
    performance: { now: () => now }, getComputedStyle: () => ({ getPropertyValue: () => '' }), fetch: never, AudioContext: class { constructor() { this.state = 'suspended'; this.audioWorklet = { addModule: never }; this.destination = {}; } resume() { return Promise.resolve(); } suspend() { return Promise.resolve(); } close() { return Promise.resolve(); } },
    ResizeObserver: obs, MutationObserver: obs, IntersectionObserver: obs, URL: { createObjectURL: () => 'blob:', revokeObjectURL() {} }, Blob: class {}, Event: class { constructor(t, i) { Object.assign(this, i, { type: t }); } },
    addEventListener: (t, f) => { (win.on[t] = win.on[t] || []).push(f); }, removeEventListener: (t, f) => { win.on[t] = (win.on[t] || []).filter(q => q !== f); }, dispatchEvent: e => { for (const f of win.on[e.type] || []) f(e); } };
  g.KeyboardEvent = g.PointerEvent = g.MouseEvent = g.CustomEvent = g.Event;
  g.window = g.self = g; g.parent = o.embed ? { [ed === 'chains' ? 'thunderChains' : 'thunderWaves']: o.embed } : g;
  const ctx = vm.createContext(g);
  // the plain scripts the page loads before its own (the macro files): the working tree's, only where the page asks for them
  for (const [, u] of src.matchAll(/<script src="([^"?]+\.js)[^"]*"><\/script>/g)) vm.runInContext(read(require('path').posix.join(ed, u)), ctx, { filename: u });
  for (const a of parse({ text: src, name: (o.name || (o.text ? 'other/' : '')) + ed + '/index.html' }).asts) vm.runInContext(a.src, ctx, { filename: ed + '/index.html' });
  const ev = s => vm.runInContext(s, ctx);
  return { ev, ctx, store, document, fire: page.fire, doc: () => JSON.parse(ev('JSON.stringify(doc)')), nodeEl: id => root.querySelectorAll('.node').find(e => e.dataset.id === id) || null,
    tick: (ms = 1500) => { now += ms; for (const [i, t] of [...timers].sort((a, b) => a[1].at - b[1].at)) if (t.at <= now) { timers.delete(i); t.f(); } } };
}
module.exports = { editorPage };
