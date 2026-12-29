#!/usr/bin/env node
// THE WEB PIN AGAINST THE REPOSITORY ROOT (audit C7). The sequencer / live / chop / voice / stretch / chains-song goldens are made from a pinned copy of the web app
// (native/tests/web-ref, BETA-COMMIT), so a web change to a pinned file is tested nowhere native until the pin is moved. This compares every pinned file with the root's:
// a whole copy with its file, an excerpt piece by piece (a piece passes while the root still holds its text verbatim). Drift fails unless it is recorded, with the hash of
// the ROOT's text as it is now, in native/tests/web-ref/KNOWN-DRIFT.json, so the next web change to the same text fails again.
// Usage: node native/tools/web-ref-check.mjs [repoRoot]
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';
const ROOT = path.resolve(process.argv[2] || path.join(path.dirname(fileURLToPath(import.meta.url)), '../..'));
const REF = 'native/tests/web-ref', DRIFT = REF + '/KNOWN-DRIFT.json';
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8').replace(/\r\n/g, '\n');
const sha = s => crypto.createHash('sha256').update(s).digest('hex').slice(0, 16);
const COPIES = { 'seq-core.js': 'core/seq-core.js', 'core-processor.js': 'core/core-processor.js', 'chains-worklet.js': 'chains/chains-worklet.js' };
// The page's sequencer goldens pinned ahead of the root's with the core (a web fix changed them; webref.mjs webGoldenPath reads the pin's copy): optional, compared when the root has the file
const GOLDENS = { 'seq-electro-cmds.json': 'tests/golden/seq-electro-cmds.json' };
const EXCERPTS = { 'index-excerpt.js': 'index.html', 'mix-excerpt.js': 'index.html', 'chains-wiring-excerpt.js': 'index.html', 'stretch-excerpt.js': 'index.html' };

// An excerpt's pieces: the blocks under "// ==== index.html:A-B ====" heads, or (cut by name) each run of lines that starts in column 0 with something other than a closing bracket.
function pieces(text){
  const lines = text.replace(/\n+$/, '').split('\n').slice(1);   // line 1: the GENERATED header
  const byRange = lines.some(l => l.startsWith('// ==== '));
  const out = [];
  for (const l of lines){
    if (byRange ? l.startsWith('// ==== ') : /^[^\s})\]]/.test(l)) out.push(byRange ? [] : [l]);
    else out[out.length - 1].push(l);
  }
  return out.map(p => p.join('\n'));
}
// The root's text where a drifted piece was: from its first line (or the same declaration) to the function's closing brace, else as many lines as the piece has. '' when gone.
function rootRegion(root, piece){
  const lines = root.split('\n'), p = piece.split('\n'), head = p[0].match(/^(?:async )?function \w+\(|^(?:const|let) \w+ =/);
  let at = lines.indexOf(p[0]);
  if (at < 0 && head) at = lines.findIndex(l => l.startsWith(head[0]));
  if (at < 0) at = lines.findIndex(l => l.startsWith(p[0].slice(0, 24)));   // the line itself was edited: found by how it starts
  if (at < 0) return '';
  if (head && head[0].includes('function') && p.length > 1){ const end = lines.indexOf('}', at); if (end >= 0) return lines.slice(at, end + 1).join('\n'); }
  return lines.slice(at, at + p.length).join('\n');
}

const known = JSON.parse(read(DRIFT)), used = new Set(), problems = [];
let same = 0;
function drift(key, rootText, what){
  const hash = sha(rootText), k = known[key];
  used.add(key);
  if (k && k.root === hash) return;
  problems.push(what + (k ? ' has changed AGAIN since it was recorded' : ' differs from the pin') + '\n    ' + JSON.stringify(key) + ': { "root": "' + hash + '", "why": "..." }');
}
const pinned = fs.readdirSync(path.join(ROOT, REF)).filter(f => f !== 'BETA-COMMIT' && f !== path.basename(DRIFT));
for (const f of pinned){
  if (COPIES[f]){
    const root = read(COPIES[f]);
    if (root === read(REF + '/' + f)) same++; else drift(f, root, COPIES[f]);
  } else if (GOLDENS[f]){
    if (!fs.existsSync(path.join(ROOT, GOLDENS[f]))){ same++; continue; }   // (a partial root, as the check's own test makes)
    const root = read(GOLDENS[f]);
    if (root === read(REF + '/' + f)) same++; else drift(f, root, GOLDENS[f]);
  } else if (EXCERPTS[f]){
    const root = read(EXCERPTS[f]), inRoot = '\n' + root + '\n';
    for (const piece of pieces(read(REF + '/' + f))){
      if (inRoot.includes('\n' + piece + '\n')){ same++; continue; }
      const first = piece.split('\n')[0];
      drift(f + ' | ' + first.slice(0, 80), rootRegion(root, piece), EXCERPTS[f] + ' at "' + first.slice(0, 60) + '" (' + f + ')');
    }
  } else problems.push(REF + '/' + f + ' is a new pinned file: add it to COPIES, GOLDENS or EXCERPTS in native/tools/web-ref-check.mjs');
}
for (const f of [...Object.keys(COPIES), ...Object.keys(EXCERPTS)]) if (!pinned.includes(f)) problems.push(REF + '/' + f + ' is missing');
for (const key of Object.keys(known)) if (!used.has(key)) console.log('web pin check: note: ' + DRIFT + ' entry no longer needed: ' + key);

if (problems.length){
  console.error('web pin check: ' + problems.length + ' problem(s): the web changed and the native goldens (pinned at ' + read(REF + '/BETA-COMMIT').trim() + ') do not see it\n  ' + problems.join('\n  ') +
    '\nEither record it in ' + DRIFT + ' (the lines above), or move the pin: extract the new beta commit into an empty folder\n' +
    '  git archive <commit> index.html core chains/chains-worklet.js | tar -x -C DIR\n' +
    '  node native/tools/web-pin.mjs DIR <commit>\n' +
    '  node native/tools/web-pin-chains.mjs DIR <commit>      (first update its index.html line numbers)\n' +
    '  node native/tools/stretch-dump.mjs --pin DIR/index.html <commit>\n' +
    'then regenerate the goldens made from the pin, run the native tests, and empty the recorded entries.');
  process.exit(1);
}
console.log('web pin check: ' + same + ' pinned files and pieces equal the root, ' + used.size + ' recorded as drifted');
