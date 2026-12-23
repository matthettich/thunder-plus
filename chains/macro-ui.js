/* MACROS IN THE EDITOR (docs/plans/MACROS-DESIGN.md section 5, stage M3): make a macro, its box, open it, edit one or all, detach. One file for both editors, a plain
   script (global ThunderMacroUI; node tests require() it), loaded by both. What differs between them is in their own `ed` (below).

   HOW IT HOLDS A PATCH. The editor's `doc` stays one object. While the open patch has macros (MX.on):
     - doc.modules / cables / groups / notes / view are the OPEN SHEET: the patch's own, or a definition's (then the patch's own are kept in S.root).
     - an instance is a module of type 'macro:<definition id>' in doc.modules, in memory only. Its description (jacks from the ports, sliders from the knobs) is put in the
       editor's MODULES under that type, so everything that draws or reads a module by its type works for it unchanged. m._i holds what an instance has beside a module's fields.
     - inside a definition the In and Out strips are the pseudo ends '@in' and '@out': a cable from ['@in', port] to a jack is one entry of that port's `to` list.
     - S.flat is the stored patch (source and flat copy) as it was last handed on. Only ThunderMacro.pack / knob / detach write its flat part.
   ONE WAY TO THE SOUND: commit() packs the source, compares with S.flat and sends ONE batch (one 'params' when only values moved). The editor's own functions change
   doc and call MX.edit() (a commit at the end of the event), MX.commit() (now) or MX.param() (one control; a knob of an instance is one 'params').

   ed, what an editor gives (the seams): M (ThunderMacro), MODULES, format, leave (type -> name: stays outside a macro), doc(), store(), nodes, ws, bar, split, selected(),
   play(), picking() (Select is on), playBlocked(), setting(), h, toast, ask, showMenu, modName, plabel, portName, deckDesc, deckKeys, summaryKeys, namedFmt(fk), newId, srKey(m), learn(), learned(),
   voices(type) (only where modules run once per held note, which a badge then says: 'root', 'poly' or 'mono', the engine's own scope of that type), byp (false: no BYP numbers in this product), keepOrder (true: the flat lists keep their order),
   jackDown(e, jack), renderAll, syncCables, clearSel, setSel, fitAll, applyPan, paintByp, groupBox(g), kindWord, send: {param, params, op, deck}. */
(function (root) {
'use strict';
const PRE = 'macro:', IN = '@in', OUT = '@out', NEW = '+', SHEET = ['modules', 'cables', 'groups', 'notes', 'view'];
const clone = v => v === undefined ? undefined : JSON.parse(JSON.stringify(v));
const arr = v => Array.isArray(v) ? v : [];
const num = v => typeof v === 'number' && isFinite(v);
const isMac = t => typeof t === 'string' && t.startsWith(PRE);
const refOf = m => m.type.slice(PRE.length);
const isEnd = id => id === IN || id === OUT;
const ckey = c => c.from[0] + '\n' + c.from[1] + '\n' + c.to[0] + '\n' + c.to[1];
const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
const plural = (n, one, many) => n + ' ' + (n === 1 ? one : many || one + 's');

/* ── one instance: as it is stored (macro.inst, or a 'macro' entry of a definition) <-> as a module of the sheet ── */
function instToMod(I) {
  const { id, type, ref, pos, collapsed, view, label, k, ...x } = clone(I);
  const m = { id, type:PRE + ref, scope:'mono', pos:Array.isArray(pos) ? pos : [0, 0], collapsed:!!collapsed, params:Object.assign({}, k) };
  if (view !== undefined) m.view = view; if (label !== undefined) m.label = label;
  m._i = { k:k ? Object.keys(k) : null, c:collapsed !== undefined, x };
  return m;
}
function modToInst(m, nested, def) {
  const i = m._i || {}, I = nested ? { id:m.id, type:'macro', ref:refOf(m), pos:m.pos } : { id:m.id, ref:refOf(m), pos:m.pos }, k = {}, had = new Set(i.k || []);
  if (m.collapsed || i.c) I.collapsed = !!m.collapsed; if (m.view !== undefined) I.view = m.view; if (m.label) I.label = m.label;
  const kb = def && new Map(arr(def.knobs).map(q => [q.id, q]));
  for (const p of Object.keys(m.params || {})) { const q = kb && kb.get(p); if (kb && !q) continue; if (!q || had.has(p) || m.params[p] !== q.dv) k[p] = m.params[p]; }   // (a value drawing filled in from the default is not written)
  if (i.k || Object.keys(k).length) I.k = k; return Object.assign(I, clone(i.x || {}));
}
// A sheet's instances and the cables that touch them, apart from its ordinary modules and cables
function split(sheet, nested, defOf) {
  const mac = new Set(), o = { modules:[], inst:[], cables:[], macCables:[], ends:[] };
  for (const m of arr(sheet.modules)) if (isMac(m.type)) { mac.add(m.id); o.inst.push(modToInst(m, nested, defOf(refOf(m)))); } else o.modules.push(m);
  for (const c of arr(sheet.cables)) if (isEnd(c.from[0]) || isEnd(c.to[0])) o.ends.push(c); else if (mac.has(c.from[0]) || mac.has(c.to[0])) { const { fb, ...q } = c; o.macCables.push(q); } else o.cables.push(c);
  return o;
}
// What a knob gives a target (the expander's own mapping, for what the editor shows inside a nested macro; the sound never comes from here)
function mapKnob(k, v, t) {
  if (+t.same >= .5) return v;
  const r = arr(k.r), a = num(r[0]) ? r[0] : 0, b = num(r[1]) ? r[1] : 1, x = b > a ? Math.min(1, Math.max(0, (v - a) / (b - a))) : 0, c = num(t.c) ? Math.min(10, Math.max(.1, t.c)) : 1;
  return t.lo + (t.hi - t.lo) * Math.pow(x, c);
}
const SAY = { cycle:'A macro can’t hold itself.', depth:'Macros can sit inside each other four deep, not more.', ports:'A macro can have up to 16 jacks on each side.', knobs:'A macro can have up to 16 knobs.',
  targets:'One knob can move up to 8 controls.', count:'That would make more than 512 modules in this patch, counting the ones inside macros.', huge:'That would make far too many modules.', idlen:'Macros are nested too deep here.',
  jack:'That jack already has a way in.', param:'That control already has a knob.' };
const sentence = errs => SAY[errs[0].code] || 'That can’t be done with this macro.';

function make(ed) {
  const M = ed.M, H = ed.h, S = { on:false, flat:null, path:[], root:null, driven:new Map(), pend:false, raf:0, known:new Set(), uses:new Map(), tel:new Map(), types:new Set(), poly:new Set() };
  const doc = () => ed.doc(), inside = () => S.path.length > 0, defs = () => arr(doc().macro && doc().macro.defs), defOf = id => defs().find(d => d && d.id === id) || null;
  const curDef = () => inside() ? defOf(S.path[S.path.length - 1].ref) : null, prefix = () => S.path.map(p => p.id + '/').join('');
  const modOf = id => doc().modules.find(m => m.id === id);

  /* ── descriptions: what MODULES says about each macro ── */
  function describe(d) {
    const P = d.ports || {}, o = { label:d.name || 'Macro', scope:'mono', macro:d.id, inputs:{}, outputs:{}, plabels:{}, params:{}, ui:{}, key:arr(d.knobs).slice(0, 3).map(k => k.id) };
    if (num(d.w)) o.w = d.w;
    for (const p of arr(P.in)) { o.inputs[p.id] = p.kind || 'audio'; o.plabels[p.id] = p.n || p.id; }
    for (const p of arr(P.out)) { o.outputs[p.id] = p.kind || 'audio'; o.plabels[p.id] = p.n || p.id; }
    for (const k of arr(d.knobs)) {
      const r = arr(k.r), t = arr(k.to)[0], im = t && arr(d.modules).find(m => m.id === t.id), it = im && ed.MODULES[im.type === 'macro' ? PRE + im.ref : im.type], iu = it && it.ui && it.ui[t.p], one = arr(k.to).length === 1 && +t.same >= .5;
      o.params[k.id] = [num(k.dv) ? k.dv : r[0], r[0], r[1], r[2] || 0];
      const u = o.ui[k.id] = { l:k.n || k.id }; if (Array.isArray(k.o)) u.c = k.o;
      const f = (one && iu && iu.f) || (k.fk && ed.namedFmt(k.fk)) || (Array.isArray(k.ft) && k.ft.length > 1 ? v => k.ft[Math.max(0, Math.min(k.ft.length - 1, Math.round((v - r[0]) / ((r[1] - r[0]) || 1) * (k.ft.length - 1))))] : null); if (f) u.f = f;
      if (one && iu && iu.fixed) u.fixed = true;   // (a setting such as Source: no cable moves it)
    }
    o.about = 'A macro: ' + plural(arr(d.modules).length, 'module') + ' in one box, with the jacks and knobs you chose. Open goes inside. What you change inside changes in every copy; Make unique gives one copy an inside of its own, and Detach turns it back into ordinary modules.';
    ed.MODULES[PRE + d.id] = o; S.types.add(PRE + d.id);
  }
  function describeAll() {
    for (const t of S.types) delete ed.MODULES[t]; S.types.clear(); if (!S.on) return;
    // What a macro nests is described before it (its knobs read theirs). Each definition once, and no recursion: a file can hold a chain of any length
    const by = new Map(), seen = new Set(); for (const d of defs()) if (d && !by.has(d.id)) by.set(d.id, d);
    for (const r of by.values()) { if (seen.has(r.id)) continue; seen.add(r.id); const at = [{ d:r, i:0 }];
      while (at.length) { const f = at[at.length - 1], L = arr(f.d.modules); let q = null; while (f.i < L.length && !q) { const m = L[f.i++], x = m && m.type === 'macro' && by.get(m.ref); if (x && !seen.has(x.id)) q = x; }
        if (q) { seen.add(q.id); at.push({ d:q, i:0 }); } else { describe(f.d); at.pop(); } } }
    // MISSING: an instance whose definition is not in the patch keeps its cables on a box that says so, and makes no sound
    const all = sheets(); for (const [mods, cables] of all) for (const m of mods) if ((isMac(m.type) || m.type === 'macro') && !defOf(isMac(m.type) ? refOf(m) : m.ref)) {
      const t = isMac(m.type) ? m.type : PRE + m.ref, o = ed.MODULES[t] || { label:'Missing macro', scope:'mono', macro:'', missing:true, inputs:{}, outputs:{}, plabels:{}, params:{}, ui:{}, key:[], about:'The inside of this macro is not in the patch, so it does nothing. Its cables are kept.' };
      for (const c of cables) { if (c.to[0] === m.id && !String(c.to[1]).startsWith('p:')) o.inputs[c.to[1]] = 'audio'; if (c.from[0] === m.id) o.outputs[c.from[1]] = 'audio'; }
      ed.MODULES[t] = o; S.types.add(t); }
  }
  // [modules, cables] of the patch's own sheet and of every definition (the open one as it is now)
  function sheets() { const d = doc(), L = [inside() ? [S.root.modules, S.root.cables] : [d.modules, d.cables]]; for (const x of defs()) L.push(inside() && x === curDef() ? [d.modules, d.cables] : [arr(x.modules), arr(x.cables)]); return L; }

  /* ── the source ── */
  function defPart(d, sheet) {
    const q = split(sheet, true, defOf), at = new Map(q.inst.map(I => [I.id, I]));
    const out = Object.assign({}, d, { modules:sheet.modules.map(m => { let r = at.get(m.id); const base = r || m;
      for (const [key, v] of S.driven) { const i = key.indexOf('\n'); if (key.slice(0, i) !== m.id) continue; if (!r || r === m) r = Object.assign({}, base, { params:Object.assign({}, m.params) }); const o = isMac(m.type) ? (r.k = Object.assign({}, r.k)) : r.params, p = key.slice(i + 1); if (v === undefined) delete o[p]; else o[p] = v; }
      return r || m; }), cables:sheet.cables.filter(c => !isEnd(c.from[0]) && !isEnd(c.to[0])).map(c => { const { fb, ...x } = c; return x; }) });
    out.ports = Object.assign({}, d.ports, { in:arr(d.ports && d.ports.in).map(p => Object.assign({}, p, { to:q.ends.filter(c => c.from[0] === IN && c.from[1] === p.id).map(c => c.to.slice()) })),
      out:arr(d.ports && d.ports.out).map(p => Object.assign({}, p, { to:q.ends.filter(c => c.to[0] === OUT && c.to[1] === p.id).map(c => c.from.slice()) })) });
    for (const k of ['groups', 'notes', 'view']) if (sheet[k] !== undefined && (d[k] !== undefined || k === 'view' || sheet[k].length)) out[k] = sheet[k];
    return out;
  }
  const here = () => { const d = doc(), o = {}; for (const k of SHEET) o[k] = d[k]; return o; };
  // The patch in the source form of section 2.2: ordinary modules and cables, macro.defs, macro.inst, macro.cables. Shares objects with the editor: copy before keeping.
  function source() {
    const d = doc(), sheet = here(), R = inside() ? S.root : sheet, q = split(R, false, defOf), cur = curDef(), out = {};
    for (const k of new Set([...Object.keys(d), ...Object.keys(R)])) { const v = SHEET.includes(k) ? R[k] : d[k]; if (v !== undefined) out[k] = v; }
    out.modules = q.modules; out.cables = q.cables;
    out.macro = Object.assign({}, d.macro, { defs:defs().map(x => x === cur ? defPart(x, sheet) : x), inst:q.inst, cables:q.macCables });
    return out;
  }
  const sig = (src) => { const s = M.unpack(src), m = s.macro || {}, o = { '':JSON.stringify([s.modules, s.cables, s.groups, s.notes, s.deck, m.inst, m.cables]) }; for (const d of arr(m.defs)) o[d.id] = body(d); return o; };
  const body = d => JSON.stringify([d.name, d.modules, d.cables, d.ports, d.knobs, d.groups, d.notes]);

  /* ── who uses what ── */
  function survey() {
    const uses = new Map(), tel = new Map(), src = source(), D = new Map(src.macro.defs.map(d => [d.id, d]));
    const walk = (ref, pre, n) => { const d = D.get(ref); if (!d || n > 8) return; if (!uses.has(ref)) uses.set(ref, []); uses.get(ref).push(pre); for (const m of arr(d.modules)) if (m.type === 'macro') walk(m.ref, pre + m.id + '/', n + 1); };
    for (const I of src.macro.inst) walk(I.ref, I.id + '/', 1);
    // the flat jacks and values that stand for an instance's own on the open sheet (telemetry comes with flat ids)
    const P = prefix(), res = (d, pre, side, port, n) => { const out = [], p = arr(d.ports && d.ports[side]).find(x => x.id === port); for (const [id, j] of arr(p && p.to)) { const m = arr(d.modules).find(x => x.id === id); if (!m) continue; if (m.type === 'macro') { const q = D.get(m.ref); if (q && n < 8) out.push(...res(q, pre + id + '/', side, j, n + 1)); } else out.push(pre + id + '\n' + j); } return out; };
    for (const m of doc().modules) if (isMac(m.type)) { const d = D.get(refOf(m)); if (!d) continue;
      for (const side of ['in', 'out']) for (const p of arr(d.ports && d.ports[side])) for (const k of res(d, P + m.id + '/', side, p.id, 0)) tel.set(side + '\n' + k, [m.id, p.id]);
      for (const k of arr(d.knobs)) { const t = arr(k.to)[0]; if (arr(k.to).length === 1 && +t.same >= .5) tel.set('p\n' + P + m.id + '/' + t.id + '\n' + t.p, [m.id, k.id]); } }
    S.uses = uses; S.tel = tel; if (ed.voices) S.poly = perVoice(S.flat);
  }
  // PER VOICE (3.9): the ids of the flat modules the engine runs once per held note: Notes In, and what can run per voice and has a cable from one that does (Graph.compile in
  // waves-worklet.js; a feedback cable does not count, and a Receive passes on what goes into its Sends). Only for the badge: the engine decides for itself.
  function perVoice(flat) {
    const by = new Map(arr(flat.modules).map(m => [m.id, m])), scope = m => ed.voices(m.type), sr = m => m.type === 'send' || m.type === 'recv', out = new Map(), on = new Set();
    const go = (a, b) => { if (!out.has(a)) out.set(a, []); out.get(a).push(b); }; for (const c of arr(flat.cables)) if (c.fb !== true) go(c.from[0], c.to[0]);
    const recv = arr(flat.modules).filter(m => m.type === 'recv'); for (const m of arr(flat.modules)) if (m.type === 'send') { const k = ed.srKey(m); if (k) for (const q of recv) if (ed.srKey(q) === k) go(m.id, q.id); }
    const todo = arr(flat.modules).filter(m => scope(m) === 'root').map(m => m.id);
    while (todo.length) { const id = todo.pop(); if (on.has(id)) continue; on.add(id); for (const t of out.get(id) || []) { const m = by.get(t); if (m && (scope(m) === 'poly' || sr(m))) todo.push(t); } }
    for (const id of on) if (sr(by.get(id))) on.delete(id); return on;
  }
  const places = ref => (S.uses.get(ref) || []).length;

  /* ── load: after the editor's own normalize, on every open, undo, redo, import. same: the open macro may stay open ── */
  function adopt(same) {
    const d = doc(), was = S.on && same ? { path:S.path, sig:sig(S.flat), meta:S.flat.meta } : null;
    cancelAnimationFrame(S.raf); S.raf = 0; S.pend = false; S.on = false; S.flat = null; S.path = []; S.root = null; S.driven.clear(); S.known.clear(); S.uses.clear(); S.tel.clear(); S.poly.clear();
    if (M.status(d) !== 'ok') { describeAll(); chrome(); return; }   // (no macros, or a later build's: played and kept from the flat copy, as before)
    const msg = M.say(M.migrate(d, ed.MODULES)); if (msg) setTimeout(() => ed.toast(msg, 7000), 0);
    if (!arr(d.macro.defs).length && !arr(d.macro.inst).length) { describeAll(); chrome(); return; }
    S.flat = clone(d); const s = M.unpack(d);
    for (const k of ['defs', 'inst', 'cables']) if (!Array.isArray(s.macro[k])) s.macro[k] = [];
    for (const e of M.check(s)) S.known.add(errKey(e));
    d.modules = s.modules.concat(s.macro.inst.map(instToMod)); d.cables = s.cables.concat(clone(s.macro.cables)); d.groups = arr(s.groups);
    d.macro = Object.assign({}, s.macro, { inst:[], cables:[] }); S.on = true;
    describeAll(); survey(); marks(true);
    if (was && was.meta && d.meta && was.meta.created === d.meta.created) {
      let p = []; for (const q of was.path) { const L = p.length ? arr((defOf(p[p.length - 1].ref) || {}).modules) : d.modules, m = L.find(x => x.id === q.id), ref = m && (isMac(m.type) ? refOf(m) : m.ref); if (!ref || !defOf(ref)) break; p = p.concat({ id:q.id, ref }); }
      if (p.length) enter(p, true);
      const now = sig(S.flat), cur = p.length ? p[p.length - 1].ref : '', diff = [...new Set([...Object.keys(was.sig), ...Object.keys(now)])].filter(k => was.sig[k] !== now[k]);
      if (diff.length && !diff.includes(cur) && (diff[0] === '' || defOf(diff[0]))) setTimeout(() => elsewhere(diff[0]), 0);
    }
    chrome();
  }
  // Undo changed another sheet than the one on screen: the editor stays, says where, and offers to go
  function elsewhere(ref) {
    if (!S.on) return; const go = ref === '' ? [] : pathTo(ref); if (!go) return;
    ed.toast('That change was ' + (ref === '' ? 'on the patch’s own sheet.' : 'in “' + (defOf(ref).name || 'Macro') + '”.'), 6000);
    const t = document.getElementById('toast'); if (!t) return; const b = H('button', { type:'button', class:'tb small', text:'Go there', style:'margin-left:10px; pointer-events:auto' }); b.addEventListener('click', e => { e.stopPropagation(); t.hidden = true; if (S.on) enter(go); }); t.append(b);
  }
  function pathTo(ref) { const u = (S.uses.get(ref) || [])[0]; if (!u) return null; const ids = u.split('/').filter(Boolean), p = []; let L = inside() ? S.root.modules : doc().modules;
    for (const id of ids) { const m = arr(L).find(x => x.id === id); if (!m) return null; const r = isMac(m.type) ? refOf(m) : m.ref; p.push({ id, ref:r }); L = (defOf(r) || {}).modules; } return p; }

  /* ── commit ── */
  const packOpt = () => ({ table:ed.byp === false ? {} : ed.MODULES, lenient:true });   // (pack reads the table for BYP numbers only)
  // pack puts what macros make after the ordinary modules and cables. KEEP ORDER (…waves): the flat lists keep the order they had instead, new ones last. A pad's render starts its
  // fixed random sequence anew each time and the modules take from it in patch order: a Noise that only moved to the end of the list came out as other noise. (…chains can't:
  // its BYP numbers follow the order pack gives. The order is not part of what verify compares.)
  function packDoc(src, prev) {
    const r = M.pack(src, prev, packOpt()); if (!r.ok || !ed.keepOrder || !prev) return r;
    const by = (L, was, key) => { const at = new Map(arr(was).map((x, i) => [key(x), i])), n = at.size; return L.map((x, i) => [at.has(key(x)) ? at.get(key(x)) : n + i, x]).sort((a, b) => a[0] - b[0]).map(q => q[1]); };
    r.doc.modules = by(r.doc.modules, prev.modules, m => m.id); r.doc.cables = by(r.doc.cables, prev.cables, ckey); return r;
  }
  const errKey = e => e.code + '|' + (e.def || '') + '|' + (e.inst || '') + '|' + (e.knob || '');
  const renamed = (flat, ren) => { if (!ren || !ren.size) return flat; const f = clone(flat), nm = e => ren.has(e[0]) ? [ren.get(e[0])].concat(e.slice(1)) : e; for (const m of f.modules) if (ren.has(m.id)) m.id = ren.get(m.id); for (const c of f.cables) { c.from = nm(c.from); c.to = nm(c.to); } return f; };
  function edit() { if (S.pend) return; S.pend = true; queueMicrotask(() => { if (S.pend) commit(); }); }
  function soon() { if (S.raf || S.pend) return; S.raf = requestAnimationFrame(() => { S.raf = 0; commit(); }); }
  function flush() { return S.pend || S.raf ? commit() : true; }
  function refuse(errs) {   // the whole edit is taken back: the patch as it was last handed on
    ed.toast(sentence(errs), 5000); const st = ed.store(), d = doc(), f = S.flat, path = S.path;
    if (st && st.undo.length) st.undo.pop();
    for (const k of Object.keys(d)) delete d[k]; Object.assign(d, clone(f)); S.path = path; adopt(true); ed.clearSel(); ed.renderAll(); return false;
  }
  // BYP NUMBERS (3.7): every module that had a tracker number keeps it: written down when a commit would move one, and always when modules change their place (make, detach)
  function pin(prev, next, force) {
    if (ed.byp === false) return false;
    const a = M.bnMap(prev, ed.MODULES), b = M.bnMap(next, ed.MODULES); let need = false; for (const [id, n] of a) if (b.has(id) || next.modules.some(m => m.id === id)) if (b.get(id) !== n || force) need = true;
    if (!need) return false;
    const L = inside() ? S.root.modules : doc().modules, by = new Map(L.map(m => [m.id, m])), have = new Set(next.modules.map(m => m.id));
    if (force) for (const m of L) if (isMac(m.type) && m._i && m._i.x) delete m._i.x.bn;
    for (const [id, n] of a) { if (!have.has(id)) continue; const i = id.indexOf('/'), m = by.get(i < 0 ? id : id.slice(0, i)); if (!m) continue;
      if (i < 0) (m.params = m.params || {})._bn = n; else { const x = m._i || (m._i = { k:[], x:{} }); x.x = x.x || {}; (x.x.bn = x.x.bn || {})[id.slice(i + 1)] = n; } }
    return true;
  }
  function commit(ren) {
    cancelAnimationFrame(S.raf); S.raf = 0; S.pend = false; if (!S.on) return true;
    { const c = curDef(), f = c && arr(S.flat.macro && S.flat.macro.defs).find(x => x.id === c.id); if (f && body(defPart(c, here())) !== body(f)) c.rev = (f.rev | 0) + 1; }   // (rev counts edits: the library's, 5.8)
    let src = source(); const bad = M.check(src).filter(e => !S.known.has(errKey(e))); if (bad.length) return refuse(bad);
    const prev = renamed(S.flat, ren);
    let r = packDoc(src, prev); if (!r.ok) return refuse(r.errs);
    if (pin(prev, r.doc, !!(ren && ren.size))) { src = source(); r = packDoc(src, prev); if (!r.ok) return refuse(r.errs); }
    { const L = new Map((inside() ? S.root.modules : doc().modules).map(m => [m.id, m])); for (const m of r.doc.modules) if (m.params && num(m.params._bn) && L.has(m.id) && !isMac(L.get(m.id).type)) L.get(m.id).params._bn = m.params._bn; }   // (numbers pack itself wrote down: the host put a module after the generated ones)
    const ops = []; if (ren) for (const [from, to] of ren) ops.push({ op:'rename', from, to });
    for (const e of M.diff(prev, r.doc, ed.MODULES)) ops.push(e);
    S.flat = r.doc;
    if (ops.length) { if (ops.every(e => e.op === 'param')) ed.send.params(ops.map(e => [e.id, e.name, e.value]), clone(S.flat.macro)); else ed.send.op(ops.length === 1 ? ops[0] : { op:'batch', list:ops }, clone(S.flat)); }
    if (!ops.length || !ops.every(e => e.op === 'param')) { survey(); marks(); badges(); }
    ed.paintByp(); return true;
  }
  // The stored patch as it is this moment (places on the sheet and names included): what is saved, exported and put on the undo list
  function stored() { flush(); if (!S.on) return doc(); const r = packDoc(source(), S.flat); if (r.ok) S.flat = r.doc; return S.flat; }

  // FEEDBACK (3.3): a drawn cable is marked when any flat cable it stands for is
  function marks(quiet) {
    const d = doc(), fb = new Set(); for (const c of arr(S.flat.cables)) if (c.fb === true) fb.add(ckey(c));
    let ch = false; const set = (c, on) => { if ((c.fb === true) !== on) { if (on) c.fb = true; else delete c.fb; ch = true; } }, P = prefix();
    if (!fb.size) { for (const c of d.cables) set(c, false); }
    else { const q = split(here(), false, defOf), E = M.expand({ defs:source().macro.defs, inst:q.inst, cables:q.macCables }), key = c => ckey({ from:[P + c.from[0], c.from[1]], to:[P + c.to[0], c.to[1]] }), mac = new Set(q.inst.map(I => I.id)); let i = 0;
      for (const c of d.cables) { if (isEnd(c.from[0]) || isEnd(c.to[0])) { set(c, false); continue; } set(c, mac.has(c.from[0]) || mac.has(c.to[0]) ? arr(E.drawn[i++]).some(f => fb.has(key(f))) : fb.has(key(c))); } }
    if (ch && !quiet) ed.syncCables();
  }

  /* ── one control moved ── */
  function param(id, key, v) {
    flush(); if (!S.on) return ed.send.param(id, key, v);
    if (inside()) { soon(); return; }   // (every copy: worked out once a frame)
    const m = modOf(id); if (m && isMac(m.type)) { const L = M.knob(S.flat, id, key, v); if (!L) { edit(); return; } if (L.length) ed.send.params(L, clone(S.flat.macro)); return; }
    mirror(id, key, v); ed.send.param(id, key, v); if (key === 'lab' && ed.voices) { survey(); badges(); }   // (a Send / Receive's label is a cable: it can change what runs per voice)
  }
  // The host moved a control itself (the bottom panel): keep it here, whatever sheet is open
  function mirror(id, key, v) {
    if (!S.on) return; if (inside()) { const m = S.root.modules.find(x => x.id === id); if (m && m.params) m.params[key] = v; }
    const m = (inside() ? S.root.modules : doc().modules).find(x => x.id === id); if (m && isMac(m.type)) M.knob(S.flat, id, key, v); else { const f = S.flat.modules.find(x => x.id === id); if (f) (f.params = f.params || {})[key] = v; }
    shown();
  }
  function shown() {   // (inside a macro: its driven controls show what the knobs give them now)
    if (inside()) { drive(curDef()); for (const [k] of S.driven) { const i = k.indexOf('\n'), n = ed.nodes.get(k.slice(0, i)), c = n && n.ctl[k.slice(i + 1)]; if (c) c.show(); } }
  }
  // A control of the patch's own sheet moved while a macro is open (MIDI learn maps those only): its module has no box on the screen. Heard at once, and the open sheet follows
  function rootParam(id, key, v) {
    flush(); if (!S.on || !inside()) return false; const m = S.root.modules.find(x => x.id === id); if (!m) return false;
    (m.params = m.params || {})[key] = v;
    if (isMac(m.type)) { const L = M.knob(S.flat, id, key, v); if (!L) { edit(); return true; } if (L.length) ed.send.params(L, clone(S.flat.macro)); }
    else { const f = S.flat.modules.find(x => x.id === id); if (f) (f.params = f.params || {})[key] = v; ed.send.param(id, key, v); if (key === 'lab' && ed.voices) { survey(); badges(); } }
    shown(); return true;
  }
  const rootMod = id => S.on ? (inside() ? S.root.modules : doc().modules).find(x => x.id === id) : null;

  /* ── sheets ── */
  function defSheet(d) {
    const mods = arr(d.modules).map(m => { if (m.type === 'macro') return instToMod(m); const q = clone(m); if (!q.params) q.params = {}; if (!Array.isArray(q.pos)) q.pos = [0, 0]; return q; }), cables = clone(arr(d.cables));
    for (const p of arr(d.ports && d.ports.in)) for (const t of arr(p.to)) cables.push({ from:[IN, p.id], to:t.slice(), bend:0 });
    for (const p of arr(d.ports && d.ports.out)) for (const t of arr(p.to)) cables.push({ from:t.slice(), to:[OUT, p.id], bend:0 });
    return { modules:mods, cables, groups:clone(arr(d.groups)), notes:clone(arr(d.notes)), view:Object.assign({ x:0, y:0, zoom:1, ui:2 }, clone(d.view)) };
  }
  // The value of each knob of the open macro, as this copy has it (an outer macro's knob may set it)
  function knobVals() {
    let L = S.root.modules, over = {}, out = {};
    for (const p of S.path) { const m = L.find(x => x.id === p.id), d = defOf(p.ref), k = m && (m.type === 'macro' ? m.k : m.params) || {}; out = {}; for (const q of arr(d.knobs)) out[q.id] = own(over, p.id + '\n' + q.id) ? over[p.id + '\n' + q.id] : num(k[q.id]) ? k[q.id] : q.dv;
      over = {}; for (const q of arr(d.knobs)) for (const t of arr(q.to)) over[t.id + '\n' + t.p] = mapKnob(q, out[q.id], t); L = arr(d.modules); }
    return out;
  }
  // A control a knob drives shows what this copy's knob gives it; what the definition holds for it is put back when the sheet is read (defPart)
  function drive(d) {
    const V = knobVals(), P = prefix(), was = new Map(S.driven); S.driven.clear();
    for (const k of arr(d.knobs)) for (const t of arr(k.to)) { const m = modOf(t.id); if (!m || !m.params) continue; const key = t.id + '\n' + t.p; S.driven.set(key, was.has(key) ? was.get(key) : m.params[t.p]);
      const f = isMac(m.type) ? null : S.flat.modules.find(x => x.id === P + t.id), v = f && f.params && num(f.params[t.p]) && !k.cabled ? f.params[t.p] : mapKnob(k, V[k.id], t); if (num(v)) m.params[t.p] = v; }
  }
  const driver = (id, key) => { const d = curDef(); return d ? arr(d.knobs).find(k => arr(k.to).some(t => t.id === id && t.p === key)) || null : null; };
  function keep() { const d = doc(), c = curDef(); if (c) { const L = d.macro.defs; L[L.indexOf(c)] = defPart(c, here()); } else S.root = here(); }
  function enter(path, quiet) {
    if (!S.on) return; if (!quiet) flush(); if (!S.on) return; const d = doc(); keep(); S.driven.clear(); S.path = path;
    if (!path.length) { for (const k of SHEET) if (S.root[k] === undefined) delete d[k]; else d[k] = S.root[k]; S.root = null; describeAll(); }
    else { describeAll(); const c = curDef(); for (const [k, v] of Object.entries(defSheet(c))) d[k] = v; drive(c); }
    survey(); marks(true); if (quiet) return;
    ed.clearSel(); ed.renderAll(); chrome();
    const v = d.view; if (path.length && v.x === 0 && v.y === 0 && v.zoom === 1) ed.fitAll(1);
  }
  const open = id => { const m = modOf(id); if (!m || !isMac(m.type)) return false; const d = defOf(refOf(m)); if (!d) { ed.toast('The inside of this macro is not in the patch.'); return false; } enter(S.path.concat({ id, ref:d.id })); return true; };
  const back = () => { if (!inside()) return false; enter(S.path.slice(0, -1)); return true; };

  /* ── new names ── */
  function nextId() { const d = curDef(), used = new Set(doc().modules.map(m => m.id)); let n = d.next | 0; while (used.has('c' + n)) n++; d.next = n + 1; return 'c' + n; }
  function modId(type) { if (S.on && inside()) return nextId(); if (!isMac(type)) return ed.newId(); const used = new Set((S.on ? S.root || doc() : doc()).modules.map(m => m.id.toLowerCase())); let s; do s = ed.newId('x'); while (used.has(s.toLowerCase())); return s; }
  const defId = () => { let n = 1; while (defOf('d' + n)) n++; return 'd' + n; };
  const uid = () => 'u-' + Date.now().toString(36) + '-' + Math.floor(Math.random() * 1679616).toString(36);
  const freeName = s => { const used = new Set(defs().map(d => d.name)); if (!used.has(s)) return s; const b = s.replace(/ \d+$/, ''); let n = 2; while (used.has(b + ' ' + n)) n++; return b + ' ' + n; };
  // May this kind of module be put on the open sheet? (also a graph's, for paste). Says why not.
  function canAdd(types, stamp) {
    for (const t of types) {
      if (isMac(t)) { const d = S.on && defOf(t.slice(PRE.length)); if (!d || (stamp && d.uid !== stamp[t])) { ed.toast('That macro belongs to another patch. Bringing macros from one patch to another comes later.', 5000); return false; }
        const holds = (a, b, n) => a === b || n < 9 && arr((defOf(a) || {}).modules).some(m => m.type === 'macro' && holds(m.ref, b, n + 1)); if (inside() && S.path.some(p => holds(d.id, p.ref, 0))) { ed.toast(SAY.cycle); return false; } }
      else if (S.on && inside() && ed.leave[t]) { ed.toast(ed.leave[t] + ' stays on the patch’s own sheet: it can’t be inside a macro.', 4500); return false; }
    }
    return true;
  }
  const stamp = types => { const o = {}; for (const t of types) if (isMac(t)) o[t] = (defOf(t.slice(PRE.length)) || {}).uid; return o; };

  /* ── MAKE (5.2). plan: what the sheet offers for these modules. create: does it, as one undo step and one batch ── */
  const byPlace = (a, b) => a.pos[1] - b.pos[1] || a.pos[0] - b.pos[0];
  function plan(ids) {
    const d = doc(), set = new Set(ids), picked = d.modules.filter(m => set.has(m.id)), left = picked.filter(m => ed.leave[m.type] || !ed.MODULES[m.type]), mods = picked.filter(m => !left.includes(m)).sort(byPlace), inn = new Set(mods.map(m => m.id));
    if (!mods.length) return { err:left.length ? [...new Set(left.map(m => ed.leave[m.type] || 'A module this version does not know'))].join(' and ') + ' can’t go inside a macro. Pick other modules too.' : 'Pick one or more modules first.' };
    const one = mods.length === 1, P = { mods, left, jacks:[], knobs:[], name:freeName(one ? ed.modName(mods[0]) : 'My macro') }, def = m => ed.MODULES[m.type], nm = (m, s) => one ? s : ed.modName(m) + ' ' + s;
    // a Send and its Receive that are parted keep their label for the whole patch (3.8); inside another macro there is no such label
    // (on the patch's own sheet also one that is inside a macro already and kept its label there; the flat copy has the label each one really has, a private one is never the same)
    const sr = x => x.type === 'send' || x.type === 'recv', far = S.on && !inside() ? arr(S.flat.modules).filter(x => sr(x) && x.id.includes('/')) : [];
    P.shared = mods.filter(m => sr(m) && ed.srKey(m) && (d.modules.some(x => !inn.has(x.id) && sr(x) && ed.srKey(x) === ed.srKey(m)) || far.some(x => ed.srKey(x) === ed.srKey(m)))).map(m => m.id);
    if (P.shared.length && inside()) return { err:'A Send and its Receive have to stay together here. Pick both, or neither.' };
    const kc = new Map();   // cables from outside into an inner slider
    for (const m of mods) for (const side of ['in', 'out']) { const io = side === 'in' ? def(m).inputs : def(m).outputs, row = [];
      for (const p of Object.keys(io)) { const all = d.cables.filter(c => side === 'in' ? c.to[0] === m.id && c.to[1] === p : c.from[0] === m.id && c.from[1] === p), cross = all.filter(c => !inn.has(side === 'in' ? c.from[0] : c.to[0]));
        if (cross.length) row.push({ side, id:m.id, port:p, kind:io[p], n:nm(m, ed.portName(m.type, p, side)), cables:cross, on:true, lock:true });
        else if (!all.length && /^(in|out)R?$/.test(p)) row.push({ side, id:m.id, port:p, kind:io[p], n:nm(m, ed.portName(m.type, p, side)), cables:[], on:false }); }
      P.jacks.push(...row); }
    for (const side of ['in', 'out']) if (!P.jacks.some(j => j.side === side && j.on)) { const L = P.jacks.filter(j => j.side === side), pick = side === 'in' ? L[0] : L.filter(j => !j.port.endsWith('R')).pop(); if (pick) for (const j of L) if (j.id === pick.id) j.on = true; }
    for (const side of ['in', 'out']) { const w = side === 'in' ? 'In' : 'Out', L = P.jacks.filter(j => j.side === side), l = L.find(j => (j.on || j.lock) && j.kind === 'audio'), b = l && l.port.replace(/R$/, ''), a = L.find(j => l && j.id === l.id && j.port === b), r = L.find(j => l && j.id === l.id && j.port === b + 'R'); if (a) a.n = r ? w + ' L' : w; if (r) r.n = a ? w + ' R' : w; }   // (the main pair is simply In and Out)
    for (const c of d.cables) if (inn.has(c.to[0]) && !inn.has(c.from[0]) && String(c.to[1]).startsWith('p:')) { const k = c.to[0] + '\n' + c.to[1].slice(2); if (!kc.has(k)) kc.set(k, []); kc.get(k).push(c); }
    const learn = ed.learn(), mapped = (id, p) => !!learn && Object.values(learn.map).some(t => { const r = ed.learned(t); return r && r.id === id && r.name === p; }); let sum = 0;
    for (const m of mods) { const D = def(m), keys = Object.keys(D.params).filter(k => k[0] !== '_' && !(D.ui[k] || {}).hide && (ed.deckKeys(m).includes(k) || k === 'sck' || (D.macro && !(D.ui[k] || {}).hide))), key = ed.summaryKeys(m);
      for (const k of keys) { const v = m.params[k], sp = D.params[k]; if (!num(v) || v < sp[1] || v > sp[2]) continue; const cables = kc.get(m.id + '\n' + k) || [], deck = arr(d.deck).some(q => q.id === m.id && q.p === k) && !inside(), drv = !!driver(m.id, k), mp = !inside() && mapped(m.id, k), first = cables.length || drv ? 0 : deck ? 1 : mp || k === 'sck' ? 2 : key.includes(k) ? 3 : 9;
        P.knobs.push({ id:m.id, p:k, n:ed.plabel(m.type, k), mod:ed.modName(m), cables, deck, learn:mp, lock:cables.length > 0 || drv, first, on:false }); kc.delete(m.id + '\n' + k); } }
    if (kc.size) { const [k] = kc.keys(), m = mods.find(x => x.id === k.split('\n')[0]); return { err:'A cable goes into a hidden control of ' + ed.modName(m) + '. Take it off first.' }; }
    for (const f of [0, 1, 2, 3]) for (const k of P.knobs) if (k.first === f && sum < (f < 3 ? M.LIMITS.knobs : 8)) { k.on = true; sum++; }
    const twice = new Map(); for (const k of P.knobs) twice.set(k.n, (twice.get(k.n) || 0) + 1);
    for (const k of P.knobs) if (!one && twice.get(k.n) > 1) k.n = k.mod + ' ' + k.n;
    for (const k of P.knobs) k.n = k.n.slice(0, 40);
    return P;
  }
  function create(P) {
    const d = doc(), st = ed.store();
    const J = P.jacks.filter(j => j.on || j.lock), K = P.knobs.filter(k => k.on || k.lock);
    if (J.filter(j => j.side === 'in').length > M.LIMITS.ports || J.filter(j => j.side === 'out').length > M.LIMITS.ports) { ed.toast(SAY.ports); return null; }
    if (K.length > M.LIMITS.knobs) { ed.toast(SAY.knobs); return null; }
    if (st) st.snapshot();
    if (!S.on) { S.flat = clone(d); d.macro = { v:M.V, xv:M.XV, defs:[], inst:[], cables:[] }; S.on = true; }
    const cur = curDef(), root = !cur, X = modId(PRE), ox = Math.min(...P.mods.map(m => m.pos[0])), oy = Math.min(...P.mods.map(m => m.pos[1])), order = d.modules.filter(m => P.mods.includes(m)), map = new Map(order.map((m, i) => [m.id, 'c' + i]));
    const D = { id:defId(), uid:uid(), rev:1, name:(P.name || '').trim().slice(0, 40) || 'Macro', color:'#8a73c9', next:order.length, modules:[], cables:[], groups:[], notes:[], view:{ x:0, y:0, zoom:1, ui:2 }, ports:{ in:[], out:[] }, knobs:[], panel:null };
    for (const m of order) { const q = isMac(m.type) ? modToInst(m, true, defOf(refOf(m))) : clone(m); q.id = map.get(m.id); q.pos = [m.pos[0] - ox, m.pos[1] - oy]; if (q.params) delete q.params._bn; delete q.bn; delete q._i;
      if (P.shared.includes(m.id)) q.open = 1; if (!isMac(m.type)) q.collapsed = !!m.collapsed; const sc = d.view && d.view.sec && d.view.sec[m.id]; if (num(sc)) (D.view.sec = D.view.sec || {})[q.id] = sc; D.modules.push(q); }
    // JACKS: the first audio pair on a side is in / inR (out / outR), the others p1, p2 …; a right side keeps its left one's id with an R, so the editor names the pair L and R
    let pn = 1; const port = new Map(), main = { in:false, out:false }, pid = new Map(), jk = j => j.side + '\n' + j.id + '\n' + j.port;
    for (const j of J) { if (pid.has(jk(j))) continue; const R = j.port.endsWith('R') ? j.port.slice(0, -1) : null, L = R && J.find(q => q.side === j.side && q.id === j.id && q.port === R), l = L || j, r = J.find(q => q.side === j.side && q.id === l.id && q.port === l.port + 'R');
      let id; if (!main[j.side] && l.kind === 'audio') { main[j.side] = true; id = j.side; } else id = 'p' + pn++;
      pid.set(jk(l), id); if (r) pid.set(jk(r), id + 'R'); }
    for (const j of J) { const id = pid.get(jk(j)); port.set(jk(j), id); D.ports[j.side].push({ id, n:(j.n || '').trim().slice(0, 40) || id, kind:j.kind, to:[[map.get(j.id), j.port]] }); }
    const kid = new Map(), kv = {};
    K.forEach((k, i) => { const m = P.mods.find(x => x.id === k.id), sp = ed.MODULES[m.type].params[k.p], ds = ed.deckDesc(m, k.p), id = 'k' + (i + 1), q = { id, n:(k.n || '').trim().slice(0, 40) || k.p, r:[sp[1], sp[2], sp[3]], dv:m.params[k.p] };
      for (const f of ['o', 'fk', 'ft']) if (ds[f]) q[f] = ds[f]; q.to = [{ id:map.get(m.id), p:k.p, same:1, t:[sp[1], sp[2], sp[3]] }]; D.knobs.push(q); kid.set(k.id + '\n' + k.p, id); kv[id] = m.params[k.p]; });
    // CABLES: inside, across (to the box's jacks; a cable into a slider goes to its knob), and the others as they were
    const rest = [];
    for (const c of d.cables) { const a = map.has(c.from[0]), b = map.has(c.to[0]);
      if (a && b) { const { fb, ...q } = clone(c); q.from[0] = map.get(c.from[0]); q.to[0] = map.get(c.to[0]); if (q.pts) q.pts = q.pts.map(p => [p[0] - ox, p[1] - oy]); D.cables.push(q); continue; }
      if (a) c.from = [X, port.get('out\n' + c.from[0] + '\n' + c.from[1])];
      if (b) c.to = String(c.to[1]).startsWith('p:') ? [X, 'p:' + kid.get(c.to[0] + '\n' + c.to[1].slice(2))] : [X, port.get('in\n' + c.to[0] + '\n' + c.to[1])];
      rest.push(c); }
    d.macro.defs.push(D);
    const box = { id:X, type:PRE + D.id, scope:'mono', pos:[ox, oy], collapsed:false, params:Object.assign({}, kv), _i:{ k:Object.keys(kv), c:true, x:{} } };
    d.modules = d.modules.filter(m => !map.has(m.id)).concat(box); d.cables = rest;
    // GROUPS: one that lies wholly inside goes in; one that held every picked module holds the box
    d.groups = arr(d.groups).filter(g => { const L = arr(g.modules), n = L.filter(x => map.has(x)).length; if (!n) return true; if (n === L.length) { const q = clone(g); q.modules = L.map(x => map.get(x)); if (Array.isArray(q.bounds)) q.bounds = [q.bounds[0] - ox, q.bounds[1] - oy, q.bounds[2], q.bounds[3]]; D.groups.push(q); return false; } g.modules = L.filter(x => !map.has(x)); if (n === map.size) g.modules.push(X); return true; });
    if (cur) for (const k of arr(cur.knobs)) for (const t of arr(k.to)) if (map.has(t.id)) { S.driven.delete(t.id + '\n' + t.p); const q = kid.get(t.id + '\n' + t.p); S.driven.set(X + '\n' + q, kv[q]); t.id = X; t.p = q; }
    describeAll();
    if (root) { repoint(map, (id, p) => { const q = kid.get(id + '\n' + p); return q ? { id:X, p:q } : null; }, box); }
    const ren = new Map(), pre = root ? [''] : S.uses.get(cur.id) || [];
    for (const m of S.flat.modules) for (const q of pre) if (m.id.startsWith(q)) { const r = m.id.slice(q.length), i = r.indexOf('/'), a = i < 0 ? r : r.slice(0, i); if (map.has(a)) { ren.set(m.id, q + X + '/' + map.get(a) + (i < 0 ? '' : r.slice(i))); break; } }
    if (!commit(ren)) return null;
    ed.clearSel(); ed.renderAll(); ed.setSel(X, true); if (st) st.touch(); if (root) ed.send.deck(); return X;
  }
  // Bottom-panel controls and MIDI-learn maps that pointed at modules which changed their place. find(id, param) -> {id, p} or null (then the panel loses it). A MIDI map
  // remembers where it pointed (was), so Undo and Redo find the control again: the maps are kept on the device, not in the patch.
  function repoint(gone, find) {
    const d = doc();
    if (arr(d.deck).some(q => gone.has(q.id))) d.deck = d.deck.map(q => { if (!gone.has(q.id)) return q; const t = find(q.id, q.p), m = t && modOf(t.id); return m ? ed.deckDesc(m, t.p) : null; }).filter(Boolean);
    const L = ed.learn(); if (!L) return; let any = false;
    // The place in use is the first one in the map's history that is on the sheet or is just going (it has left the sheet by now, so ed.learned would pass over it). The history goes along, its last 8 places
    const keep = (q, n) => q && n ? Object.assign({ id:q.id, name:q.name }, q.was && n > 1 ? { was:keep(q.was, n - 1) } : {}) : undefined;
    for (const cc in L.map) { let q = L.map[cc]; for (let i = 0; q && i < 9 && !gone.has(q.id); i++) q = modOf(q.id) ? null : q.was; if (!q || !gone.has(q.id)) continue; const t = find(q.id, q.name); if (t) { L.map[cc] = { id:t.id, name:t.p, was:keep(q, 8) }; any = true; } }
    if (any) L._save();
  }

  /* ── MAKE UNIQUE, DETACH, names ── */
  function unique(id) {
    const m = modOf(id), D = m && isMac(m.type) && defOf(refOf(m)); if (!D) return false;
    ed.store().snapshot(); const N = clone(D); N.id = defId(); N.uid = uid(); N.rev = 1; N.name = freeName(D.name || 'Macro'); doc().macro.defs.push(N); m.type = PRE + N.id; describeAll();
    const ok = commit(); if (ok) ed.toast('This copy is now “' + N.name + '”, with an inside of its own.'); return ok;
  }
  function uniqueHere() { const p = S.path, id = p[p.length - 1].id; flush(); enter(p.slice(0, -1), true); if (!unique(id)) return; enter(p.slice(0, -1).concat({ id, ref:refOf(modOf(id)) })); ed.store().touch(); }
  function detach(id) {
    const m = modOf(id), D = m && isMac(m.type) && defOf(refOf(m)), d = doc(), root = !inside(); if (!D) return false;
    ed.store().snapshot(); flush();
    // the open sheet as a small patch of its own, so one tested function does it on every sheet (the strips stand in as modules)
    const q = split(here(), false, defOf), ends = [IN, OUT].map(e => ({ id:e, type:'@', params:{} })), kid = q.ends.filter(c => q.inst.some(I => I.id === c.from[0] || I.id === c.to[0])), other = q.ends.filter(c => !kid.includes(c));
    const pk = M.pack({ format:ed.format, modules:q.modules.concat(ends), cables:q.cables, groups:arr(d.groups), macro:{ v:M.V, xv:M.XV, defs:source().macro.defs, inst:q.inst, cables:q.macCables.concat(kid) } }, null, packOpt());
    if (!pk.ok) { ed.toast(sentence(pk.errs)); return false; }
    const ren = M.detach(pk.doc, [id]), U = M.unpack(pk.doc), nid = new Map(); for (const v of ren.values()) nid.set(v, root ? v : nextId());
    const nm = e => nid.has(e[0]) ? [nid.get(e[0]), e[1]] : e, old = new Map([...ren].map(([a, b]) => [nid.get(b), a.slice(id.length + 1)])), P = m.pos, flatOld = new Map([...ren].map(([a, b]) => [nid.get(b), a]));
    const wasIn = new Map(D.modules.map(x => [x.id, x])), pts = new Map();
    for (const c of arr(D.cables)) if (c.pts) pts.set(ckey({ from:[id + '/' + c.from[0], c.from[1]], to:[id + '/' + c.to[0], c.to[1]] }), c.pts.map(p => [p[0] + P[0], p[1] + P[1]]));
    const ids = new Set(nid.values()), made = [], stay = new Map(d.modules.map(x => [x.id, x]));
    for (const x of U.modules) { if (isEnd(x.id)) continue; if (!nid.has(x.id)) { continue; } const w = wasIn.get(old.get(nid.get(x.id))); x.id = nid.get(x.id); x.collapsed = !!(w && w.collapsed); if (w && w.view) x.view = w.view; if (!root && x.params) delete x.params._bn; made.push(x); }
    const flat = new Set(); for (const c of arr(S.flat.cables)) if (c.fb === true) flat.add(ckey(c));
    const cabs = arr(U.cables).concat(arr(U.macro && U.macro.cables)).map(c => { const o = { from:nm(c.from), to:nm(c.to) }, back = e => flatOld.has(e[0]) ? [flatOld.get(e[0]), e[1]] : e, k = ckey({ from:back(o.from), to:back(o.to) });
      const same = d.cables.find(y => ckey(y) === ckey(o)); if (same) return same; const n = Object.assign({}, c, o); delete n.fb; if (root && flat.has(k)) n.fb = true; if (pts.has(k)) n.pts = pts.get(k);
      else { const y = d.cables.find(z => z.pts && (z.from[0] === id && z.to[0] === n.to[0] && z.to[1] === n.to[1] || z.to[0] === id && z.from[0] === n.from[0] && z.from[1] === n.from[1])); if (y) n.pts = clone(y.pts); } return n; });
    d.modules = d.modules.filter(x => x !== m).concat(made); d.cables = cabs.filter(c => (stay.has(c.from[0]) && c.from[0] !== id || ids.has(c.from[0]) || isEnd(c.from[0])) && (stay.has(c.to[0]) && c.to[0] !== id || ids.has(c.to[0]) || isEnd(c.to[0]))).concat(other);
    d.groups = arr(U.groups).map(g => { const mine = arr(g.modules).some(x => nid.has(x)); g.modules = arr(g.modules).map(x => nid.has(x) ? nid.get(x) : x); if (mine) { g.collapsed = false; if (!root) g.id = ed.newId('g'); } return g; });
    for (const g of d.groups) if (arr(g.modules).includes(id)) g.modules = g.modules.filter(x => x !== id).concat(made.map(x => x.id));
    const tgt = new Map(); for (const k of arr(D.knobs)) { const t = arr(k.to)[0]; if (t && arr(k.to).length === 1) { for (const [n, o] of old) if (o === t.id) tgt.set(k.id, { id:n, p:t.p }); } }
    // (a knob that moves a knob of a macro inside: that one came apart as well, so on to the control it stood for)
    const under = (d, kid, pre, n) => { const k = d && arr(d.knobs).find(x => x.id === kid), t = k && arr(k.to).length === 1 && +k.to[0].same >= .5 ? k.to[0] : null, x = t && arr(d.modules).find(y => y.id === t.id); return !x || n > 8 ? null : x.type === 'macro' ? under(defOf(x.ref), t.p, pre + x.id + '/', n + 1) : { at:pre + x.id, p:t.p }; };
    if (root) repoint(new Set([id]), (i, p) => { if (tgt.has(p)) return tgt.get(p); const u = under(D, p, '', 0); if (u) for (const [n, o] of old) if (o === u.at) return { id:n, p:u.p }; return null; });
    else { for (const k of arr(curDef().knobs)) k.to = arr(k.to).map(t => { if (t.id !== id) return t; const g = tgt.get(t.p); S.driven.delete(id + '\n' + t.p); if (!g) return null; S.driven.set(g.id + '\n' + g.p, (made.find(x => x.id === g.id) || { params:{} }).params[g.p]); return Object.assign({}, t, g); }).filter(Boolean); curDef().knobs = curDef().knobs.filter(k => k.to.length); }
    // a label that was private gets its own letter back when nothing else in the patch uses it
    for (const x of made) if (x.type === 'send' || x.type === 'recv') { const w = wasIn.get(old.get(x.id)); if (!w || x.text === w.text && x.params.lab === (w.params || {}).lab) continue; const k = ed.srKey(w); if (!k || d.modules.concat(S.flat.modules).some(y => !ids.has(y.id) && y.id !== id && (y.type === 'send' || y.type === 'recv') && ed.srKey(y) === k)) continue;
      x.params.lab = num((w.params || {}).lab) ? w.params.lab : 1; if (w.text === undefined) delete x.text; else x.text = w.text; }
    ed.clearSel(); ed.renderAll(); for (const g of d.groups) if (arr(g.modules).some(x => ids.has(x))) ed.groupBox(g);   // (drawn first: the group's box is measured from its modules and belongs to the same step)
    const r2 = new Map(); for (const q of root ? [''] : S.uses.get(curDef().id) || []) for (const [a, b] of ren) r2.set(q + a, q + nid.get(b));
    if (!commit(r2)) return false;
    ed.renderAll(); for (const x of made) ed.setSel(x.id, true);
    ed.store().touch(); if (root) ed.send.deck(); ed.toast('Detached: ' + plural(made.length, 'ordinary module') + ' in a group.'); return true;
  }
  async function renameMacro(ref) {
    const D = defOf(ref); if (!D) return; const nm = await ed.ask('Macro name (every copy shows it)', { input:D.name || '', ok:'Rename', label:'Macro name' }); if (nm == null || !nm.trim() || nm.trim() === D.name || defOf(ref) !== D) return;
    ed.store().snapshot(); const d = defOf(ref); d.name = nm.trim().slice(0, 40); if (!curDef() || curDef() !== d) d.rev = (d.rev | 0) + 1; describeAll(); commit(); ed.renderAll(); chrome(); ed.store().touch();
  }

  /* ── inside: jacks and knobs of the open macro ── */
  // Is this jack or knob of the open macro used by a cable (or a knob) where it is placed? Then it can't go: that would drop the cable
  function wired(port) {
    const ref = curDef().id, look = (mods, cables, D) => { const ids = new Set(mods.filter(m => isMac(m.type) ? refOf(m) === ref : m.type === 'macro' && m.ref === ref).map(m => m.id)); if (!ids.size) return false;
      return cables.some(c => ids.has(c.to[0]) && c.to[1] === port || ids.has(c.from[0]) && c.from[1] === port) || !!D && (['in', 'out'].some(s => arr(D.ports && D.ports[s]).some(p => arr(p.to).some(t => ids.has(t[0]) && t[1] === port))) || arr(D.knobs).some(k => arr(k.to).some(t => ids.has(t.id) && 'p:' + t.p === port))); };
    return look(S.root.modules, S.root.cables) || defs().some(x => x !== curDef() && look(arr(x.modules), arr(x.cables), x));
  }
  const redraw = () => { describeAll(); if (!commit()) return; ed.renderAll(); chrome(); ed.store().touch(); };
  function addKnob(id, key) {
    const d = curDef(), m = modOf(id), D = ed.MODULES[m.type], sp = D.params[key]; if (driver(id, key)) return; if (arr(d.knobs).length >= M.LIMITS.knobs) { ed.toast(SAY.knobs); return; }
    ed.store().snapshot(); const ks = d.knobs = arr(d.knobs).slice(), used = new Set(ks.map(k => k.id)), ds = ed.deckDesc(m, key), names = new Set(ks.map(k => k.n)); let n = 1; while (used.has('k' + n)) n++;
    let l = ed.plabel(m.type, key); if (names.has(l)) l = (ed.modName(m) + ' ' + l).slice(0, 40);
    const q = { id:'k' + n, n:l, r:[sp[1], sp[2], sp[3]], dv:m.params[key] }; for (const f of ['o', 'fk', 'ft']) if (ds[f]) q[f] = ds[f]; q.to = [{ id, p:key, same:1, t:[sp[1], sp[2], sp[3]] }]; ks.push(q); S.driven.set(id + '\n' + key, m.params[key]);
    redraw(); ed.toast('“' + l + '” is now a knob on the macro.');
  }
  function dropKnob(k) {
    const d = curDef(); if (wired('p:' + k.id)) { ed.toast('A cable goes into this knob outside. Take the cable off first.', 4500); return; }
    ed.store().snapshot(); for (const t of arr(k.to)) S.driven.delete(t.id + '\n' + t.p); d.knobs = d.knobs.filter(q => q !== k);   // (the control keeps what this copy has; the others follow it)
    const gone = new Set(S.root.modules.filter(m => isMac(m.type) && refOf(m) === d.id).map(m => m.id)), D = doc(); if (arr(D.deck).some(q => gone.has(q.id) && q.p === k.id)) { D.deck = D.deck.filter(q => !(gone.has(q.id) && q.p === k.id)); setTimeout(() => ed.send.deck(true), 0); }
    redraw(); ed.toast(places(d.id) > 1 ? 'No longer a knob. Every copy now has this copy’s setting.' : 'No longer a knob.');
  }
  async function rename(o, what) { const nm = await ed.ask(what + ' name', { input:o.n || '', ok:'Rename', label:what + ' name' }); if (nm == null || !nm.trim() || nm.trim() === o.n || !S.on) return; ed.store().snapshot(); o.n = nm.trim().slice(0, 40); redraw(); }
  function move(L, o, by) { const i = L.indexOf(o), j = i + by; if (i < 0 || j < 0 || j >= L.length) return; ed.store().snapshot(); L.splice(i, 1); L.splice(j, 0, o); redraw(); }
  const knobItems = k => { const L = curDef().knobs, i = L.indexOf(k); return [['§Set by “' + k.n + '”, a knob of this macro'], ['Rename the knob “' + k.n + '”…', () => rename(k, 'Knob')], ...(i > 0 ? [['Move the knob up', () => move(L, k, -1)]] : []), ...(i < L.length - 1 ? [['Move the knob down', () => move(L, k, 1)]] : []), ['Stop showing it as a knob', () => dropKnob(k)]]; };
  function portMenu(side, p, x, y) {
    const L = curDef().ports[side], i = L.indexOf(p); if (ed.playBlocked()) return;
    ed.showMenu(x, y, [['§Jack “' + p.n + '”'], ['Rename…', () => rename(p, 'Jack')], ...(i > 0 ? [['Move up', () => move(L, p, -1)]] : []), ...(i < L.length - 1 ? [['Move down', () => move(L, p, 1)]] : []),
      ['Remove this jack', () => { if (wired(p.id)) { ed.toast('A cable uses this jack outside. Take the cable off first.', 4500); return; } ed.store().snapshot(); const e = side === 'in' ? IN : OUT; doc().cables = doc().cables.filter(c => !(c.from[0] === e && c.from[1] === p.id || c.to[0] === e && c.to[1] === p.id)); L.splice(L.indexOf(p), 1); redraw(); }]]);
  }
  // A cable with an end on a strip. ends: may it be? place: the '+' of a strip becomes a new jack (after the undo step was taken)
  function ends(from, to) {
    if (!inside() || !isEnd(from[0]) && !isEnd(to[0])) return true;
    if (isEnd(from[0]) && isEnd(to[0])) { ed.toast('Connect a jack of a module to the edge, not one edge to the other.'); return false; }
    if (from[0] === IN && doc().cables.some(c => c.from[0] === IN && c.to[0] === to[0] && c.to[1] === to[1])) { ed.toast(SAY.jack); return false; }
    if (from[0] === IN && String(to[1]).startsWith('p:') && driver(to[0], to[1].slice(2))) { ed.toast('A knob already sets that control: its own jack outside moves it.', 4500); return false; }
    const L = curDef().ports[from[0] === IN ? 'in' : 'out']; if ((from[1] === NEW || to[1] === NEW) && L.length >= M.LIMITS.ports) { ed.toast(SAY.ports); return false; }
    return true;
  }
  function place(from, to) {
    if (!inside()) return; const e = from[0] === IN ? from : to[0] === OUT ? to : null; if (!e || e[1] !== NEW) return;
    const side = e[0] === IN ? 'in' : 'out', o = side === 'in' ? to : from, P = curDef().ports, m = modOf(o[0]), D = ed.MODULES[m.type], sl = String(o[1]).startsWith('p:'), kind = sl ? 'cv' : (side === 'in' ? D.inputs : D.outputs)[o[1]] || 'cv', used = new Set([...P.in, ...P.out].map(p => p.id)), base = o[1].replace(/R$/, '');
    let id = null; const tw = (s, r) => arr(P[side]).find(p => doc().cables.some(c => { const a = side === 'in' ? c.from : c.to, b = side === 'in' ? c.to : c.from; return a[0] === e[0] && a[1] === p.id && b[0] === o[0] && b[1] === s; }) && !!p.id.endsWith('R') === r);
    if (/R$/.test(o[1])) { const l = tw(base, false); if (l && !used.has(l.id + 'R')) id = l.id + 'R'; }   // (the right side of a jack that is already out: it takes that one's id with an R)
    if (!id && !used.has(side) && kind === 'audio' && !/R$/.test(o[1])) id = side;
    if (!id) { let n = 1; while (used.has('p' + n) || used.has('p' + n + 'R')) n++; id = 'p' + n; }
    P[side].push({ id, n:(ed.modName(m) + ' ' + (sl ? ed.plabel(m.type, o[1].slice(2)) : ed.portName(m.type, o[1], side))).slice(0, 40), kind, to:[] }); e[1] = id; describeAll(); chrome();
  }

  /* ── what is drawn ── */
  const CSS = `.node.mac{border-top:7px double var(--gate)!important}
.node > header .mcnt{flex:none; font-size:12px; font-weight:700; color:var(--gate)}
.node > header .mtag{flex:none; display:flex; flex-direction:column; align-items:center; gap:1px; line-height:1.1}
.node > header .mpoly{padding:0 3px; border:1px solid var(--gate); font-size:10px; font-weight:700; line-height:12px} .node > header .mpoly[hidden]{display:none}
.node > header .mopen{flex:none; height:24px; padding:0 7px; border:1px solid var(--edge); background:var(--panel); color:var(--ink); font-size:11px; font-weight:700; letter-spacing:.05em; line-height:1}
.node > header .mopen:hover{background:var(--panel-2)}
.node.mac > .body > .status{padding-top:5px; border-top:1px solid color-mix(in srgb, var(--edge) 25%, transparent)}
.row.setby > .rng, .row.setby > .val, .row.setby > select{opacity:.5} .row.setby{cursor:pointer} .row.setby input, .row.setby select{pointer-events:none}
.row.setby > .setn{grid-column:1 / -1; font-size:11.5px; line-height:14px; color:var(--muted); margin-top:-5px} .node.nar .row.setby > .setn{grid-area:auto / 1 / auto / -1; margin-top:0}
.mcrumb{display:inline-flex; align-items:center; gap:6px; min-width:0} .mcrumb[hidden], .mnote[hidden]{display:none!important}
.mcrumb .tb{min-width:0; max-width:190px} .mcrumb .tb > span{overflow:hidden; text-overflow:ellipsis} .mcrumb .here{border-color:var(--gate)!important; border-width:2px; font-weight:700; padding:5px 10px}
.inmac .bar .pname, .inmac .bar .vsep{display:none}
body.inmac{grid-template-rows:auto auto minmax(0,1fr)}
.mnote{display:flex; flex-wrap:wrap; align-items:center; gap:4px 12px; padding:4px 12px; border-bottom:1px solid var(--edge); background:color-mix(in srgb, var(--gate) 13%, var(--panel)); font-size:12.5px; min-width:0; z-index:5; position:relative}
.mnote b{font-weight:700} .mnote .sp{flex:1}
.mstrip{position:absolute; top:0; bottom:0; width:116px; z-index:3; background:var(--panel); display:flex; flex-direction:column; overflow:hidden auto; overscroll-behavior:contain; touch-action:pan-y}
.mstrip.in{left:0; border-right:2px solid var(--gate)} .mstrip.out{right:0; border-left:2px solid var(--gate)}
.mstrip .msh{flex:none; border:0!important; border-bottom:2px solid var(--gate)!important; background:color-mix(in srgb, var(--gate) 13%, var(--panel))!important; color:var(--ink); font-size:12.5px; font-weight:700; letter-spacing:.06em; padding:4px 8px; text-align:left; cursor:default}
.mstrip .port{height:auto; min-height:32px; padding:2px 6px 2px 0; gap:6px; flex:none; margin:0} .mstrip.in .port{flex-direction:row-reverse; padding:2px 0 2px 6px} .mstrip .port.new{order:9; margin-top:6px}
.mstrip .port .pl{flex:1; min-width:0; overflow:hidden; text-overflow:ellipsis; line-height:1.15; cursor:pointer; border:0!important; background:none!important; color:var(--ink); padding:4px 0; font-size:12.5px; text-align:left} .mstrip.in .port .pl{text-align:right}
.mstrip .port.new .pl{color:var(--muted); cursor:default} .mstrip .port.new .jack{opacity:.75}
.embed .mstrip, .mstrip{touch-action:pan-y}
.mkbtn{display:none} body.mkable .mkbtn{display:inline-flex; border-color:var(--gate)!important; border-width:2px; font-weight:700}
.mkchip{display:none}
.inmac .hint{margin-left:116px} .inmac .cablechip{top:auto; bottom:12px}
.mksheet{width:min(520px, 94vw); max-height:min(760px, 92vh); display:flex; flex-direction:column; gap:0; padding:0; border:2px solid var(--edge)}
.mksheet h2{margin:0; padding:10px 14px; font-size:16px; border-bottom:2px solid var(--gate)} .mksheet .mkb{flex:1; min-height:0; overflow-y:auto; overscroll-behavior:contain; padding:12px 14px; display:grid; gap:6px; align-content:start}
.mksheet h3{margin:12px 0 0; font-size:13px} .mksheet .mks{font-size:12.5px; color:var(--muted); line-height:1.35} .mksheet .mks.warn{color:var(--ink); border-left:3px solid var(--gate); padding-left:8px}
.mkr{display:grid; grid-template-columns:28px minmax(0,1fr) auto auto; align-items:center; gap:6px; min-height:36px} .mkr input[type=checkbox]{-webkit-appearance:none; appearance:none; width:20px; height:20px; margin:0 4px; padding:0; border:1.5px solid var(--edge); border-radius:0; background:var(--panel); position:relative; cursor:pointer}
.mkr input[type=checkbox]:checked{background:var(--ink); border-color:var(--ink)} .mkr input[type=checkbox]:checked::after{content:''; position:absolute; left:5px; top:1px; width:5px; height:10px; border:solid var(--panel); border-width:0 2px 2px 0; transform:rotate(45deg)}
.mkr input[type=checkbox]:disabled{opacity:.5; cursor:default} .mkr input[type=checkbox]:focus-visible{outline:2px solid var(--gate); outline-offset:2px}
.mkr input[type=text], .mksheet .dlginput{width:100%; min-width:0; height:32px; padding:4px 8px; border:1px solid var(--edge); background:var(--panel); color:var(--ink)}
.mkr .mkw{font-size:11.5px; color:var(--muted); white-space:nowrap} .mkr .mku{display:flex; gap:4px} .mkr .mku button{width:32px; height:32px; padding:0; border:1px solid var(--edge); background:var(--panel)} .mkr .mku button:disabled{opacity:.3}
.mkr.off input[type=text]{opacity:.45} .mksheet .dlgbtns{padding:10px 14px; border-top:1px solid var(--edge)}
@media (pointer:coarse){ .node > header .mopen{height:40px; min-width:44px} .mstrip .port{min-height:40px} .mnote .tb{min-height:36px} .mkr{min-height:42px} .mkr .mku button, .mkr input[type=text], .mksheet .dlginput{height:38px} .mkr .mku button{width:38px} }
@media (max-width:760px){
  .mstrip.shut{width:24px; overflow:hidden} .mstrip.shut .port{display:none} .mstrip.shut .msh{flex:1; writing-mode:vertical-rl; padding:8px 0; text-align:left; border-bottom:0!important; cursor:pointer; width:22px; font-size:12px}
  .mstrip.in.shut .msh{border-right:0!important}
  .mstrip .msh{cursor:pointer; min-height:32px} }
@media (max-width:640px), (pointer:coarse) and (max-width:1100px){
  .bar .mkbtn, body.mkable .bar .mkbtn{display:none} body.mkmany .mkchip{display:flex; position:absolute; left:50%; bottom:14px; width:max-content; max-width:calc(100% - 16px); transform:translateX(-50%); z-index:7; align-items:center; gap:10px; padding:6px 6px 6px 12px; border:2px solid var(--edge); background:var(--panel); font-size:13px; white-space:nowrap}
  .mkchip .tb{border-color:var(--gate)!important; border-width:2px; font-weight:700}
  .mcrumb{flex:0 1 auto} .mcrumb .up, .mcrumb .sl{display:none} .mcrumb .tb{max-width:150px; padding-left:9px; padding-right:9px}
  .inmac .hint{margin-left:28px} body.inmac.armed #toast{left:calc(50% - 48px)}   /* (clear of the open strip's jacks) */
  .mnote{padding:4px 8px; font-size:12px} .mnote .more{display:none} }
@media (min-width:641px){ .mcrumb .bk{display:none} } @media (pointer:coarse) and (max-width:1100px){ .mcrumb .bk{display:inline-flex} }
@media (max-width:400px){ .inmac .bar #zoomfit{display:none} .mcrumb .tb.here{padding-left:6px; padding-right:6px} .bar{gap:5px} }   /* (the name of the open macro needs the room; Fit is in the menu of the background) */
/* …waves' on-screen keys stand at the bottom: what is at the bottom edge goes above them */
:root:has(#keysdock:not([hidden])) :is(.mkchip, .inmac .cablechip){bottom:calc(var(--keysh, 150px) + 20px)!important} :root:has(#keysdock:not([hidden])) .mstrip.out{bottom:calc(var(--keysh, 60px) + 18px); border-bottom:2px solid var(--gate)}
@media (max-width:640px){ :root:has(#keysdock:not([hidden])) .mstrip.in{bottom:calc(var(--keysh, 150px) + 18px); border-bottom:2px solid var(--gate)} }
@media (max-width:480px){ .mksheet{width:100vw; max-height:none; height:100vh; height:100dvh; border:0} }`;
  const strips = {}; let crumb = null, note = null, mk = null, chip = null, handOpen = '';
  function shell() {
    if (crumb || !ed.bar) return; const st = document.createElement('style'); st.id = 'macroCss'; st.textContent = CSS; document.head.append(st);
    crumb = H('div', { class:'mcrumb', id:'mcrumb', role:'navigation', 'aria-label':'Where you are', hidden:true }); note = H('div', { class:'mnote', id:'mnote', hidden:true });
    const nm = ed.bar.querySelector('.pname'); if (nm) nm.after(crumb); else ed.bar.append(crumb); ed.split.before(note);
    mk = H('button', { class:'tb mkbtn', id:'mkmac', text:'Make macro', title:'Put the picked modules in one box you can use again' }); mk.addEventListener('click', () => ask([...ed.selected()])); const zc = ed.bar.querySelector('.zoomctl'); if (zc) zc.before(mk); else ed.bar.append(mk);
    chip = H('div', { class:'mkchip dock', id:'mkchip' }, H('span', { class:'n' }), H('button', { type:'button', class:'tb', text:'Make macro', onclick:() => ask([...ed.selected()]) })); chip.addEventListener('pointerdown', e => e.stopPropagation()); ed.ws.append(chip);
    for (const side of ['in', 'out']) {
      const head = H('button', { type:'button', class:'msh', text:side === 'in' ? 'In' : 'Out', title:side === 'in' ? 'What goes into this macro' : 'What comes out of this macro' }), el = H('div', { class:'mstrip dock shut ' + side, id:'mstrip-' + side, 'data-jackhost':'', hidden:true }, head);
      head.addEventListener('click', () => { if (narrow()) { handOpen = handOpen === side ? '' : side; fold(); } });
      el.addEventListener('pointerdown', e => e.stopPropagation()); el.addEventListener('dblclick', e => e.stopPropagation()); el.addEventListener('wheel', e => e.stopPropagation(), { passive:true }); el.addEventListener('contextmenu', e => { e.preventDefault(); e.stopPropagation(); });
      strips[side] = { strip:true, m:{ id:side === 'in' ? IN : OUT, type:'@' + side }, el, head, jacks:{}, title:side === 'in' ? 'the In side' : 'the Out side' }; ed.ws.append(el);
    }
  }
  const narrow = () => ed.ws.clientWidth < 760; let handling = '';
  function fold() { if (!strips.in) return; for (const s of ['in', 'out']) { const shut = narrow() && handling !== s && handOpen !== s; strips[s].el.classList.toggle('shut', shut); strips[s].head.setAttribute('aria-expanded', String(!shut)); } }
  const cable = dir => { handling = dir || ''; if (inside()) fold(); };   // (a cable is in the hand: from an output, the Out strip opens; from an input, In)
  function drawStrip(side) {
    const s = strips[side], id = s.m.id, dir = side === 'in' ? 'out' : 'in', L = curDef().ports[side]; for (const r of s.el.querySelectorAll('.port')) r.remove(); s.jacks = {};
    const row = (port, name, kind, isNew) => { const k = ed.kind(kind), j = H('span', { class:'jack', 'data-id':id, 'data-port':port, 'data-dir':dir, 'data-kind':k, role:'img', 'aria-label':(isNew ? 'New jack' : name) + ', ' + (side === 'in' ? 'into' : 'out of') + ' the macro', title:isNew ? 'Join a jack of a module to this to make a new jack on the macro' : name + ': ' + ed.kindWord[k] });
      s.jacks[dir + ':' + port] = j; j.addEventListener('pointerdown', e => { e.stopPropagation(); if (e.button !== 0) return; ed.jackDown(e, j); });
      const lb = H(isNew ? 'span' : 'button', { class:'pl', text:name, title:isNew ? '' : name + ' (rename, move, remove)' }), r = H('div', { class:'port' + (isNew ? ' new' : '') }, j, lb);
      if (!isNew) lb.addEventListener('click', e => { e.stopPropagation(); if (handling) return; const q = lb.getBoundingClientRect(), p = curDef() && curDef().ports[side].find(x => x.id === port); if (p) portMenu(side, p, q.left, q.bottom + 4); });
      return r; };
    s.el.append(row(NEW, 'New jack', 'audio', true), ...L.map(p => row(p.id, p.n, p.kind)));
  }
  function chrome() {
    if (!crumb) { if (!S.on && !ed.setting()) return; shell(); if (!crumb) return; }
    const on = S.on && inside(), d = on && curDef(); crumb.hidden = note.hidden = !on; for (const s of ['in', 'out']) strips[s].el.hidden = !on; document.body.classList.toggle('inmac', on); sel();
    if (!on) { handOpen = ''; return; }
    const names = ['Patch', ...S.path.map(p => (defOf(p.ref) || {}).name || 'Macro')], go = i => () => enter(S.path.slice(0, i)), kids = [H('button', { type:'button', class:'tb bk', id:'mback', text:'‹', 'aria-label':'Back to ' + names[names.length - 2], title:'Back (Esc)', onclick:back })];
    names.forEach((n, i) => { const last = i === names.length - 1; if (i) kids.push(H('span', { class:'sl', 'aria-hidden':'true', text:'/' })); kids.push(H('button', { type:'button', class:'tb ' + (last ? 'here' : 'up'), title:last ? n + ' (the whole path, and its name)' : 'Go to ' + n, ...(last ? { 'aria-current':'page' } : {}) }, H('span', { text:n }))); const b = kids[kids.length - 1];
      b.addEventListener('click', last ? () => { const r = b.getBoundingClientRect(); ed.showMenu(r.left, r.bottom + 4, [...names.slice(0, -1).map((q, k) => [(k ? '' : '‹ ') + q, go(k)]), ...(ed.play() ? [] : [['Rename “' + n + '”…', () => renameMacro(d.id)]])]); } : go(i)); });
    crumb.replaceChildren(...kids);
    const n = places(d.id), size = plural(doc().modules.length, 'module') + ' · ' + arr(d.ports.in).length + ' in, ' + arr(d.ports.out).length + ' out · ' + plural(arr(d.knobs).length, 'knob');
    note.replaceChildren(H('b', { text:'Editing ' + (d.name || 'Macro') + (n > 1 ? ': ' + n + ' places' : '') }), H('span', { class:'more', text:n > 1 ? 'Changes reach every copy.' : size }), H('span', { class:'sp' }), ...(n > 1 && !ed.play() ? [H('button', { type:'button', class:'tb small', id:'muniq', onclick:() => { if (!ed.playBlocked()) uniqueHere(); } }, 'Make ', H('span', { class:'more', text:'this one' }), ' unique')] : []));
    drawStrip('in'); drawStrip('out'); fold();
  }
  // The selection changed: is there something to make a macro from?
  function sel() { const n = ed.selected().size, can = n > 0 && ed.setting() && !ed.play(); document.body.classList.toggle('mkable', can); document.body.classList.toggle('mkmany', can && (n > 1 || ed.picking())); if (chip && can) chip.firstChild.textContent = n + ' picked'; if (can && !crumb) { shell(); sel(); } }
  // A box on the sheet: buildNode asks for its title-bar parts, and hands the finished node over
  function head(m) {
    if (!isMac(m.type)) return []; const D = ed.MODULES[m.type], cnt = H('span', { class:'mcnt', title:'How many copies of this macro the patch has' });
    const vc = ed.voices ? H('span', { class:'mpoly', text:'poly', hidden:true }) : null;
    return [H('span', { class:'mtag' }, cnt, vc), H('button', { type:'button', class:'mopen', text:'Open', 'aria-label':'Open ' + ed.modName(m), title:'Go inside this macro', ...(D && D.missing ? { disabled:true } : {}), onclick:e => { e.stopPropagation(); open(m.id); } })];
  }
  function dress(n) {
    const m = n.m;
    if (isMac(m.type)) {
      n.el.classList.add('mac'); n.foot = H('div', { class:'status' }); const b = n.el.querySelector('.body'); if (b) b.append(n.foot); badge(n); let tap = null;
      const ctl = e => e.target.closest('header, button, input, select, textarea, .val, .jack, .port, .csum .mk');
      n.el.addEventListener('dblclick', e => { if (ctl(e) || ed.finger(e)) return; e.preventDefault(); e.stopPropagation(); open(m.id); });
      n.el.addEventListener('pointerdown', e => { tap = e.pointerType === 'touch' && e.isPrimary && !ctl(e) ? { x:e.clientX, y:e.clientY, t:performance.now(), last:tap && tap.up ? tap : null } : null; });
      n.el.addEventListener('pointerup', e => { if (!tap || e.pointerType !== 'touch' || Math.hypot(e.clientX - tap.x, e.clientY - tap.y) > 10 || performance.now() - tap.t > 400) { tap = null; return; } const l = tap.last; if (l && tap.t - l.up < 450 && Math.hypot(tap.x - l.x, tap.y - l.y) < 30 && !handling) { tap = null; open(m.id); return; } tap.up = performance.now(); });
    }
    if (inside()) for (const key in n.ctl) { const k = driver(m.id, key), r = k && n.ctl[key].row; if (!r) continue; r.classList.add('setby'); r.append(H('span', { class:'setn', text:'Set by ' + k.n })); for (const x of r.querySelectorAll('input, select')) x.disabled = true;
      r.title = 'The macro’s knob “' + k.n + '” sets this. Click for its name and to change that.'; r.addEventListener('click', e => { if (e.target.closest('.jack') || ed.play()) return; e.preventDefault(); e.stopPropagation(); ed.showMenu(e.clientX, e.clientY, knobItems(driver(m.id, key))); }); n.ctl[key].typeBox = () => {}; n.ctl[key].reset = null; }
  }
  function badge(n) { const D = defOf(refOf(n.m)), k = D ? places(D.id) : 0, c = n.el.querySelector('.mcnt'); if (c) c.textContent = k > 1 ? '×' + k : ''; let some = '';
    const v = n.el.querySelector('.mpoly'); if (v) { const P = prefix() + n.m.id + '/', L = arr(S.flat.modules).filter(m => m.id.startsWith(P) && !/(^|\/)_/.test(m.id.slice(P.length)) && m.type !== 'send' && m.type !== 'recv'), on = L.filter(m => S.poly.has(m.id)), off = L.filter(m => !S.poly.has(m.id)), names = Q => { const u = [...new Set(Q.map(m => (ed.MODULES[m.type] || {}).label || m.type))]; return u.slice(0, 5).join(', ') + (u.length > 5 ? ' and more' : ''); };
      v.hidden = !on.length; if (on.length) { v.title = 'Runs once for every note you hold: ' + names(on) + '.' + (off.length ? ' Shared by all the notes: ' + names(off) + '.' : ''); some = ' · ' + (off.length ? on.length : 'all') + ' per voice'; } }
    if (n.foot) n.foot.textContent = D ? plural(arr(D.modules).length, 'module') + ' inside' + (k > 1 ? ' · used in ' + k + ' places' : '') + some : 'Missing macro'; }
  function badges() { for (const n of ed.nodes.values()) if (isMac(n.m.type)) badge(n); }

  const side = () => S.on && inside() && !narrow() ? 100 : 0;   // room Fit leaves for the strips on each side, over its own margin

  /* ── the menu's own lines ── */
  function menu(ids, id, key) {
    const out = [], n = ids.length, m = n === 1 && modOf(ids[0]);
    if (S.on && inside() && id && key && modOf(id)) { const k = driver(id, key), u = (ed.MODULES[modOf(id).type] || { ui:{} }).ui[key] || {}; if (k) out.push(...knobItems(k)); else if (!u.hide) out.push(['Show “' + ed.plabel(modOf(id).type, key) + '” as a knob', () => addKnob(id, key)]); }
    if (S.on && m && isMac(m.type)) { const D = defOf(refOf(m)); if (D) { out.push(['Open “' + (D.name || 'Macro') + '”', () => open(m.id)]); if (places(D.id) > 1) out.push(['Make unique (its own inside)', () => { if (unique(m.id)) { ed.renderAll(); ed.store().touch(); } }]);
      out.push(['Rename the macro “' + (D.name || 'Macro') + '”…', () => renameMacro(D.id)], ['Detach (back to ordinary modules)', () => detach(m.id)]); } }
    if (S.on && inside() && m && (m.type === 'send' || m.type === 'recv')) out.push([(m.open ? '✓ ' : '') + 'Shared with the patch (its label)', () => { ed.store().snapshot(); if (m.open) delete m.open; else m.open = 1; commit(); ed.store().touch(); ed.toast(m.open ? 'This label now works across the whole patch.' : 'This label now works only inside each copy.'); }]);
    if (n && ed.setting()) out.push(['Make macro from ' + (n === 1 ? 'this module' : 'these ' + n + ' modules') + '…', () => ask(ids)]);
    return out;
  }
  // On the background: another copy of a macro of this patch, and tidying the unused ones away
  function bgMenu(x, y, at) {
    if (!S.on) return []; const L = defs().filter(d => !inside() || true); if (!L.length) return []; const idle = L.filter(d => !places(d.id) && !(inside() && S.path.some(p => p.ref === d.id)));
    return [['Add a macro of this patch…', () => ed.showMenu(x, y, [['§In this patch'], ...L.map(d => [(d.name || 'Macro') + (places(d.id) ? ' (×' + places(d.id) + ')' : ' (not used)'), () => ed.addItem(PRE + d.id, ...at)]), ...(idle.length ? [['Remove ' + plural(idle.length, 'unused macro'), () => { ed.store().snapshot(); doc().macro.defs = defs().filter(d => !idle.includes(d)); describeAll(); commit(); ed.store().touch(); ed.toast('Removed. Undo brings ' + (idle.length === 1 ? 'it' : 'them') + ' back.'); }]] : [])])]];
  }

  /* ── the Make macro sheet ── */
  function ask(ids) {
    if (ed.playBlocked() || !ed.setting()) return; flush(); const P = plan(ids); if (P.err) { ed.toast(P.err, 5000); return; } shell();
    const name = H('input', { type:'text', class:'dlginput', value:P.name, maxlength:'40', 'aria-label':'Macro name' }), jk = H('div', { class:'mkj' }), kn = H('div', { class:'mkk' }), warn = H('div', { class:'mks warn', hidden:true }), ok = H('button', { class:'tb on', id:'mkok', text:'Make' }), no = H('button', { class:'tb', text:'Cancel' }); let all = false;
    const line = (o, L, what, redo) => { const c = H('input', { type:'checkbox', 'aria-label':'Use ' + o.n }), t = H('input', { type:'text', value:o.n, maxlength:'40', 'aria-label':what + ' name' }), mv = by => { let i = L.indexOf(o), j = i + by; while (L[j] && L[j].side !== o.side) j += by; if (!L[j]) return; L.splice(i, 1); L.splice(j, 0, o); redo(); }; c.checked = o.on || !!o.lock; c.disabled = !!o.lock; if (o.lock) c.title = 'A cable uses this, so it stays';
      t.addEventListener('input', () => { o.n = t.value; }); const r = H('div', { class:'mkr' + (c.checked ? '' : ' off') }, c, t, H('span', { class:'mkw', text:o.lock ? 'has a cable' : o.deck ? 'bottom panel' : o.learn ? 'MIDI' : '' }), H('span', { class:'mku' }, H('button', { type:'button', text:'↑', 'aria-label':'Move up', onclick:() => mv(-1) }), H('button', { type:'button', text:'↓', 'aria-label':'Move down', onclick:() => mv(1) })));
      c.addEventListener('change', () => { o.on = c.checked; r.classList.toggle('off', !c.checked); tell(); }); return r; };
    const tell = () => { const w = [], gone = P.knobs.filter(k => k.deck && !k.on && !k.lock).length, a = P.knobs.filter(k => k.on || k.lock).length; if (P.left.length) w.push([...new Set(P.left.map(m => ed.leave[m.type] || ed.modName(m)))].join(' and ') + ' stays outside; its cables go to the macro’s jacks.'); if (P.shared.length) w.push('A Send or Receive keeps its label for the whole patch, because its partner stays outside.'); if (gone) w.push(plural(gone, 'control') + ' will leave the bottom panel, because ' + (gone === 1 ? 'it is' : 'they are') + ' not ticked here.'); if (a > M.LIMITS.knobs) w.push('Up to 16 knobs: untick ' + (a - M.LIMITS.knobs) + '.'); warn.replaceChildren(...w.map(t => H('div', { text:t }))); warn.hidden = !w.length; ok.disabled = a > M.LIMITS.knobs; };
    const dj = () => jk.replaceChildren(...['in', 'out'].flatMap(s => { const L = P.jacks.filter(j => j.side === s); return [H('div', { class:'mks', text:(s === 'in' ? 'In' : 'Out') + (L.length ? '' : ': none') }), ...L.map(j => line(j, P.jacks, 'Jack', dj))]; }));
    const dk = () => { const L = P.knobs.filter(k => all || k.on || k.lock || k.shown); for (const k of L) k.shown = true; const more = P.knobs.length - L.length; kn.replaceChildren(...(L.length ? L.map(k => line(k, P.knobs, 'Knob', dk)) : [H('div', { class:'mks', text:'None yet.' })]), ...(more ? [H('button', { type:'button', class:'tb small', id:'mkmore', text:'Show ' + plural(more, 'more control'), onclick:() => { all = true; dk(); } })] : [])); };
    const box = H('div', { class:'dlg mksheet', role:'dialog', 'aria-modal':'true', 'aria-label':'Make macro' }, H('h2', { text:'Make macro' }), H('div', { class:'mkb' }, H('div', { class:'mks', text:plural(P.mods.length, 'module') + ' in one box you can use again. The sound stays the same.' }), H('label', { class:'mks' }, 'Name', name), warn, H('h3', { text:'Jacks' }), jk, H('h3', { text:'Knobs' }), H('div', { class:'mks', text:'The controls shown on the box. You can add more later, inside.' }), kn), H('div', { class:'dlgbtns' }, no, ok)), ov = H('div', { class:'dlgov', id:'mkdlg' }, box);
    const done = go => { window.removeEventListener('keydown', key, true); ov.remove(); if (!go) return; P.name = name.value; const X = create(P); if (X) ed.toast('“' + (ed.modName(modOf(X))) + '” is a macro. Open goes inside; Duplicate makes another copy.', 4500); };
    const key = e => { if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); done(false); } else if (e.key === 'Enter' && e.target === name) { e.preventDefault(); e.stopPropagation(); if (!ok.disabled) done(true); } };
    window.addEventListener('keydown', key, true); ok.addEventListener('click', () => done(true)); no.addEventListener('click', () => done(false)); dj(); dk(); tell(); document.body.append(ov); if (!matchMedia('(pointer: coarse)').matches) { name.focus(); name.select(); }
  }

  /* ── telemetry: flat ids -> ids of the open sheet (an instance's jacks and knobs from the modules they stand for) ── */
  function local(id) { if (!S.on) return id; const P = prefix(); if (P && !id.startsWith(P)) return null; const r = id.slice(P.length); return r.includes('/') ? null : r; }
  function telIds(L) { if (!S.on || !Array.isArray(L)) return L; const o = []; for (const e of L) { const id = local(e[0]); if (id != null) o.push([id].concat(e.slice(1))); } return o; }
  function telMods(L) { if (!S.on || !Array.isArray(L)) return L; const o = telIds(L); for (const e of L) { const t = S.tel.get('p\n' + e[0] + '\n' + e[1]); if (t) o.push([t[0], t[1], e[2]]); } return o; }
  function telJacks(L) { if (!S.on || !Array.isArray(L)) return L; const o = telIds(L); for (const e of L) { const t = S.tel.get(e[1] + '\n' + e[0] + '\n' + e[2]); if (t) o.push([t[0], e[1], t[1], e[3]]); } return o; }
  function bnMap() { const o = new Map(); for (const [id, n] of M.bnMap(S.flat, ed.MODULES)) { const l = local(id); if (l != null) o.set(l, n); } return o; }
  const bnUsed = () => [...M.bnMap(S.flat, ed.MODULES).values(), ...doc().modules.map(m => (m.params && m.params._bn) | 0)];   // (the numbers inside macros count too)
  // Show a module by its id on the patch's own sheet (the host asks; a generated one: the instance it is in)
  function reveal(id) { const r = String(id).split('/')[0]; if (S.on && inside()) enter([]); return r; }

  addEventListener('resize', () => { if (inside()) fold(); });
  return { get on() { return S.on; }, get inside() { return S.on && inside(); }, get flat() { return S.flat; }, get path() { return S.path; }, isMac, adopt, edit, commit:() => commit(), flush, stored, source:() => clone(source()), param, mirror, rootParam, rootMod, open, back, enter, modId, canAdd, stamp,
    plan, create, ask, unique, uniqueHere, detach, renameMacro, addKnob, dropKnob, driver, ends, place, end:id => S.on && inside() ? id === IN ? strips.in : id === OUT ? strips.out : null : null,
    endKind:(id, port) => { const d = curDef(), p = d && arr(d.ports[id === IN ? 'in' : 'out']).find(q => q.id === port); return p ? p.kind : null; }, endName:(id, port) => { const d = curDef(), p = d && arr(d.ports[id === IN ? 'in' : 'out']).find(q => q.id === port); return p ? p.n : 'New jack'; }, isEnd,
    cable, chrome, sel, side, head, dress, menu, bgMenu, telIds, telMods, telJacks, local, bnMap, bnUsed, reveal, places };
}
/* THE SETTING is one for both editors ('macros' on this device; inside Thunder Plus under its own name, as all the editors' keys). Read at the start and written by either; the other
   one, if it is open, hears of it through the storage event. Build 874 kept it in …chains' own settings: that value counts until the switch is used again. */
function setting(embed, on) {
  const p = embed ? 'thunderplus.' : '', k = p + 'macros';
  try { if (on !== undefined) { localStorage.setItem(k, on ? '1' : '0'); return !!on; } const v = localStorage.getItem(k); return v !== null ? v === '1' : !!(JSON.parse(localStorage.getItem(p + 'chains.settings') || '{}') || {}).macros; } catch (e) { return !!on; }
}
function onSetting(embed, fn) { addEventListener('storage', e => { if (e.key === (embed ? 'thunderplus.' : '') + 'macros') fn(e.newValue === '1'); }); }
const api = { make, setting, onSetting, instToMod, modToInst, split, PRE, IN, OUT, NEW };
if (typeof module === 'object' && module && module.exports) module.exports = api;
root.ThunderMacroUI = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
