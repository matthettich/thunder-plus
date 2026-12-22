#!/usr/bin/env node
// SHIP CHECK (audit C3 / F3): tools/ship-manifest.json says what each app ships. This checks the hand-kept lists against it:
// sw.js (web), electron/copy-app.js (desktop shell), and native/desktop/cmake/copy_web.cmake + native/android/app/build.gradle(.kts)
// when they are in the tree (the native branch), and that every file the pages load is listed. Exit 1 on any problem.
// Usage: node tools/ship-check.mjs --check [repoRoot]
import fs from 'node:fs'; import path from 'node:path'; import url from 'node:url';
const ARGS = process.argv.slice(2).filter(a => a !== '--check');
const ROOT = path.resolve(ARGS[0] || path.join(path.dirname(url.fileURLToPath(import.meta.url)), '..'));
const has = p => fs.existsSync(path.join(ROOT, p)), read = p => fs.readFileSync(path.join(ROOT, p), 'utf8');
const problems = [], notes = [];
const { entries } = JSON.parse(read('tools/ship-manifest.json'));

const globRe = g => new RegExp('^' + g.split(/(\*\*\/|\*\*|\*)/).map(s => s === '**/' ? '(?:.*/)?' : s === '**' ? '.*' : s === '*' ? '[^/]*' : s.replace(/[.+?^${}()|[\]\\]/g, '\\$&')).join('') + '$');
const matches = (globs, f) => globs.some(g => globRe(g).test(f));
const walk = p => !fs.statSync(path.join(ROOT, p)).isDirectory() ? [p]
  : fs.readdirSync(path.join(ROOT, p)).filter(n => !n.startsWith('.') && n !== 'node_modules').flatMap(n => walk(p + '/' + n));
// an entry's files as [repo path, path inside the entry] (a file entry is inside itself under its own name)
const filesOf = e => has(e.path) ? walk(e.path).map(f => [f, f === e.path ? path.posix.basename(f) : f.slice(e.path.length + 1)]) : [];
const entryOf = f => entries.find(e => f === e.path || f.startsWith(e.path + '/'));
for (const e of entries){
  if (!has(e.path) && !e.optional) problems.push('manifest lists ' + e.path + ', which does not exist');
  for (const t of ['web', 'shell', 'native']) if (!e[t] && !(e.why && e.why[t])) problems.push('manifest: ' + e.path + ' is left out of ' + t + ' without a reason');
}

// (a) web: every file of a web entry is precached by sw.js, or listed in notPrecached with a reason
const sw = read('sw.js'), cached = new Set();
for (const name of ['FILES', 'OPTIONAL']){
  const m = sw.match(new RegExp('const ' + name + '\\s*=\\s*\\[([\\s\\S]*?)\\];'));
  if (!m){ problems.push('sw.js: no ' + name); continue; }
  for (const x of m[1].matchAll(/'([^']+)'/g)){ const p = path.posix.normalize(x[1].split('?')[0]); if (p !== './' && p !== '.') cached.add(p.replace(/^\.\//, '')); }
}
for (const e of entries.filter(e => e.web)) for (const [f, inside] of filesOf(e))
  if (!cached.has(f) && !matches(Object.keys(e.notPrecached || {}), inside)) problems.push('web: sw.js does not precache ' + f + ' (add it to sw.js, or to notPrecached with a reason)');
for (const f of cached) if (!entryOf(f)?.web) problems.push('sw.js precaches ' + f + ', which the manifest does not list for web');

// (b) shell: electron/copy-app.js copies every shell entry
{
  const src = read('electron/copy-app.js'), m = src.match(/const PARTS\s*=\s*\[([^\]]*)\]/);
  if (!m) problems.push('electron/copy-app.js: no PARTS list');
  else {
    const parts = new Set([...m[1].matchAll(/'([^']+)'/g)].map(x => x[1]));
    for (const x of src.matchAll(/fs\.cpSync\(path\.join\(src, '([^']+)'\)/g)) parts.add(x[1]);   // lxr/, copied only when it is there
    for (const e of entries.filter(e => e.shell)) if (!parts.has(e.path)) problems.push('shell: electron/copy-app.js does not copy ' + e.path);
  }
}

// (c) native: the two native build steps (on the native branch only)
const native = entries.filter(e => e.native);
const covered = (label, inApp) => {
  for (const e of native){
    const miss = filesOf(e).filter(([f, inside]) => !inApp(f) && !matches(Object.keys(e.nativeSkip || {}), inside)).map(x => x[0]);
    if (miss.length) problems.push(label + ' leaves out ' + (miss.length === filesOf(e).length ? e.path : miss.join(', ')));
  }
};
const CMAKE = 'native/desktop/cmake/copy_web.cmake';
const GRADLE = ['native/android/app/build.gradle.kts', 'native/android/app/build.gradle'].find(has);
if (!has(CMAKE) && !GRADLE) notes.push('native build files are not in this tree (they are on the native branch): native part skipped');
else {
  if (!has(CMAKE)) problems.push('native: ' + CMAKE + ' is missing');
  else {
    const src = read(CMAKE).replace(/#.*$/gm, ''), parts = [...src.matchAll(/(?:set\(|list\(APPEND )PARTS\s+([^)]*)\)/g)].flatMap(m => m[1].trim().split(/\s+/));
    if (!parts.length) problems.push(CMAKE + ': no PARTS list');
    else covered(CMAKE, f => parts.some(p => f === p || f.startsWith(p + '/')));
  }
  if (!GRADLE) problems.push('native: the Android app/build.gradle(.kts) is missing');
  else {
    // the copyWebAssets task's from(repoRoot) { include(...) exclude(...) }
    const task = read(GRADLE).match(/"copyWebAssets"[\s\S]*?from\(repoRoot\)\s*\{([\s\S]*?)\}/);
    const globs = word => task ? [...task[1].replace(/\s\/\/.*$/gm, '').matchAll(new RegExp('\\b' + word + '\\(([^)]*)\\)', 'g'))].flatMap(m => [...m[1].matchAll(/["']([^"']+)["']/g)].map(x => x[1])) : [];
    const inc = globs('include'), exc = globs('exclude');
    if (!inc.length) problems.push(GRADLE + ': could not read the copyWebAssets include list');
    else covered(GRADLE, f => matches(inc, f) && !matches(exc, f));
  }
}

// (d) every file the pages, their scripts and their manifests name is in the manifest (literal paths; a folder prefix such as
// 'wavetables/' + id counts as that folder)
const loaded = new Map();   // repo path -> who loads it
const note = (by, dir, rel) => { const p = path.posix.normalize(path.posix.join(dir, rel)).replace(/\/$/, ''); if (p !== '.' && !/^(\.\.|tests|tools|docs)(\/|$)/.test(p) && has(p) && !loaded.has(p)) loaded.set(p, by); };
const REF = /["'`(]((?:\.{1,2}\/)?[\w.-]+(?:\/[\w.-]+)*\.(?:js|mjs|wasm|json|webmanifest|css|png|jpe?g|svg|gif|webp|woff2?|ttf|thunder|sf[23]|wav|bin))(?:\?[^"'`)\s]*)?["'`)]/g;
const PREFIX = /["'`]((?:\.{1,2}\/)?[\w.-]+(?:\/[\w.-]+)*\/)["'`]\s*\+/g;
// [file, the folder its relative paths are resolved from]: worklets and the client resolve against the page that loads them
const sources = [['index.html', '.'], ['chains/index.html', 'chains'], ['waves/index.html', 'waves']];
for (const d of ['.', 'core', 'chains', 'waves', 'pump', 'pump/synth', 'pump/ui', 'chiplive', 'lxr', 'fm-import'])
  if (has(d)) for (const n of fs.readdirSync(path.join(ROOT, d))) if (n.endsWith('.js') && !(d === '.' && (n === 'sw.js' || n === 'eslint.config.js'))) sources.push([path.posix.join(d, n), d === 'chains' || d === 'waves' ? d : '.']);
for (const [f, dir] of sources){
  if (!has(f)) continue;
  const src = read(f);
  for (const re of [REF, PREFIX]) for (const m of src.matchAll(re)) note(f, dir, m[1]);
}
for (const f of ['manifest.webmanifest', 'chains/manifest.webmanifest', 'waves/manifest.webmanifest']) if (has(f))
  for (const m of read(f).matchAll(/"src"\s*:\s*"([^"?]+)/g)) note(f, path.posix.dirname(f), m[1]);
for (const f of cached) note('sw.js', '.', f);
for (const [p, by] of loaded) if (!entryOf(p)?.web) problems.push(by + ' loads ' + p + ', which tools/ship-manifest.json does not list');

for (const n of notes) console.log('ship check: ' + n);
if (problems.length){ console.error('ship check: ' + problems.length + ' problem(s)\n  ' + [...new Set(problems)].join('\n  ')); process.exit(1); }
console.log('ship check: ' + entries.length + ' manifest entries, ' + loaded.size + ' loaded paths listed');
