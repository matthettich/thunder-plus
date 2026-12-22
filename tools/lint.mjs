#!/usr/bin/env node
// LINT (review P2-8): copies each page's inline <script> blocks into .lint/ (blank lines kept, so line numbers match the page),
// then runs ESLint with eslint.config.mjs over them, electron/, sw.js, thunder-core-client.js, the audio worklets and the
// worklet / worker sources inside index.html (tools/lint-files.mjs lists those). Needs eslint@9 + globals + acorn:
//   npm i --no-save acorn@8 eslint@9 globals@15 && npm run lint
import fs from 'node:fs'; import path from 'node:path'; import url from 'node:url';
import { WORKLET_FILES, CORE, coreProgram, pagePrograms } from './lint-files.mjs';
const ROOT = path.resolve(path.dirname(url.fileURLToPath(import.meta.url)), '..'), OUT = path.join(ROOT, '.lint');
let ESLint; try { ({ ESLint } = await import('eslint')); } catch (e) { console.error('lint: eslint is not installed (npm i --no-save eslint@9 globals@15)'); process.exit(2); }
fs.rmSync(OUT, { recursive: true, force: true }); fs.mkdirSync(OUT, { recursive: true });
const name = (page, mod) => page.replace(/\//g, '__') + (mod ? '.module.mjs' : '.js');
for (const page of ['index.html', 'chains/index.html', 'waves/index.html']){
  // a page's classic scripts share one scope, as in the browser: one file; each module script is its own file. Tags count only at a
  // line's start (a '<script>' inside a JS string is not one); lines outside the scripts are left blank so line numbers match the page.
  const lines = fs.readFileSync(path.join(ROOT, page), 'utf8').split('\n'), files = { classic: lines.map(() => '') }; let cur = null, n = 0;
  lines.forEach((l, i) => {
    if (cur === null){ const m = l.match(/^(\s*)<script( type="module")?>(.*)$/); if (m && !/<\/script>\s*$/.test(l)){ cur = m[2] ? 'm' + (n++) : 'classic'; files[cur] = files[cur] || lines.map(() => ''); files[cur][i] = ' '.repeat(l.length - m[3].length) + m[3]; } return; }
    if (/^\s*<\/script>/.test(l)){ cur = null; return; } files[cur][i] = l;
  });
  for (const [k, v] of Object.entries(files)) fs.writeFileSync(path.join(OUT, name(page, k !== 'classic') .replace('.module', k === 'classic' ? '' : '.' + k + '.module')), v.join('\n'));
}
// worklet / worker sources from index.html, and the core (generated declarations + the current processor file)
const sources = {};   // .lint file -> the name its messages are shown under
for (const p of pagePrograms()){ const f = p.env + '__' + p.name + '.js'; fs.writeFileSync(path.join(OUT, f), p.code); sources[f] = 'index.html (' + p.name + ' source)'; }
const core = coreProgram(); fs.writeFileSync(path.join(OUT, 'worklet__core.js'), core.code);
const eslint = new ESLint({ cwd: ROOT });
const res = await eslint.lintFiles(['.lint/*.js', '.lint/*.mjs', 'electron/*.js', 'sw.js', 'thunder-core-client.js', 'core/patch-macro.js', 'chains/macro-ui.js', ...WORKLET_FILES]);
for (const r of res) if (r.filePath.startsWith(OUT)){
  const f = path.relative(OUT, r.filePath);
  if (sources[f]) r.filePath = sources[f];
  else if (f === 'worklet__core.js'){   // the processor file's messages get its own line numbers
    const hand = r.messages.every(m => m.line > core.handAt);
    if (hand) for (const m of r.messages){ m.line -= core.handAt; if (m.endLine) m.endLine -= core.handAt; }
    r.filePath = hand ? CORE.hand : CORE.generated;
  }
}
for (const r of res) if (r.filePath.startsWith(OUT)) r.filePath = path.relative(OUT, r.filePath).replace(/__/g, '/').replace(/\.(m\d+\.module\.mjs|js)$/, (_, x) => x === 'js' ? '' : ' (module script)');
const out = (await eslint.loadFormatter('stylish')).format(res), errs = res.reduce((n, r) => n + r.errorCount, 0);
if (out) console.log(out);
console.log('lint: ' + res.length + ' files, ' + errs + ' error(s)');
process.exit(errs ? 1 : 0);
