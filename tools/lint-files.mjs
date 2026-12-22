// WHAT LINT COVERS beyond the pages' inline scripts (audit A6): the hand-written audio worklets, and the worklet / worker
// sources index.html keeps as strings. tools/lint.mjs reads this; tests/lint-scope.test.js checks nothing a page loads is missing.
// Needs acorn (a dev dependency).
import fs from 'node:fs'; import path from 'node:path'; import url from 'node:url';
import * as acorn from 'acorn';

const ROOT = path.resolve(path.dirname(url.fileURLToPath(import.meta.url)), '..');
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');

// Worklet files loaded as they are on disk (chains / waves: their generated FlexCore... blocks are linted too).
export const WORKLET_FILES = ['chains/chains-worklet.js', 'waves/waves-worklet.js', 'chiplive/chip-live-worklet.js',
  'master-worklet.js', 'pump/synth/pump-synth-worklet.js'];
// core/seq-core.js is generated: the declarations cut from index.html, then core/core-processor.js, which only makes sense
// after them. lint() is given the generated declarations followed by the CURRENT processor file.
export const CORE = { generated: 'core/seq-core.js', hand: 'core/core-processor.js' };
export const CORE_MARK = '/* ===== core/core-processor.js ===== */\n';
export function coreProgram(){
  const t = read(CORE.generated), i = t.indexOf(CORE_MARK);
  if (i < 0) throw new Error(CORE.generated + ': no processor marker');
  const head = t.slice(0, i + CORE_MARK.length);
  // the generator's blanket disable would hide the processor file too: blanked here (the line stays)
  return { code: head.replace('\n/* eslint-disable */\n', '\n\n') + read(CORE.hand), handAt: head.split('\n').length - 1 };   // lines before the processor file
}

/* The sources inside index.html. Each program is assembled the way the page assembles its Blob, part by part, and each part
   stays on its own page lines, so a message's line number is index.html's. `from`: the text just before the Blob's array. */
export const PAGE_PROGRAMS = [
  { name: 'cpu-probe', arr: '[CPU_PROBE]' },
  { name: 'recorder', arr: '[RCD_WORKLET]' },
  { name: 'io-in', arr: '[IOIN_WORKLET]' },
  { name: 'track-fx', from: 'tfxURL = URL.createObjectURL(new Blob(' },
  { name: 'bass-live', from: 'bassURL = URL.createObjectURL(new Blob(' },
];

export function pagePrograms(){
  const html = read('index.html'), i0 = html.indexOf('<script>\n/* ===ENGINE START=== */');
  if (i0 < 0) throw new Error('main script not found');
  const s0 = i0 + '<script>\n'.length, src = html.slice(s0, html.indexOf('\n</script>', s0));
  const lineAt = p => html.slice(0, s0 + p).split('\n').length - 1, pageLines = html.split('\n').length;
  const ast = acorn.parse(src, { ecmaVersion: 'latest', sourceType: 'script', allowReturnOutsideFunction: true });
  const body = [...ast.body];
  for (const st of ast.body){ const c = st.type === 'ExpressionStatement' && st.expression.type === 'CallExpression' && st.expression.callee;
    if (c && c.body && c.body.body && c.end - c.start > 200000) body.push(...c.body.body); }
  const decl = name => {
    for (const st of body){
      if ((st.type === 'FunctionDeclaration' || st.type === 'ClassDeclaration') && st.id.name === name) return { node: st };
      if (st.type === 'VariableDeclaration') for (const d of st.declarations) if (d.id.name === name) return { node: d.init };
    }
    throw new Error(name + ' not found in index.html');
  };
  const text = n => src.slice(n.start, n.end), evaluate = code => new Function('return ' + code)();   // (repo source: template literals only)
  // the parts of one Blob array: Core.toString() (a function's source), STRING_CONST, XPROC('name', 'Core'), '\n'
  const parts = n => {
    if (n.type === 'ArrayExpression') return n.elements.flatMap(parts);
    if (n.type === 'BinaryExpression' && n.operator === '+') return [...parts(n.left), ...parts(n.right)];
    if (n.type === 'Literal') return [];
    if (n.type === 'Identifier'){ const d = decl(n.name).node; return [{ code: evaluate(text(d)), line: lineAt(d.start) }]; }
    if (n.type === 'CallExpression' && n.callee.type === 'MemberExpression' && n.callee.property.name === 'toString'){
      const d = decl(n.callee.object.name).node; return [{ code: text(d), line: lineAt(d.start) }]; }
    if (n.type === 'CallExpression' && n.callee.type === 'Identifier'){
      const d = decl(n.callee.name).node, fn = evaluate(text(d));
      return [{ code: fn(...n.arguments.map(a => a.value)), line: lineAt(d.start) }]; }
    throw new Error('lint: a worklet source part it cannot read: ' + text(n));
  };
  // place each part at its page line; one whose lines are taken (XPROC, used twice) goes after the end of the page
  const place = list => {
    const out = new Array(pageLines).fill('');
    for (const p of list){
      const ls = p.code.split('\n');
      if (ls.some((_, k) => out[p.line + k])) out.push(...ls); else ls.forEach((l, k) => { out[p.line + k] = l; });
    }
    return out.join('\n');
  };
  const res = PAGE_PROGRAMS.map(pg => {
    let arr;
    if (pg.arr) arr = acorn.parseExpressionAt(pg.arr, 0, { ecmaVersion: 'latest' });
    else { const i = src.indexOf(pg.from); if (i < 0) throw new Error('lint: ' + pg.name + ': Blob not found'); arr = acorn.parseExpressionAt(src, i + pg.from.length, { ecmaVersion: 'latest' }); }
    return { name: pg.name, env: 'worklet', code: place(parts(arr.type === 'SequenceExpression' ? arr.expressions[0] : arr)) };
  });
  // the pad render Worker: the ===ENGINE=== block and the glue string in rwStart
  const A = src.indexOf('/* ===ENGINE START=== */'), B = src.indexOf('/* ===ENGINE END=== */'), g = src.indexOf('const glue = `', B);
  if (A < 0 || B < A || g < 0) throw new Error('lint: render worker source not found');
  const tpl = acorn.parseExpressionAt(src, g + 'const glue = '.length, { ecmaVersion: 'latest' });
  res.push({ name: 'render-worker', env: 'renderWorker', code: place([{ code: src.slice(A, B), line: lineAt(A) }, { code: evaluate(text(tpl)), line: lineAt(tpl.start) }]) });
  return res;
}
