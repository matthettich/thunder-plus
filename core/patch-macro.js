/* PATCH MACROS (docs/plans/MACROS-DESIGN.md, stage M2): one set of rules for reusable macros in a …chains or …waves patch. Pure functions: no DOM, no audio, no
   page state. Loaded as a plain script by the app page and by both editors (global ThunderMacro); the tests require() it. The worklets and the audio-thread core
   never load it: they are sent flat patches, as before.

   A patch with macros holds TWO things: the source (patch.macro: definitions, instances, the cables drawn to instances) and its flat copy, ordinary modules and
   cables whose ids contain '/', in patch.modules and patch.cables. Every build and the native apps play the flat copy; only this file writes it.

     unpack(doc)            stored patch -> source (the generated part taken out). A copy: nothing is shared with doc.
     pack(src, prev, o)     source -> stored patch, {ok:true, doc, warn} or {ok:false, errs}: refused whole, never half. prev: the stored patch before the edit (its
                            feedback marks carry over); o.table: the module table; o.lenient: an instance that cannot be expanded gives no modules instead of a refusal.
     expand(macro)          the generated modules, cables and groups of a source. A pure function of the source alone (no module table), so a module whose range
                            changes in a later build cannot make an old macro look edited. Output for a source never changes within one xv.
     verify(doc, table)     does the flat copy still match the source? Reports; changes nothing.
     migrate(doc, table)    on load: verify, and where an older build or a hand edit changed the inside of an instance, detach it (THE SOUND WINS: the flat copy is
                            kept, the instance becomes ordinary modules). In place. null when the patch has no macros (and then nothing at all is touched).
     knob / bypass          one knob move or bypass switch: the source and the flat copy change in the same call; returns [[id, name, value]] for one 'params' edit.
     fan(src, inst, k, v)   that list without changing anything.
     diff(a, b, table)      engine edits from one stored patch to the next (the page's chnDiff, with a change of type as remove + add).
     fbFix(cables)          the editors' feedback marks, here for the flat list.  bnMap(doc, table): the engine's BYP numbers.  check(src, o): what pack would refuse.

   The module table (o.table, verify's table) is the editor's or the engine's MODULES: type -> {inputs, outputs, params:{name:[default, min, max, step]}}. */
(function (root) {
'use strict';
const V = 1, XV = 1;
const LIMITS = { depth:4, idBytes:47, ports:16, knobs:16, targets:8, modules:512, warn:256, hard:4096, work:200000 };
// A crafted file can nest small definitions into millions of modules or cables. Sizes are added up BEFORE anything is built (defState), and jacks and cables made are counted (work):
// past either limit nothing is made ('huge'), so opening a song can neither hang nor run out of memory. Both are far above what pack accepts (512 modules).
const HUGE = {};
const HELPER_COLOR = '#8a73c9';
const isObj = v => !!v && typeof v === 'object' && !Array.isArray(v);
const arr = v => Array.isArray(v) ? v : [];
const num = v => typeof v === 'number' && v === v && v !== Infinity && v !== -Infinity;
function clone(v) {
  if (Array.isArray(v)) return v.map(clone); if (!v || typeof v !== 'object') return v;
  const o = {}; for (const k of Object.keys(v)) if (k !== '__proto__') o[k] = clone(v[k]); return o;
}
const isGen = id => typeof id === 'string' && id.indexOf('/') >= 0;
const rootOf = id => id.slice(0, id.indexOf('/'));
const okEnd = e => Array.isArray(e) && typeof e[0] === 'string' && typeof e[1] === 'string';
const okCable = c => isObj(c) && okEnd(c.from) && okEnd(c.to);
const ckey = (a, b) => a[0] + '\n' + a[1] + '\n' + b[0] + '\n' + b[1];
const cableKey = c => ckey(c.from, c.to);
const genCable = c => isGen(c.from[0]) || isGen(c.to[0]);
// An id an instance, a definition, an inner module, a port or a knob may have: text with none of the characters other code splits ids on (2.4), no blanks
const okName = s => typeof s === 'string' && s.length > 0 && s.length <= 40 && !/[\/.>:|#\s]/.test(s);
const okLocal = s => okName(s) && s[0] !== '_';   // ('_' starts a helper's id)
function bytes(s) { let n = 0; for (const ch of s) { const c = ch.codePointAt(0); n += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4; } return n; }
const posOf = p => [Array.isArray(p) && num(p[0]) ? p[0] : 0, Array.isArray(p) && num(p[1]) ? p[1] : 0];
const hasMacro = d => isObj(d) && isObj(d.macro);
const emptyMacro = m => !arr(m.defs).length && !arr(m.inst).length && !arr(m.cables).length;
// 'none': no macro section. 'newer': written by a later build (macro.v or macro.xv above this file's): played from its flat copy, never verified or re-expanded here.
function status(d) {
  if (!hasMacro(d)) return 'none';
  const m = d.macro; return (num(m.v) && m.v > V) || (num(m.xv) && m.xv > XV) ? 'newer' : 'ok';
}

/* ── FEEDBACK MARKS: the editors' fbFix (chains/index.html, waves/index.html), word for word in what it does; tests/macros-m2-expand.test.js holds the three to
   the same answers. On the flat list (3.3): a cable from a macro's output back to its input is a loop only if the two connect inside. ── */
const fbOk = c => !!(c && Array.isArray(c.from) && Array.isArray(c.to));
function fbReach(cables, a, b) {
  if (a === b) return true;
  const adj = new Map();
  for (const e of cables) if (fbOk(e) && e.fb !== true) { if (!adj.has(e.from[0])) adj.set(e.from[0], []); adj.get(e.from[0]).push(e.to[0]); }
  const seen = new Set([a]), q = [a];
  while (q.length) { const c = q.pop(); for (const t of adj.get(c) || []) { if (t === b) return true; if (!seen.has(t)) { seen.add(t); q.push(t); } } }
  return false;
}
function fbCyclic(cables) {
  const indeg = new Map(), adj = new Map();
  for (const e of cables) if (fbOk(e) && e.fb !== true) { const a = e.from[0], b = e.to[0]; if (a === b) return true;
    if (!adj.has(a)) adj.set(a, []); adj.get(a).push(b); indeg.set(b, (indeg.get(b) || 0) + 1); if (!indeg.has(a)) indeg.set(a, 0); }
  const q = [...indeg].filter(([, n]) => !n).map(([k]) => k); let done = 0;
  while (q.length) { const k = q.pop(); done++; for (const t of adj.get(k) || []) { indeg.set(t, indeg.get(t) - 1); if (!indeg.get(t)) q.push(t); } }
  return done < indeg.size;
}
function fbFix(cables) {
  const changed = [], ok = cables.filter(fbOk);
  const stale = ok.filter(c => c.fb === true && !fbReach(ok, c.to[0], c.from[0]));
  for (const c of stale) { delete c.fb; changed.push(c); }
  while (fbCyclic(ok)) {
    let pick = null;
    for (let i = ok.length - 1; i >= 0 && !pick; i--) { const c = ok[i]; if (c.fb !== true && fbReach(ok, c.to[0], c.from[0])) pick = c; }
    if (!pick) break;
    pick.fb = true; if (!changed.includes(pick)) changed.push(pick); else changed.splice(changed.indexOf(pick), 1);
  }
  return changed;
}
/* fbFix is not its own fixed point: a mark it sets early can be left without a loop by one it sets later, and the next run (every editor runs it on every load)
   would take that mark off again. A packed patch must open in any build with no mark changing, so pack runs it until nothing moves. */
function fbSettle(cables) { let n = 0; while (n < 16 && fbFix(cables).length) n++; return n; }

/* ── BYP NUMBERS as the engine gives them (ChainsEngine._bnMap): a module's own _bn (1-15, the first to claim it), else the lowest free number in patch order.
   Only modules with an audio In and an audio Out have one. Returns Map(id -> number). ── */
const bypOk = def => !!(def && def.inputs && def.inputs.in === 'audio' && def.outputs && def.outputs.out === 'audio');
function bnMap(doc, table) {
  const map = new Map(), used = new Set(), rest = [];
  for (const m of arr(doc && doc.modules)) { if (!isObj(m) || !bypOk(table && table[m.type])) continue; const n = (m.params && m.params._bn) | 0;
    if (n >= 1 && n <= 15 && !used.has(n)) { used.add(n); map.set(m.id, n); } else rest.push(m.id); }
  let k = 1; for (const id of rest) { while (k <= 15 && used.has(k)) k++; if (k > 15) break; used.add(k); map.set(id, k); }
  return map;
}

/* ── THE EXPANDER, xv 1 (3.2). FROZEN: tests/golden/macros-xv1.json holds its output. A change to what it makes for any source is a new xv with this function
   kept as it is, so that older patches still verify.
   Order (the engines break ties in the run order by patch order and add cables in list order):
     modules: instance by instance; an instance's inner modules in the definition's order, a nested macro expanded in place; then that instance's helpers.
     cables:  A every instance's inner cables (a definition's own, then its nested macros' in module order); B the drawn cables of macro.cables in order;
              C every instance's helper cables (knob helpers in the order made, then the bypass switches). Exact repeats are dropped.
   An instance that cannot be expanded (no definition, a definition that holds itself, nested deeper than 4, a malformed definition, an id used twice) gives
   NOTHING and is listed in `bad`. Limits that are policy (id length, counts) are listed in `errs` and the output is still made: pack refuses on them, verify
   does not care. ── */
function expand1(macro) {
  const out = { modules:[], cables:[], groups:[], bad:[], errs:[], inst:new Map(), drawn:[] };
  if (!isObj(macro)) return out;
  const defs = new Map();
  for (const d of arr(macro.defs)) { if (!isObj(d) || !okName(d.id)) { out.errs.push({ code:'def', def:isObj(d) ? d.id : undefined }); continue; }
    if (defs.has(d.id)) { out.errs.push({ code:'dupdef', def:d.id }); continue; } defs.set(d.id, d); }
  // A definition is usable when it is well formed, everything it nests is, and its nesting ends within the limit. (height: 1 = no macro inside)
  const state = new Map();
  // k: the instances one of it makes, itself included (a chain of definitions with no module in them is made of nothing else). No recursion: a file can hold a chain of any length.
  const known = id => {   // the answer for `id` if there is one now, null when its modules have to be read first
    if (state.has(id)) return state.get(id); const d = defs.get(id); if (d && Array.isArray(d.modules)) return null;
    const st = { ok:false, code:d ? 'def' : 'ref' }; state.set(id, st); return st; };
  const defState = id => {
    const now = known(id); if (now) return now;
    const on = new Set([id]), at = [], open = d => at.push({ id:d, mods:defs.get(d).modules, i:0, seen:new Set(), st:{ ok:true, h:1, n:0, k:1 } }); open(id);
    while (at.length) {
      const f = at[at.length - 1]; let down;
      for (; f.i < f.mods.length; f.i++) { const m = f.mods[f.i];
        if (!isObj(m) || !okLocal(m.id) || typeof m.type !== 'string' || f.seen.has(m.id.toLowerCase())) { f.st = { ok:false, code:'def' }; break; }
        if (m.type === 'macro') { const c = on.has(m.ref) ? { ok:false, code:'cycle' } : known(m.ref); if (!c) { down = m.ref; break; }   // (read that one first, then this module again)
          if (!c.ok) { f.st = { ok:false, code:c.code }; break; } if (c.h + 1 > f.st.h) f.st.h = c.h + 1; f.st.n += c.n; f.st.k += c.k; } else f.st.n++;
        f.seen.add(m.id.toLowerCase());
      }
      if (down !== undefined) { on.add(down); open(down); continue; }
      if (f.st.ok && f.st.h > LIMITS.depth) f.st = { ok:false, code:'depth' };
      else if (f.st.ok && (f.st.n > LIMITS.hard || f.st.k > LIMITS.hard)) f.st = { ok:false, code:'huge' };
      state.set(f.id, f.st); on.delete(f.id); at.pop();
    }
    return state.get(id);
  };
  // Policy, once per definition in use
  const told = new Set();
  const policy = d => {
    if (told.has(d.id)) return; told.add(d.id);
    const P = isObj(d.ports) ? d.ports : {}, e = code => out.errs.push({ code, def:d.id });
    if (arr(P.in).length > LIMITS.ports || arr(P.out).length > LIMITS.ports) e('ports');
    if (arr(d.knobs).length > LIMITS.knobs) e('knobs');
    const jack = new Set(), par = new Set(); let twice = false, two = false, many = false, badId = false;
    for (const side of ['in', 'out']) { const ids = new Set(); for (const p of arr(P[side])) { if (!isObj(p) || !okName(p.id) || ids.has(p.id)) { badId = true; continue; } ids.add(p.id);
      if (side === 'in') for (const t of arr(p.to)) if (okEnd(t)) { const k = t[0] + '\n' + t[1]; if (jack.has(k)) twice = true; jack.add(k); } } }
    const kid = new Set();
    for (const k of arr(d.knobs)) { if (!isObj(k) || !okLocal(k.id) || kid.has(k.id)) { badId = true; continue; } kid.add(k.id);
      if (arr(k.to).length > LIMITS.targets) many = true;
      for (const t of arr(k.to)) if (isObj(t)) { const q = t.id + '\n' + t.p; if (par.has(q)) two = true; par.add(q); } }
    if (twice) e('jack'); if (two) e('param'); if (many) e('targets'); if (badId) e('name');
  };

  // The tree of instances: a node per instance, root or nested
  const instIds = new Set(), roots = new Map(), nodes = [];
  const knobRange = k => { const r = arr(k.r), a = num(r[0]) ? r[0] : 0, b = num(r[1]) ? r[1] : 1; return a < b ? [a, b] : a > b ? [b, a] : [a, a]; };
  const build = (def, prefix, from, origin, rootN) => {
    const P = isObj(def.ports) ? def.ports : {}, n = { def, prefix, mods:new Map(), kb:new Map(), pin:new Map(), pout:new Map(), feed:{ in:[], inR:[] }, origin, flats:[], kids:[] };
    const R = rootN || n; n.root = R; if (!rootN) { n.all = []; n.helpers = []; n.hc = []; n.bn = isObj(from.bn) ? from.bn : {}; }
    nodes.push(n); policy(def);
    for (const p of arr(P.in)) if (isObj(p) && okName(p.id) && !n.pin.has(p.id)) n.pin.set(p.id, arr(p.to).filter(okEnd));
    for (const p of arr(P.out)) if (isObj(p) && okName(p.id) && !n.pout.has(p.id)) n.pout.set(p.id, arr(p.to).filter(okEnd));
    n.byp = def.byp === true && n.pin.has('in') && n.pout.has('out'); n.bypOn = n.byp && +from.byp >= .5;
    const K = isObj(from.k) ? from.k : {}, KN = isObj(from.kn) ? from.kn : {};
    for (const k of arr(def.knobs)) { if (!isObj(k) || !okLocal(k.id) || n.kb.has(k.id)) continue;
      const [lo, hi] = knobRange(k); let v = num(K[k.id]) ? K[k.id] : num(k.dv) ? k.dv : lo; v = v < lo ? lo : v > hi ? hi : v;
      const f = Math.round(+KN[k.id]) || 0;
      n.kb.set(k.id, { knob:k, lo, hi, v, kn:f >= 1 && f <= 8 ? f : 0, srcs:[], base:null }); }
    for (const m of def.modules) {
      const id = prefix + '/' + m.id;
      if (m.type === 'macro') { const p = posOf(m.pos), kid = build(defs.get(m.ref), id, m, [origin[0] + p[0], origin[1] + p[1]], R); n.mods.set(m.id, { node:kid }); n.kids.push(kid); continue; }
      const flat = {}, p = posOf(m.pos);
      for (const k of Object.keys(m)) {
        if (k === 'id') flat.id = id; else if (k === 'pos' || k === 'collapsed' || k === 'open' || k === '__proto__') continue;
        else if (k === 'params') flat.params = isObj(m.params) ? clone(m.params) : {}; else flat[k] = clone(m[k]);
      }
      flat.pos = [origin[0] + p[0], origin[1] + p[1]]; flat.collapsed = true; if (!flat.params) flat.params = {};
      // PRIVATE LABELS (3.8): a Send or Receive inside a macro pairs only inside its own instance, unless the definition marks it open
      if ((m.type === 'send' || m.type === 'recv') && !(+m.open >= .5)) {
        const l = typeof flat.params.lab === 'number' ? Math.round(flat.params.lab) || 0 : 1, t = typeof m.text === 'string' ? m.text.trim().toLowerCase() : '';
        const key = l >= 1 && l <= 8 ? 'abcdefgh'[l - 1] : t ? '~' + t : '';
        flat.params.lab = 0; flat.text = key ? (prefix + '/' + key).slice(0, 200) : '';
      }
      const rel = id.slice(R.prefix.length + 1); if (num(R.bn[rel])) flat.params._bn = R.bn[rel];
      n.mods.set(m.id, { id, flat }); n.flats.push(flat); R.all.push(flat);
    }
    return n;
  };
  const seenInst = new Set(); let made = 0;   // made: instances so far, nested ones too
  for (const I of arr(macro.inst)) {
    if (!isObj(I) || !okName(I.id)) { out.bad.push({ inst:isObj(I) ? I.id : undefined, code:'name' }); continue; }
    if (seenInst.has(I.id.toLowerCase())) { out.bad.push({ inst:I.id, code:'dup' }); continue; }   // (case: a private label is not case sensitive)
    seenInst.add(I.id.toLowerCase()); instIds.add(I.id);
    const st = defState(I.ref); if (!st.ok) { out.bad.push({ inst:I.id, code:st.code }); continue; }
    if (out.modules.length + st.n > LIMITS.hard || made + st.k > LIMITS.hard) { out.bad.push({ inst:I.id, code:'huge' }); continue; } made += st.k;
    const n = build(defs.get(I.ref), I.id, I, posOf(I.pos), null);
    n.inst = I; roots.set(I.id, n); for (const f of n.all) out.modules.push(f);   // (helpers are put in after their instance below: the list is rebuilt)
  }

  // Cables. A source is [id, jack, tag]: tag = the index in macro.cables of the drawn cable it came by (-1: none), kept beside the output, never in it.
  let list = null, work = 0; const spend = n => { if ((work += n) > LIMITS.work) throw HUGE; };
  const emit = (s, to, bend) => { spend(1); list.push({ c:{ from:[s[0], s[1]], to:[to[0], to[1]], bend:num(bend) ? bend : 0 }, tag:s[2] }); };
  const rawOut = (n, port) => { const o = []; for (const [loc, j] of n.pout.get(port) || []) { spend(1); const e = n.mods.get(loc); if (!e) continue; if (e.node) for (const x of outJacks(e.node, j)){ spend(1); o.push(x); } else o.push([e.id, j]); } return o; };
  function outJacks(n, port) {   // (the macro's bypass sits on its main outputs)
    if (n.byp && port === 'out') return [[n.prefix + '/_bL', 'out']];
    if (n.byp && port === 'outR' && n.pout.has('outR')) return [[n.prefix + '/_bR', 'out']];
    return rawOut(n, port);
  }
  function into(n, port, S, bend) {
    spend(1 + S.length);
    if (port.slice(0, 2) === 'p:') { const b = n.kb.get(port.slice(2)); if (b) for (const s of S) b.srcs.push(s); return; }
    const T = n.pin.get(port); if (!T) return;
    if (n.byp && (port === 'in' || port === 'inR')) for (const s of S) n.feed[port].push(s);
    for (const [loc, j] of T) { const e = n.mods.get(loc); if (!e) continue; if (e.node) into(e.node, j, S, bend); else for (const s of S) emit(s, [e.id, j], bend); }
  }
  const A = []; list = A;
  const inner = n => {
    for (const c of arr(n.def.cables)) { if (!okCable(c)) continue;
      const a = n.mods.get(c.from[0]), b = n.mods.get(c.to[0]); if (!a || !b) continue;
      const S = (a.node ? outJacks(a.node, c.from[1]) : [[a.id, c.from[1]]]).map(s => [s[0], s[1], -1]);
      if (b.node) into(b.node, c.to[1], S, c.bend); else for (const s of S) emit(s, [b.id, c.to[1]], c.bend); }
    for (const k of n.kids) inner(k);
  };
  for (const n of roots.values()) inner(n);
  const B = []; list = B;
  arr(macro.cables).forEach((c, i) => {
    if (!okCable(c)) return;
    const fi = instIds.has(c.from[0]), ti = instIds.has(c.to[0]);
    if (!fi && !ti) { out.errs.push({ code:'cable', at:i }); return; }   // (both ends ordinary: it belongs in patch.cables)
    if (isGen(c.from[0]) || isGen(c.to[0])) { out.errs.push({ code:'cable', at:i }); return; }
    const fn = roots.get(c.from[0]), tn = roots.get(c.to[0]); if ((fi && !fn) || (ti && !tn)) return;   // (an instance that gives nothing)
    const S = (fi ? outJacks(fn, c.from[1]) : [[c.from[0], c.from[1]]]).map(s => [s[0], s[1], i]);
    if (ti) into(tn, c.to[1], S, c.bend); else for (const s of S) emit(s, [c.to[0], c.to[1]], c.bend);
  });

  // Knob values and helpers (3.4, 3.5), top down: an outer knob may drive a nested macro's knob
  const z = v => v + 0;   // (never -0: it would not survive a save as itself)
  const text9 = v => { const s = String(+v.toPrecision(9)); return v < 0 ? '(' + s + ')' : s; };
  const range = t => Array.isArray(t) && num(t[0]) && num(t[1]) && t[1] > t[0] ? t : null;
  const fill = n => {
    const R = n.root, helper = (id, type, params) => { const m = { id, type, scope:'mono', pos:[R.origin[0], R.origin[1]], collapsed:true, params }; R.helpers.push(m); return m; };
    for (const b of n.kb.values()) {
      const k = b.knob, w = b.hi - b.lo, to = arr(k.to).filter(isObj);
      let x0 = b.base !== null ? b.base : w > 0 ? (b.v - b.lo) / w : 0;   // the knob's place, 0 to 1 (base: handed down by an outer knob)
      if (b.kn) { const m = helper(n.prefix + '/_' + k.id + '_n', 'knob', { n:b.kn, value:z(x0), min:0, max:1 }); b.srcs.unshift([m.id, 'out', -1]); x0 = 0; }   // FOLLOW KN: the Knob module carries the place
      const live = b.srcs.length > 0;
      const val = t => { if (+t.same >= .5) return b.v; if (!num(t.lo) || !num(t.hi)) return null;
        const c = num(t.c) ? Math.min(10, Math.max(.1, t.c)) : 1, x = w > 0 ? (b.v - b.lo) / w : 0; return t.lo + (t.hi - t.lo) * (c === 1 ? x : Math.pow(x, c)); };
      const stepped = (v, T) => T && num(T[2]) && T[2] >= 1 ? Math.round((v - T[0]) / T[2]) * T[2] + T[0] : v;
      // a helper for one target: what comes in is added to the knob's place, held to 0..1, then mapped to lo..hi as fractions of the target's range
      const map = (t, i, T) => {
        const same = +t.same >= .5, lo = same ? b.lo : t.lo, hi = same ? b.hi : t.hi, c = same || !num(t.c) ? 1 : Math.min(10, Math.max(.1, t.c));
        if (!num(lo) || !num(hi)) return null;
        const d = T[1] - T[0], olo = z((lo - T[0]) / d), ohi = z((hi - T[0]) / d), id = n.prefix + '/_' + k.id + '_' + i;
        const m = c === 1 ? helper(id, 'scale', { ilo:z(0 - x0), ihi:z(1 - x0), olo, ohi, clip:1 })
          : Object.assign(helper(id, 'expr', { k1:z(x0), k2:0 }), { text:text9(olo) + ' + ' + text9(ohi - olo) + ' * clip(a + k1, 0, 1) ^ ' + text9(c) });
        for (const s of b.srcs) R.hc.push({ c:{ from:[s[0], s[1]], to:[id, c === 1 ? 'in' : 'a'], bend:0 }, tag:s[2] });
        return m;
      };
      to.forEach((t, i) => {
        spend(1 + b.srcs.length);
        const e = n.mods.get(t.id); if (!e || typeof t.p !== 'string') return;
        if (e.node) {   // a nested macro's knob
          const nb = e.node.kb.get(t.p); if (!nb) return; const T = [nb.lo, nb.hi, arr(nb.knob.r)[2]];
          if (!live) { const v = val(t); if (v !== null) { const q = stepped(v, T); nb.v = q < nb.lo ? nb.lo : q > nb.hi ? nb.hi : q; } return; }
          if (+t.same >= .5 && to.length === 1 && b.lo === nb.lo && b.hi === nb.hi) { nb.v = b.kn ? nb.lo : b.v; nb.base = x0; for (const s of b.srcs) nb.srcs.push(s); return; }
          if (!(nb.hi > nb.lo)) return;
          const m = map(t, i, T); if (m) { nb.base = 0; nb.v = nb.lo; nb.srcs.push([m.id, 'out', -1]); }
          return;
        }
        const p = e.flat.params, T = range(t.t);
        if (!live) { const v = val(t); if (v !== null) p[t.p] = z(stepped(v, T)); return; }
        if (!T) { out.errs.push({ code:'range', def:n.def.id, knob:k.id }); const v = val(t); if (v !== null) p[t.p] = z(v); return; }   // (no range kept for the target: it cannot be modulated; it gets the plain value)
        if (+t.same >= .5 && to.length === 1 && b.lo === T[0] && b.hi === T[1]) {   // case 1: the cable goes straight to the inner slider's jack
          p[t.p] = z(b.kn ? T[0] : b.v); for (const s of b.srcs) R.hc.push({ c:{ from:[s[0], s[1]], to:[e.id, 'p:' + t.p], bend:0 }, tag:s[2] }); return; }
        const m = map(t, i, T); if (!m) return;
        p[t.p] = z(T[0]); R.hc.push({ c:{ from:[m.id, 'out'], to:[e.id, 'p:' + t.p], bend:0 }, tag:-1 });
      });
    }
    for (const kid of n.kids) fill(kid);
  };
  /* BYPASS (3.7): two Switch modules on the main outputs. a: the macro's output, b: whatever feeds its In (In R; In when In R has nothing, as a module's own
     bypass does), pick: the instance's byp. The inside keeps running and hearing its input. */
  const bypass = n => {
    if (n.byp) for (const [id, port, feed] of [['_bL', 'out', n.feed.in], ['_bR', 'outR', n.feed.inR.length ? n.feed.inR : n.feed.in]]) {
      if (!n.pout.has(port)) continue; const R = n.root, sid = n.prefix + '/' + id;
      R.helpers.push({ id:sid, type:'switch', scope:'mono', pos:[R.origin[0], R.origin[1]], collapsed:true, params:{ pick:n.bypOn ? 1 : 0, fade:.005 } });
      for (const s of rawOut(n, port)) R.hc.push({ c:{ from:[s[0], s[1]], to:[sid, 'a'], bend:0 }, tag:-1 });
      for (const s of feed) R.hc.push({ c:{ from:[s[0], s[1]], to:[sid, 'b'], bend:0 }, tag:s[2] });
    }
    for (const kid of n.kids) bypass(kid);
  };
  out.modules = [];
  const C = [];
  for (const [id, n] of roots) {
    fill(n); bypass(n);
    const mods = n.all.concat(n.helpers); for (const m of mods) out.modules.push(m); for (const h of n.hc) C.push(h);
    for (const m of mods) if (bytes(m.id) > LIMITS.idBytes) { out.errs.push({ code:'idlen', inst:id }); break; }
    let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
    for (const m of mods) { if (m.pos[0] < x0) x0 = m.pos[0]; if (m.pos[1] < y0) y0 = m.pos[1]; if (m.pos[0] > x1) x1 = m.pos[0]; if (m.pos[1] > y1) y1 = m.pos[1]; }
    if (!mods.length) { x0 = x1 = n.origin[0]; y0 = y1 = n.origin[1]; }
    const d = n.def, I = n.inst;
    out.groups.push({ id:'g' + id, name:typeof I.label === 'string' && I.label ? I.label : typeof d.name === 'string' && d.name ? d.name : 'Macro', color:typeof d.color === 'string' ? d.color : HELPER_COLOR,
      modules:mods.map(m => m.id), collapsed:true, bounds:[x0 - 24, y0 - 54, x1 - x0 + 298, y1 - y0 + 198], gen:1 });
    out.inst.set(id, { ids:new Set(mods.map(m => m.id)) });
  }
  const seen = new Set(); out.drawn = arr(macro.cables).map(() => []);
  for (const q of A.concat(B, C)) { const k = cableKey(q.c); if (seen.has(k)) continue; seen.add(k); out.cables.push(q.c); if (q.tag >= 0) out.drawn[q.tag].push(q.c); }
  return out;
}
const EXPANDERS = { 1:expand1 };
const xvOf = macro => { const v = macro && macro.xv; return num(v) && EXPANDERS[v] ? v : 1; };   // (no xv, or one that is no version: the first)
function expand(macro, xv) {
  try { return (EXPANDERS[xv] || EXPANDERS[XV])(macro); }
  catch (e) { if (e !== HUGE) throw e;   // (too much work: every instance gives nothing; on load the flat copy then wins, as for any instance that cannot be expanded)
    const I = arr(macro && macro.inst); return { modules:[], cables:[], groups:[], bad:I.map(i => ({ inst:isObj(i) ? i.id : undefined, code:'huge' })), errs:[], inst:new Map(), drawn:arr(macro && macro.cables).map(() => []) }; }
}

// ── unpack / pack (3.1) ──
const genGroup = g => isObj(g) && g.gen === 1;
function unpack(doc) {
  if (!hasMacro(doc)) return clone(doc);
  const src = {};
  for (const k of Object.keys(doc)) {
    if (k === '__proto__') continue;
    if (k === 'modules' && Array.isArray(doc.modules)) src.modules = doc.modules.filter(m => !(isObj(m) && isGen(m.id))).map(clone);
    else if (k === 'cables' && Array.isArray(doc.cables)) src.cables = doc.cables.filter(c => !(okCable(c) && genCable(c))).map(clone);
    else if (k === 'groups' && Array.isArray(doc.groups)) src.groups = doc.groups.filter(g => !genGroup(g)).map(clone);
    else src[k] = clone(doc[k]);
  }
  return src;
}
/* What pack would refuse, as [{code, ...}] (empty: nothing). Codes: xv (a later build's macros), slash (an ordinary module with '/' in its id), dup (an instance
   with a module's id), count (more than 512 modules after expansion), and the expander's: ref cycle depth def huge name dup (an instance gives nothing), and
   idlen ports knobs targets jack param cable range dupdef name (limits and rules). o.lenient: only xv, slash, dup and count refuse. */
function problems(src, E, o) {
  const errs = [], st = status(src);
  if (st === 'newer') return [{ code:'xv' }];
  const ids = new Set();
  for (const m of arr(src.modules)) if (isObj(m)) { if (isGen(m.id)) errs.push({ code:'slash', id:m.id }); ids.add(m.id); }
  for (const I of arr(src.macro.inst)) if (isObj(I) && ids.has(I.id)) errs.push({ code:'dup', inst:I.id });
  if (!(o && o.lenient)) { for (const b of E.bad) errs.push(b); for (const e of E.errs) errs.push(e); }
  if (arr(src.modules).length + E.modules.length > LIMITS.modules) errs.push({ code:'count', n:arr(src.modules).length + E.modules.length });
  return errs;
}
function check(src, o) { if (!hasMacro(src) || emptyMacro(src.macro)) return []; return problems(src, status(src) === 'newer' ? null : expand(src.macro, XV), o); }
function pack(src, prev, o) {
  if (!hasMacro(src) || emptyMacro(src.macro)) {   // no macros: the patch as it is, with no new key and nothing moved
    const doc = clone(src); if (isObj(doc) && isObj(doc.macro) && emptyMacro(doc.macro)) delete doc.macro; return { ok:true, doc, warn:[] }; }
  if (status(src) === 'newer') return { ok:false, errs:[{ code:'xv' }] };
  const E = expand(src.macro, XV), errs = problems(src, E, o), table = o && o.table;
  // BYP NUMBERS: pack puts ordinary modules first. When prev did not have them first (a module added by an older build, a detached macro), that move alone would
  // renumber the modules that take the lowest free number, and a song's BYP commands would switch other modules. So their numbers are written down first.
  const mixed = d => { let g = false; for (const m of arr(d && d.modules)) if (isObj(m)) { if (isGen(m.id)) g = true; else if (g) return true; } return false; };
  const pin = !!prev && mixed(prev); if (pin && !table) errs.push({ code:'table' });
  if (errs.length) return { ok:false, errs };
  const ids = ordinaryIds(src), made = E.cables.filter(c => live(c, ids));   // (a drawn cable to a module that is not in the patch makes nothing)
  const doc = {}, own = clone(arr(src.modules)), cables = clone(arr(src.cables)).concat(made), groups = clone(arr(src.groups)).filter(g => !genGroup(g)).concat(E.groups);
  if (pin) { const was = bnMap(prev, table); for (const m of own) if (isObj(m) && was.has(m.id)) { if (!isObj(m.params)) m.params = {}; m.params._bn = was.get(m.id); } }
  // FEEDBACK: marks are worked out on the flat list (3.3) and are its state: a generated cable keeps the mark it had in prev, then the editors' rule runs until it rests
  if (prev) { const was = new Set(); for (const c of arr(prev.cables)) if (okCable(c) && c.fb === true && genCable(c)) was.add(cableKey(c)); for (const c of made) if (was.has(cableKey(c))) c.fb = true; }
  fbSettle(cables);
  const macro = {}; for (const k of Object.keys(src.macro)) if (k !== '__proto__') macro[k] = k === 'v' ? V : k === 'xv' ? XV : clone(src.macro[k]);
  macro.v = V; macro.xv = XV; for (const k of ['defs', 'inst', 'cables']) if (!Array.isArray(macro[k])) macro[k] = [];
  for (const k of Object.keys(src)) { if (k === '__proto__') continue; doc[k] = k === 'modules' ? own.concat(E.modules) : k === 'cables' ? cables : k === 'groups' ? groups : k === 'macro' ? macro : clone(src[k]); }
  if (!('modules' in doc)) doc.modules = own.concat(E.modules); if (!('cables' in doc)) doc.cables = cables; if (!('groups' in doc)) doc.groups = groups;
  const n = doc.modules.length, warn = n > LIMITS.warn ? [{ code:'large', n }] : [];
  return { ok:true, doc, warn };
}

/* ── verify (2.6). Per instance, the stored flat copy against a fresh expansion of the source:
     the generated module ids (as a set), each one's type and text, every parameter the expander wrote (exactly), and the cables that touch the instance (as a set).
   Ignored: position, folding, labels, groups, feedback marks (state of the flat list, kept as stored), the order of modules and cables, and a parameter the
   expander did not write when it holds its type's default (an editor adds those just by drawing a module). Without a table that last test cannot be made: such
   an instance is `unsure`, which is NOT a reason to detach; the editor, which has a table, decides before anything is ever expanded again.
   Returns {status, ok, edited:[{inst, name, why}], unsure:[inst], orphans:[module id], bad:[{inst, code}], dropped:[index in macro.cables]}. edited: the flat
   copy differs, so the instance must be detached. orphans: generated modules that belong to no instance. dropped: drawn cables taken away outside. ── */
// A generated cable needs its ordinary end to be a module of the patch (an editor drops a cable to a module that is not there; so does pack)
const ordinaryIds = d => { const s = new Set(); for (const m of arr(d && d.modules)) if (isObj(m) && !isGen(m.id)) s.add(m.id); return s; };
const live = (c, own) => (isGen(c.from[0]) || own.has(c.from[0])) && (isGen(c.to[0]) || own.has(c.to[0]));
function verify(doc, table) {
  const st = status(doc), r = { status:st, ok:true, edited:[], unsure:[], orphans:[], bad:[], dropped:[] };
  if (st !== 'ok') return r;
  let macro = doc.macro, E = expand(macro, xvOf(macro)); const insts = arr(macro.inst).filter(isObj), known = new Set(insts.map(I => I.id));
  /* A drawn cable of which the flat copy holds NOTHING was taken away outside (an older build deletes the cables of a module it deletes, and a cable to a
     collapsed group can be pulled out there). That is an edit to the sheet, not to the inside of a macro: the source is read without that drawn cable (migrate
     takes it out), and the instances are judged on what is left. If the cable carried more than a cable (a knob's modulation), they will not match and are detached. */
  const hc = new Set(); for (const c of arr(doc.cables)) if (okCable(c) && genCable(c)) hc.add(cableKey(c));
  E.drawn.forEach((L, i) => { if (L.length && !L.some(c => hc.has(cableKey(c)))) r.dropped.push(i); });
  if (r.dropped.length) { const out = new Set(r.dropped); macro = Object.assign({}, macro, { cables:macro.cables.filter((c, i) => !out.has(i)) }); E = expand(macro, xvOf(macro)); }
  const own = ordinaryIds(doc), wcab = E.cables.filter(c => live(c, own));
  r.bad = E.bad.slice();
  const have = new Map(), why = new Map(), unsure = new Set(), mark = (id, w) => { if (known.has(id) && !why.has(id)) why.set(id, w); };
  for (const m of arr(doc.modules)) if (isObj(m) && isGen(m.id)) { const k = rootOf(m.id); if (!known.has(k)) { r.orphans.push(m.id); continue; } if (!have.has(k)) have.set(k, new Map()); have.get(k).set(m.id, m); }
  const want = new Map(); for (const m of E.modules) { const k = rootOf(m.id); if (!want.has(k)) want.set(k, new Map()); want.get(k).set(m.id, m); }
  const txt = m => typeof m.text === 'string' ? m.text.slice(0, 200) : undefined, same = (a, b) => a === b || (a !== a && b !== b);
  for (const I of insts) {
    const H = have.get(I.id) || new Map(), W = want.get(I.id) || new Map();
    if (H.size !== W.size) { mark(I.id, 'modules'); continue; }
    for (const [id, w] of W) {
      const h = H.get(id); if (!h) { mark(I.id, 'modules'); break; }
      if (h.type !== w.type) { mark(I.id, 'type'); break; }
      if (txt(h) !== txt(w)) { mark(I.id, 'text'); break; }
      const hp = isObj(h.params) ? h.params : {}, wp = w.params; let bad = false;
      for (const k of Object.keys(wp)) if (!same(hp[k], wp[k])) { bad = true; break; }
      if (bad) { mark(I.id, 'param'); break; }
      for (const k of Object.keys(hp)) { if (k in wp) continue;
        const def = table && table[h.type], q = def && def.params && def.params[k];
        if (k === '_byp' && !(+hp[k] >= .5)) continue;   // (not bypassed is every module's default)
        if (!table || !def) { unsure.add(I.id); continue; }
        if (!(Array.isArray(q) && same(hp[k], q[0]))) { bad = true; break; } }
      if (bad) { mark(I.id, 'param'); break; }
    }
  }
  // Cables: a generated cable belongs to the instance(s) at its generated end(s)
  const owners = c => { const o = []; for (const e of [c.from[0], c.to[0]]) if (isGen(e) && !o.includes(rootOf(e))) o.push(rootOf(e)); return o; };
  const wc = new Set(wcab.map(cableKey));
  for (const c of arr(doc.cables)) if (okCable(c) && genCable(c) && !wc.has(cableKey(c))) for (const o of owners(c)) mark(o, 'cable');
  // (a cable that is gone between two instances: one detached instance explains it, the one that was edited anyway (a module deleted with its cables), else
  //  the one it came out of. The other is not blamed; migrate verifies again after detaching, so if it does not add up after all, that one is detached then.)
  for (const c of wcab) if (!hc.has(cableKey(c))) { const o = owners(c), blamed = o.filter(x => why.has(x) && why.get(x) !== 'cable'); for (const x of blamed.length ? blamed : [o[0]]) mark(x, 'cable'); }
  const name = I => { const d = arr(macro.defs).find(x => isObj(x) && x.id === I.ref); return typeof I.label === 'string' && I.label ? I.label : d && typeof d.name === 'string' && d.name ? d.name : 'Macro'; };
  for (const I of insts) if (why.has(I.id)) r.edited.push({ inst:I.id, name:name(I), why:why.get(I.id) }); else if (unsure.has(I.id)) r.unsure.push(I.id);
  r.ok = !r.edited.length && !r.orphans.length;
  return r;
}

/* ── detach (2.6): the instances `ids` (and the orphan modules `orphans`) become ordinary modules. In place, and ONLY names change: every generated module of the
   instance gets an ordinary id ('/' becomes '_', made unique), in its place in the patch, with its values and its cables as they are stored. Its bottom-panel
   controls and its group follow; the group loses its `gen` mark and so becomes an ordinary group with the macro's name. The instance leaves the source; its
   definition stays. A drawn cable between a detached instance and one that stays is drawn again, jack by jack, from the modules the detached one became, so the
   one that stays still expands to exactly the cables it has. Returns Map(old id -> new id). ── */
function detach(doc, ids, orphans) {
  const macro = doc.macro, gone = new Set(ids), E = expand(macro, xvOf(macro)), ren = new Map(), taken = new Set(), stored = new Set();
  for (const c of arr(doc.cables)) if (okCable(c)) stored.add(cableKey(c));
  for (const m of arr(doc.modules)) if (isObj(m) && typeof m.id === 'string') taken.add(m.id);
  for (const I of arr(macro.inst)) if (isObj(I) && typeof I.id === 'string') taken.add(I.id);
  const orph = new Set(orphans || []), fresh = id => { const b = id.replace(/\//g, '_'); let s = b, n = 2; while (taken.has(s)) s = b + '_' + n++; taken.add(s); return s; };
  for (const m of arr(doc.modules)) if (isObj(m) && isGen(m.id) && (gone.has(rootOf(m.id)) || orph.has(m.id))) ren.set(m.id, fresh(m.id));
  const nm = e => ren.has(e[0]) ? [ren.get(e[0])].concat(e.slice(1)) : e, nid = id => ren.has(id) ? ren.get(id) : id;
  // the drawn cables first, from the expansion as it was
  const drawn = [];
  arr(macro.cables).forEach((c, i) => {
    if (!okCable(c)) { drawn.push(c); return; }
    const fg = gone.has(c.from[0]), tg = gone.has(c.to[0]); if (!fg && !tg) { drawn.push(c); return; }
    if (fg && tg) return;
    const stays = fg ? c.to[0] : c.from[0]; if (!E.inst.has(stays)) return;   // (the other end is an ordinary module: the flat cables are ordinary cables now)
    const done = new Set();
    for (const f of E.drawn[i] || []) { const e = fg ? f.from : f.to; if (!ren.has(e[0]) || !stored.has(cableKey(f))) continue;   /* (only what the flat copy still has) */ const k = e[0] + '\n' + e[1]; if (done.has(k)) continue; done.add(k);
      const q = clone(c); if (fg) q.from = [ren.get(e[0]), e[1]]; else q.to = [ren.get(e[0]), e[1]]; drawn.push(q); }
  });
  macro.cables = drawn;
  for (const m of arr(doc.modules)) if (isObj(m) && ren.has(m.id)) m.id = ren.get(m.id);
  for (const c of arr(doc.cables)) if (okCable(c)) { c.from = nm(c.from); c.to = nm(c.to); }
  if (Array.isArray(doc.deck)) for (const q of doc.deck) if (isObj(q) && ren.has(q.id)) q.id = ren.get(q.id);
  if (!Array.isArray(doc.groups)) doc.groups = [];
  for (const g of doc.groups) if (isObj(g) && Array.isArray(g.modules)) {
    const hit = g.modules.some(x => ren.has(x)) || (g.gen === 1 && typeof g.id === 'string' && gone.has(g.id.slice(1))); g.modules = g.modules.map(nid);
    if (hit && g.gen === 1) { delete g.gen; const left = new Set(arr(doc.modules).filter(isObj).map(m => m.id)); g.modules = g.modules.filter(x => left.has(x)); } }
  doc.groups = doc.groups.filter(g => !(isObj(g) && Array.isArray(g.modules) && !g.modules.length && typeof g.id === 'string' && gone.has(g.id.slice(1))));   // (nothing of it is left)
  // (an older build may have deleted the group: the modules still get one with the macro's name)
  for (const I of arr(macro.inst)) { if (!isObj(I) || !gone.has(I.id)) continue;
    const mods = arr(doc.modules).filter(m => isObj(m) && typeof I.id === 'string' && [...ren].some(([o, n]) => n === m.id && rootOf(o) === I.id)); if (!mods.length) continue;
    const mine = new Set(mods.map(m => m.id)); if (doc.groups.some(g => isObj(g) && arr(g.modules).some(x => mine.has(x)))) continue;
    const d = arr(macro.defs).find(x => isObj(x) && x.id === I.ref), xs = mods.map(m => posOf(m.pos)[0]), ys = mods.map(m => posOf(m.pos)[1]), x0 = Math.min(...xs), y0 = Math.min(...ys);
    doc.groups.push({ id:'g' + I.id, name:typeof I.label === 'string' && I.label ? I.label : d && typeof d.name === 'string' && d.name ? d.name : 'Macro', color:d && typeof d.color === 'string' ? d.color : HELPER_COLOR,
      modules:mods.map(m => m.id), collapsed:true, bounds:[x0 - 24, y0 - 54, Math.max(...xs) - x0 + 298, Math.max(...ys) - y0 + 198] }); }
  macro.inst = arr(macro.inst).filter(I => !(isObj(I) && gone.has(I.id)));
  return ren;
}
/* ── migrate (2.7), the load hook: macro.v upgrades (none yet), then verify, then detach what was edited outside. In place. null: no macros, nothing read
   further and nothing touched. Else {status, detached:[{inst, name, why}], orphans:n, unsure, bad, dropped:n, changed}. The page never expands over an outside
   edit: of the flat copy only ids ever change here. ── */
function migrate(doc, table) {
  if (!hasMacro(doc)) return null;
  const r = verify(doc, table), out = { status:r.status, detached:r.edited, orphans:r.orphans.length, unsure:r.unsure, bad:r.bad, dropped:r.dropped.length, changed:false };
  if (r.status !== 'ok') return out;
  if (r.dropped.length) { const gone = new Set(r.dropped); doc.macro.cables = doc.macro.cables.filter((c, i) => !gone.has(i)); out.changed = true; }   // (the source only: the flat copy never had them)
  if (r.ok) return out;
  for (const k of ['defs', 'inst', 'cables']) if (!Array.isArray(doc.macro[k])) doc.macro[k] = [];
  // until it adds up: detaching one instance can show that a neighbour's cables no longer match either (each round detaches at least one, so it ends)
  let v = r; out.detached = [];
  for (let n = arr(doc.macro.inst).length + 2; n > 0 && !v.ok; n--) {
    detach(doc, v.edited.map(e => e.inst), v.orphans); for (const e of v.edited) out.detached.push(e); out.changed = true; v = verify(doc, table);
    if (v.dropped.length) { const gone = new Set(v.dropped); doc.macro.cables = doc.macro.cables.filter((c, i) => !gone.has(i)); out.dropped += v.dropped.length; v = verify(doc, table); }
  }
  out.unsure = v.unsure; out.bad = v.bad;
  return out;
}
// The sentence for the person (2.6), or '' when nothing was detached
function say(rep) {
  if (!rep || !rep.detached || !rep.detached.length) return '';
  const names = [...new Set(rep.detached.map(d => d.name))];
  return names.length === 1 ? names[0] + ' was edited in an older version, so it is now ordinary modules.' : names.slice(0, 3).join(', ') + (names.length > 3 ? ' and ' + (names.length - 3) + ' more' : '') + ' were edited in an older version, so they are now ordinary modules.';
}

/* ── One knob (3.4) or the bypass switch (3.7) of one instance. The list is the difference between two expansions, so it cannot disagree with pack. null: no
   such instance or knob, a later build's macros, or the change would alter more than values (then the caller packs). ── */
function retune(holder, instId, change) {
  if (status(holder) !== 'ok') return null;
  const macro = holder.macro, at = arr(macro.inst).findIndex(I => isObj(I) && I.id === instId); if (at < 0) return null;
  const I2 = change(clone(macro.inst[at])); if (!I2) return null;
  const m2 = Object.assign({}, macro, { inst:macro.inst.slice() }); m2.inst[at] = I2;
  const a = expand(macro, XV), b = expand(m2, XV), list = [];
  if (a.modules.length !== b.modules.length || a.cables.length !== b.cables.length) return null;
  for (let i = 0; i < a.cables.length; i++) if (cableKey(a.cables[i]) !== cableKey(b.cables[i])) return null;
  for (let i = 0; i < a.modules.length; i++) {
    const x = a.modules[i], y = b.modules[i]; if (x.id !== y.id || x.type !== y.type || x.text !== y.text) return null;
    for (const k of Object.keys(y.params)) if (y.params[k] !== x.params[k]) list.push([y.id, k, y.params[k]]);
    for (const k of Object.keys(x.params)) if (!(k in y.params)) return null;
  }
  return { list, inst:I2, at };
}
const setKnob = (knobId, v) => I => { if (!num(v)) return null; if (!isObj(I.k)) I.k = {}; I.k[knobId] = v; return I; };
const knobOf = (holder, instId, knobId) => { const m = holder && holder.macro, I = arr(m && m.inst).find(x => isObj(x) && x.id === instId), d = I && arr(m.defs).find(x => isObj(x) && x.id === I.ref); return !!d && arr(d.knobs).some(k => isObj(k) && k.id === knobId); };
function fan(src, instId, knobId, v) { if (!knobOf(src, instId, knobId)) return null; const r = retune(src, instId, setKnob(knobId, v)); return r ? r.list : null; }
function applyTune(doc, r) {
  if (!r) return null; doc.macro.inst[r.at] = r.inst;
  const by = new Map(); for (const m of arr(doc.modules)) if (isObj(m)) by.set(m.id, m);
  for (const [id, k, v] of r.list) { const m = by.get(id); if (m) { if (!isObj(m.params)) m.params = {}; m.params[k] = v; } }
  return r.list;
}
function knob(doc, instId, knobId, v) { return knobOf(doc, instId, knobId) ? applyTune(doc, retune(doc, instId, setKnob(knobId, v))) : null; }
function bypass(doc, instId, on) { return applyTune(doc, retune(doc, instId, I => { I.byp = on ? 1 : 0; return I; })); }

/* ── diff (3.1): the engine edits that turn the stored patch a into b: the page's chnDiff, and the same list as it gives whenever no module changes its type.
   A module whose type changed is removed first and added again, and every cable on it connected again (chnDiff sent nothing: the old module ran on).
   A value b no longer has (a macro's knob was taken away: it alone wrote it) goes back to its type's default, as when b is loaded: with the module table one param edit;
   where the default is not known, the module is made again as for a type (not a 'patch' edit: a batch takes none, and it would reset every module). ── */
function diff(prev, next, table) {
  if (!next) return [];
  if (!prev || prev.format !== 'chains.patch' && prev.format !== 'waves.patch' || prev.format !== next.format || !Array.isArray(prev.modules) || !prev.st2 !== !next.st2 || !prev.ti2 !== !next.ti2) return [{ op:'patch', value:next }];
  const ops = [], pm = new Map(arr(prev.modules).map(m => [m.id, m])), nm = new Map(arr(next.modules).map(m => [m.id, m])), swap = new Set();
  const defOf = m => table && table[m.type], dflt = (m, k) => { const d = defOf(m), q = d && d.params && d.params[k]; return k === '_byp' ? 0 : Array.isArray(q) && num(q[0]) ? q[0] : null; };
  // (a name the type does not have is read by no engine: it can go without a word)
  const lost = (q, m) => Object.keys(q.params || {}).filter(k => !(k in (m.params || {})) && (k[0] === '_' || !defOf(m) || k in (defOf(m).params || {})));
  for (const [id, m] of nm) { const q = pm.get(id); if (q && (q.type !== m.type || lost(q, m).some(k => dflt(m, k) === null))) swap.add(id); }
  for (const id of swap) ops.push({ op:'remove', id });
  for (const [id, m] of nm) if (!pm.has(id) || swap.has(id)) { const o = { op:'add', id, type:m.type, params:clone(m.params), pos:clone(m.pos) }; if (typeof m.text === 'string') o.text = m.text.slice(0, 200); ops.push(o); }
  for (const id of pm.keys()) if (!nm.has(id)) ops.push({ op:'remove', id });
  for (const [id, m] of nm) {
    const q = pm.get(id); if (!q || swap.has(id)) continue;
    const a = q.params || {}, b = m.params || {};
    for (const k in b) if (b[k] !== a[k]) ops.push({ op:'param', id, name:k, value:b[k] });
    for (const k of lost(q, m)) if (a[k] !== dflt(m, k)) ops.push({ op:'param', id, name:k, value:dflt(m, k) });
    const ta = typeof q.text === 'string' ? q.text.slice(0, 200) : undefined, tb = typeof m.text === 'string' ? m.text.slice(0, 200) : undefined;
    if (ta !== tb) ops.push({ op:'text', id, value:tb !== undefined ? tb : 'a * k1' });
  }
  const key = c => c.from[0] + '.' + c.from[1] + '>' + c.to[0] + '.' + c.to[1];
  const pc = new Map(arr(prev.cables).map(c => [key(c), c])), nc = new Map(arr(next.cables).map(c => [key(c), c]));
  for (const [k, c] of nc) { const q = pc.get(k);
    if (!q || swap.has(c.from[0]) || swap.has(c.to[0])) ops.push(c.fb === true ? { op:'connect', a:c.from, b:c.to, fb:true } : { op:'connect', a:c.from, b:c.to });
    else if ((q.fb === true) !== (c.fb === true)) ops.push({ op:'connect', a:c.from, b:c.to, fb:c.fb === true }); }
  for (const [k, c] of pc) if (!nc.has(k)) ops.push({ op:'disconnect', a:c.from, b:c.to });
  return ops;
}

const api = { V, XV, LIMITS, status, isGen, unpack, pack, check, expand, verify, migrate, detach, say, fan, knob, bypass, diff, fbFix, fbSettle, bnMap };
if (typeof module === 'object' && module && module.exports) module.exports = api;
root.ThunderMacro = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
