// ONE EXTRACTOR FOR THE TESTS (code-quality plan, T1). The app has no build step, so a test that runs one function has to take it out of index.html, a worklet or
// an editor page. About 100 test files did that with their own cut() / block() on text anchors, and a harmless move broke them. This reads the source with a real
// parser and takes declarations BY NAME, so a test only breaks when the thing it tests is renamed or removed.
//
//   const { extract, run } = require('./helpers/extract');
//   extract('index.html', ['srEdges', 'busPlan'])          their source, in file order
//   run('index.html', ['srEdges'], {NT: 32}).srEdges(doc)   ... run in a vm with those globals, the names published on the returned scope
//   closure('index.html', ['normSong'], {stop: ['S']})      the names and every declaration they need (stop: left out, the test supplies them)
//   method('waves/waves-worklet.js', 'WavesEngine', 'loadPatch'), region('index.html', 'ENGINE')
//
// `rel` is a path in the repo, or {text, name} for source from elsewhere (a generated copy, git show). A name is a function, class, const, let or var at the top of
// a script or inside a file-wide `(() => { ... })()` wrapper; the wrappers are looked into, ordinary functions are not. Missing or ambiguous names throw.
'use strict';
const vm = require('vm'), acorn = require('acorn'), walk = require('acorn-walk');
const { read } = require('../helpers.js');

const cache = new Map();
const names = p => { const out = []; const go = q => { if (!q) return; if (q.type === 'Identifier') out.push(q.name); else if (q.type === 'ObjectPattern') q.properties.forEach(x => go(x.value || x.argument));
  else if (q.type === 'ArrayPattern') q.elements.forEach(go); else if (q.type === 'RestElement') go(q.argument); else if (q.type === 'AssignmentPattern') go(q.left); }; go(p); return out; };
// The classic scripts of a page, or the whole file of a .js
function scripts(text, html) {
  if (!html) return [{ src: text, at: 0 }];
  const out = [], re = /<script\b([^>]*)>([\s\S]*?)<\/script>/g; let m;
  while ((m = re.exec(text))) { if (/\bsrc=|type="(?!text\/javascript|module)/.test(m[1]) || !m[2].trim()) continue; out.push({ src: m[2], at: m.index + m[0].indexOf('>') + 1 }); }
  return out;
}
const isWrap = st => { const c = st.type === 'ExpressionStatement' && (st.expression.type === 'UnaryExpression' ? st.expression.argument : st.expression);
  return c && c.type === 'CallExpression' && /Function/.test(c.callee.type) && c.callee.body.type === 'BlockStatement' ? c.callee : null; };
function parse(rel) {
  const text = typeof rel === 'string' ? read(rel) : rel.text, name = typeof rel === 'string' ? rel : rel.name || 'text';
  const hit = cache.get(name); if (hit && hit.text === text) return hit;
  const decl = new Map(), asts = [];
  for (const { src, at } of scripts(text, /\.html$/.test(name) || /^\s*<!doctype/i.test(text))) {
    let ast; try { ast = acorn.parse(src, { ecmaVersion: 'latest', sourceType: 'script', allowReturnOutsideFunction: true }); }
    catch (e) { ast = acorn.parse(src, { ecmaVersion: 'latest', sourceType: 'module' }); }
    asts.push({ ast, src, at });
    const add = (n, o) => { if (!decl.has(n)) decl.set(n, []); decl.get(n).push(o); };
    const level = list => { for (const st of list) {
      if (st.type === 'FunctionDeclaration' || st.type === 'ClassDeclaration') add(st.id.name, { node: st, at: at + st.start, text: src.slice(st.start, st.end) });
      else if (st.type === 'VariableDeclaration') for (const d of st.declarations) for (const n of names(d.id)) add(n, { node: d, at: at + d.start, text: st.kind + ' ' + src.slice(d.start, d.end) + ';', kind: st.kind });
      const w = isWrap(st); if (w) level(w.body.body);
    } };
    level(ast.body);
  }
  const o = { text, name, decl, asts }; cache.set(name, o); return o;
}
function one(f, n) {
  const L = f.decl.get(n); if (!L) throw new Error(`${f.name}: nothing called ${n} is declared at the top level`);
  if (L.length > 1) throw new Error(`${f.name}: ${n} is declared ${L.length} times`);
  return L[0];
}
const join = L => [...new Map(L.map(d => [d.at, d])).values()].sort((a, b) => a.at - b.at).map(d => d.text).join('\n');
const extract = (rel, want) => { const f = parse(rel); return join([].concat(want).map(n => one(f, n))); };

// The names a declaration uses that it does not declare itself (property names left out). Over-reports a little on purpose: closure() only follows known declarations.
function free(node) {
  const own = new Set(), used = new Set(); const mine = p => names(p).forEach(n => own.add(n));
  walk.fullAncestor(node, (n, _, anc) => {
    if (n.type === 'VariableDeclarator' && n !== node) mine(n.id);
    if (/Function/.test(n.type)) { n.params.forEach(mine); if (n.id && n !== node) own.add(n.id.name); }
    if (n.type === 'CatchClause') mine(n.param);
    if (n.type === 'Identifier') { const p = anc[anc.length - 2];
      if (p && p.type === 'MemberExpression' && p.property === n && !p.computed) return;
      if (p && /^(Property|MethodDefinition|PropertyDefinition)$/.test(p.type) && p.key === n && !p.computed && !p.shorthand) return;
      used.add(n.name); }
  });
  return [...used].filter(n => !own.has(n));
}
function closure(rel, want, o = {}) {
  const f = parse(rel), stop = new Set(o.stop || []), seen = new Set(), q = [].concat(want), L = [];
  while (q.length) { const n = q.pop(); if (seen.has(n) || stop.has(n)) continue; seen.add(n); if (!f.decl.has(n)) continue; const d = one(f, n); L.push(d); q.push(...free(d.node)); }
  return join(L);
}
function publish(code, want, scope) {
  const ctx = vm.isContext(scope) ? scope : vm.createContext(scope);
  vm.runInContext(code + '\n;' + [].concat(want).map(n => `globalThis.${n} = ${n};`).join(''), ctx); return ctx;
}
const run = (rel, want, scope = {}) => publish(extract(rel, want), want, scope);
const runClosure = (rel, want, scope = {}, o = {}) => publish(closure(rel, want, o), want, scope);
function method(rel, cls, name) {
  const f = parse(rel), c = one(f, cls), body = (c.node.type === 'VariableDeclarator' ? c.node.init : c.node).body.body, m = body.find(x => x.key && x.key.name === name);
  if (!m) throw new Error(`${f.name}: ${cls} has no ${name}`);
  const base = c.at - c.node.start; return f.text.slice(base + m.start, base + m.end);
}
function region(rel, tag) {
  const f = parse(rel), a = f.text.indexOf(`/* ===${tag} START===`), b = f.text.indexOf(`/* ===${tag} END===`, a);
  if (a < 0 || b < 0) throw new Error(`${f.name}: no ${tag} region`); return f.text.slice(a, b);
}
module.exports = { extract, closure, run, runClosure, method, region, parse, free };
