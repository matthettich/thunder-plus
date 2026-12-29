// Web audit M2: THE REFERENCE OF THE …CHAINS RUN LIST (exact, Node only): which modules of a patch run in the node of a track (ChainsEngine._active of the real chains/chains-worklet.js), with and without telemetry.
//   node native/tools/chains-active-dump.mjs --golden   writes native/tests/golden/chains_active.json
//   node native/tools/chains-active-dump.mjs --check    exits 1 if the committed file differs from what the JS gives now (ctest chains_active_current)
//   node native/tools/chains-active-dump.mjs            prints the cases by name
//
// WHY A FILE OF ITS OWN. The audio goldens (chains_cases, chains_song) see a run list only through what it makes sound; a module that runs in the wrong node, or twice, can go unheard in them. Here the set itself is
// compared, for named patches (M2's cases: a Sidechain Out fed through Send / Receive, the drawn answer that stands, a Resample as a side tap) and for random ones (every kind of module the rule looks at, cables into
// settings, feedback cables, pairs in series, labels with no partner), each before and after edits of the parameters the list depends on (a Track In's / Chain Out's `track`, a pair's `lab`).
// A case: { name, patch, runs: [masks, ...] }, or with `edits: [[id, param, value], ...]` one more `masks` after each edit. masks: 8 numbers, the node of track 1..4 (focus 0..3) without telemetry, then with; bit i: the
// module i of patch.modules runs. (Ids are unique in every case, so the patch's order is the graph's.) The C++ side: native/tests/test_chains_active.cpp, through ChainsEngine::isActive.
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const require = createRequire(import.meta.url);
const H = require(path.join(ROOT, 'tests/helpers.js'));
const GOLD = path.join(ROOT, 'native/tests/golden/chains_active.json');
const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'chains/chains-worklet.js', ['soft']);

const M = (id, type, params, text) => Object.assign({ id, type }, params ? { params } : {}, text == null ? {} : { text });
const TI = (id, t) => M(id, 'trackIn', { track: t }), CO = (id, t) => M(id, 'chainOut', { track: t }), SO = id => M(id, 'scout', { snd: 1 }), RS = (id, rec) => M(id, 'resample', { rec: rec ? 1 : 0 });
const SND = (id, lab, text) => M(id, 'send', { lab }, text), RCV = (id, lab, text) => M(id, 'recv', { lab }, text), V = id => M(id, 'vca');
const C = (a, b, fb) => { const p = s => { const [m, q] = s.split('.'); return [m, q]; }; return Object.assign({ from: p(a), to: p(b) }, fb ? { fb: true } : {}); };
const P = (modules, cables) => ({ ti2: 1, st2: 1, modules, cables });
const cases = [];
const add = (name, patch, edits) => cases.push(Object.assign({ name, patch }, edits ? { edits } : {}));

// ---- (1) a Sidechain Out through Send / Receive ----
add('scout/pair-only', P([TI('a', 1), CO('c', 1), SND('s', 1), RCV('r', 1), SO('o'), TI('b', 2), M('k', 'sccomp', { sck: 1 }), CO('d', 2)], [C('a.out', 'c.in'), C('a.out', 's.in'), C('r.out', 'o.in'), C('b.out', 'k.in'), C('k.out', 'd.in')]),
  [['c', 'track', 3], ['r', 'lab', 2], ['s', 'lab', 2], ['c', 'track', 1]]);
add('scout/drawn-stands', P([TI('a', 1), CO('c', 1), SND('s', 1), RCV('r', 1), SO('o'), TI('b', 3), CO('d', 3)], [C('a.out', 'c.in'), C('a.out', 's.in'), C('r.out', 'o.in'), C('b.out', 'd.in'), C('b.out', 'o.in')]),
  [['d', 'track', 4], ['s', 'lab', 5]]);
add('scout/one-drawn-one-paired', P([TI('a', 2), CO('c', 2), SO('o'), SND('s', 1), RCV('r', 1), SO('p'), TI('b', 1), CO('d', 1), V('v')], [C('a.out', 'c.in'), C('a.out', 'o.in'), C('a.out', 's.in'), C('r.out', 'v.in'), C('v.out', 'p.in'), C('b.out', 'd.in')]));
add('scout/lowest-of-two-sends', P([TI('a', 3), CO('c', 3), SND('s', 1), TI('b', 2), CO('d', 2), SND('t', 1), RCV('r', 1), SO('o')], [C('a.out', 'c.in'), C('a.out', 's.in'), C('b.out', 'd.in'), C('b.out', 't.in'), C('r.out', 'o.in')]), [['d', 'track', 4]]);
add('scout/series', P([TI('a', 2), CO('c', 2), SND('s', 1), RCV('r', 1), SND('t', 2), RCV('u', 2), SO('o')], [C('a.out', 'c.in'), C('a.out', 's.in'), C('r.out', 't.in'), C('u.out', 'o.in')]));
add('scout/through-a-setting', P([TI('a', 2), M('l', 'lfo'), CO('c', 2), V('g'), SND('s', 1), RCV('r', 1), V('v'), TI('b', 4), SO('o')], [C('a.out', 'g.in'), C('g.out', 'c.in'), C('l.out', 'g.cv'), C('l.out', 's.in'), C('r.out', 'v.p:gain'), C('b.out', 'v.in'), C('v.out', 'o.in')]));
add('scout/no-partner', P([TI('a', 1), CO('c', 1), SND('s', 1), RCV('r', 3), SO('o')], [C('a.out', 'c.in'), C('a.out', 's.in'), C('r.out', 'o.in')]), [['r', 'lab', 1], ['r', 'lab', 0]]);
add('scout/text-label', P([TI('a', 2), CO('c', 2), SND('s', 0, ' Kick '), RCV('r', 0, 'kick'), SO('o')], [C('a.out', 'c.in'), C('a.out', 's.in'), C('r.out', 'o.in')]));
add('scout/pair-to-no-chain-out', P([TI('a', 1), SND('s', 1), RCV('r', 1), SO('o')], [C('a.out', 's.in'), C('r.out', 'o.in')]));
add('scout/send-side', P([TI('a', 1), SO('o'), SND('s', 1), RCV('r', 1), CO('c', 1)], [C('a.out', 'o.in'), C('a.out', 's.in'), C('r.out', 'c.in')]));   // the scout on the Send's side, the Chain Out on the Receive's
// ---- (2) a Resample as a side tap ----
add('resample/tap-running-chain', P([TI('a', 2), V('v'), CO('c', 1), RS('r', 1)], [C('a.out', 'v.in'), C('v.out', 'c.in'), C('v.out', 'r.in')]), [['c', 'track', 2]]);
add('resample/tap-track-in', P([TI('a', 1), RS('r', 1)], [C('a.out', 'r.in'), C('a.outR', 'r.inR')]), [['a', 'track', 3]]);
add('resample/tap-through-modules', P([TI('a', 3), V('v'), V('w'), RS('r')], [C('a.out', 'v.in'), C('v.out', 'w.in'), C('w.out', 'r.inR')]));
add('resample/unpatched', P([TI('a', 1), CO('c', 1), RS('r', 1)], [C('a.out', 'c.in')]));
add('resample/reaches-nothing', P([TI('a', 1), CO('c', 1), M('l', 'lfo'), V('v'), RS('r', 1)], [C('a.out', 'c.in'), C('l.out', 'v.in'), C('v.out', 'r.in')]));
add('resample/only-a-setting-runs', P([TI('a', 1), M('l', 'lfo'), V('g'), CO('c', 1), V('v'), RS('r', 1)], [C('a.out', 'g.in'), C('l.out', 'g.cv'), C('g.out', 'c.in'), C('l.out', 'r.p:rec'), C('l.out', 'v.p:gain'), C('v.out', 'r.in')]));
add('resample/setting-grows-once-fed', P([TI('a', 1), M('l', 'lfo'), RS('r', 1), M('k', 'lfo'), V('v'), RS('q', 1)], [C('a.out', 'r.in'), C('l.out', 'r.p:rec'), C('l.out', 'v.in'), C('k.out', 'v.cv'), C('v.out', 'q.in')]));   // q is fed only by what r's own setting brought in
add('resample/order-matters', P([M('k', 'lfo'), V('v'), RS('q', 1), TI('a', 1), M('l', 'lfo'), RS('r', 1)], [C('a.out', 'r.in'), C('l.out', 'r.p:rec'), C('l.out', 'v.in'), C('k.out', 'v.cv'), C('v.out', 'q.in')]));   // the same with q before r: q was judged first
add('resample/through-a-pair', P([TI('a', 2), CO('c', 2), SND('s', 1), RCV('r', 1), RS('x', 1)], [C('a.out', 'c.in'), C('a.out', 's.in'), C('r.out', 'x.in')]), [['r', 'lab', 2]]);
add('resample/into-a-resample', P([TI('a', 2), RS('x', 1), RS('y', 1)], [C('a.out', 'x.in'), C('x.out', 'y.in')]));
add('resample/feedback', P([M('l', 'lfo'), V('v'), RS('x', 1), TI('a', 4), V('w'), RS('y', 1)], [C('v.out', 'x.in'), C('x.out', 'v.in', true), C('a.out', 'w.in', true), C('w.out', 'y.in')]));
add('resample/key-chain', P([TI('a', 1), CO('c', 1), M('i', 'scin', { sck: 2 }), RS('x', 1)], [C('a.out', 'c.in'), C('i.out', 'x.in')]));   // a Sidechain In runs with telemetry only, unless something it feeds runs

// ---- random patches (a fixed xorshift32) ----
let s = 0x2545F491; const rnd = n => { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; return s % n; };
const OUTS = { trackIn: ['out', 'outR'], vca: ['out', 'outR'], lfo: ['out'], scin: ['out', 'env', 'duck'], sccomp: ['out', 'outR'], recv: ['out', 'outR'], resample: ['out', 'outR'] };
const INS = { chainOut: ['in', 'inR', 'p:level'], vca: ['in', 'inR', 'cv', 'p:gain'], lfo: ['p:rate'], scout: ['in', 'inR', 'p:level'], sccomp: ['in', 'inR', 'sc', 'p:mix'], send: ['in', 'inR'], resample: ['in', 'inR', 'p:rec'], scope: ['a', 'b'] };
for (const [t, l] of [...Object.entries(OUTS), ...Object.entries(INS)]){ const d = ctx.ChainsDSP.MODULES[t]; if (!d) throw new Error('no module ' + t); for (const p of l) if (!(p.startsWith('p:') ? p.slice(2) in d.params : p in d[OUTS[t] === l ? 'outputs' : 'inputs'])) throw new Error(t + ' has no ' + p); }
const POOL = ['trackIn', 'trackIn', 'chainOut', 'chainOut', 'vca', 'vca', 'vca', 'lfo', 'scout', 'scout', 'scin', 'sccomp', 'send', 'send', 'recv', 'recv', 'recv', 'resample', 'resample', 'resample', 'scope'];
const N_RANDOM = 500;
for (let i = 0; i < N_RANDOM; i++) {
  const n = 5 + rnd(10), mods = [];
  for (let k = 0; k < n; k++) { const t = POOL[rnd(POOL.length)], id = String.fromCharCode(97 + k); mods.push(t === 'trackIn' || t === 'chainOut' ? M(id, t, { track: 1 + rnd(4) }) : t === 'send' || t === 'recv' ? M(id, t, { lab: 1 + rnd(3) }) : M(id, t)); }
  const from = mods.filter(m => OUTS[m.type]), to = mods.filter(m => INS[m.type]), cabs = [];
  if (from.length && to.length) for (let k = 0, nc = 3 + rnd(2 * n); k < nc; k++) { const a = from[rnd(from.length)], b = to[rnd(to.length)], pa = OUTS[a.type], pb = INS[b.type]; cabs.push(C(`${a.id}.${pa[rnd(pa.length)]}`, `${b.id}.${pb[rnd(pb.length)]}`, rnd(9) === 0)); }
  const ed = [], tr = mods.filter(m => m.params); for (let k = 0; tr.length && k < 2; k++) { const m = tr[rnd(tr.length)]; ed.push(m.type === 'send' || m.type === 'recv' ? [m.id, 'lab', 1 + rnd(3)] : [m.id, 'track', 1 + rnd(4)]); }
  add('random/' + i, i % 5 ? P(mods, cabs) : { modules: mods, cables: cabs }, ed);   // (every fifth as an old patch: its right sides are added at the load)
}

function masks(E, mods) {
  const out = [];
  for (const tel of [false, true]) for (let f = 0; f < 4; f++) { E.telemetryOn = tel; E.focus = f; E._actKey = -1; const act = E._active(); let m = 0; mods.forEach((x, i) => { if (act.has(x.id)) m += 2 ** i; }); out.push(m); }
  return out;
}
for (const c of cases) {
  const E = new ctx.ChainsDSP.ChainsEngine(48000, { focus: 0, quality: 'full', transport: { tempo: 120, lpb: 4, ticks: 6, playing: false } });
  E.loadPatch(JSON.parse(JSON.stringify(c.patch)));
  c.runs = [masks(E, c.patch.modules)];
  for (const [id, k, v] of c.edits || []) { E.setParam(id, k, v); c.runs.push(masks(E, c.patch.modules)); }
}
const text = '{"tool":"native/tools/chains-active-dump.mjs","worklet":"chains/chains-worklet.js","cases":[\n' + cases.map(c => JSON.stringify(c)).join(',\n') + '\n]}\n';
if (process.argv.includes('--golden')) { fs.writeFileSync(GOLD, text); console.log(`wrote ${path.relative(ROOT, GOLD)}: ${cases.length} cases`); }
else if (process.argv.includes('--check')) {
  if ((fs.existsSync(GOLD) ? fs.readFileSync(GOLD, 'utf8').replace(/\r\n/g, '\n') : '') !== text) { console.error('chains_active.json is not what chains/chains-worklet.js gives now: run node native/tools/chains-active-dump.mjs --golden and look at the diff'); process.exit(1); }
  console.log('chains_active.json is current');
} else for (const c of cases) if (!c.name.startsWith('random/')) console.log(c.name, c.runs.map(r => r.map((m, i) => (i % 4 ? '' : i ? ' | ' : '') + '[' + c.patch.modules.filter((x, k) => m / 2 ** k & 1).map(x => x.id).join('') + ']').join('')).join('  ->  '));
