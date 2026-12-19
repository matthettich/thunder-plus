// …waves live edits (29 Nov; owner: "I can't hear updates when I make them in a waves patch"). An edit on the waves screen reaches the song's live waves nodes at once and is applied IN PLACE:
// the thunder-wlive node's {ed} message (WavesLiveProc), the page's copy of what the nodes play (wvLiveMod, wvAudioKey in index.html) and the editor's forwarding (hostEd in waves/index.html).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');

const src = H.read('index.html'), ed = H.read('waves/index.html');
const DSP = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'waves/dsp/thunder-dsp.wasm'))), TFX = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'waves/dsp/tfx.wasm')));
const wlCtx = () => { const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'waves/waves-worklet.js'); return ctx; };
const mod = (id, type, params) => ({ id, type, scope: 'mono', params: params || {} });
const knobDoc = () => ({ format: 'waves.patch', version: 1, modules: [mod('k', 'knob', { n: 2, value: .5, min: 0, max: 1 }), mod('o', 'out', { slot: 1, level: 1 })], cables: [{ from: ['k', 'out'], to: ['o', 'in'] }] });
const PARAMS = () => { const q = { bpm: [120] }; for (let k = 1; k <= 8; k++) q['k' + k] = [-1]; for (let j = 0; j < 4; j++) { q['t' + j] = [0]; q['g' + j] = [0]; q['l' + j] = [0]; q['r' + j] = [1]; q['v' + j] = [100]; } return q; };
const mean = p => { let m = 0; for (let b = 0; b < 20; b++) { p.quiet = 0; const out = [[new Float32Array(128), new Float32Array(128)]]; p.process([[]], out, PARAMS()); m = out[0][0].reduce((a, v) => a + v, 0) / 128; } return m; };
const node = doc => { const ctx = wlCtx(); ctx.WavesDSP; const C = ctx.__registered['thunder-wlive']; return new C({ processorOptions: { dspBytes: DSP, tfxBytes: TFX, doc, p: { bus: 1, level: 0, drive: 0 } } }); };
const send = (p, d) => p.port.onmessage({ data: d });

test('thunder-wlive {ed}: a value changes in place (same graph: no reload), and is heard', () => {
  const p = node(knobDoc()), g0 = p.e.graph, base = mean(p);
  assert.ok(base > .1, 'Value .5 gives a steady level (' + base + ')');
  send(p, { ed: { op: 'param', id: 'k', name: 'value', value: 1 } });
  const hi = mean(p); assert.ok(hi > base * 1.5, `value 1 is louder (${base} -> ${hi})`);
  send(p, { ed: { op: 'params', list: [['k', 'value', .25]] } });
  const lo = mean(p); assert.ok(lo < base * .75 && lo > 0, `value .25 is quieter (${base} -> ${lo})`);
  assert.equal(p.e.graph, g0, 'the engine kept its graph: the patch was not reloaded');
});

test('thunder-wlive {ed}: cables and modules change in place', () => {
  const p = node(knobDoc()), g0 = p.e.graph, base = mean(p);
  send(p, { ed: { op: 'disconnect', a: ['k', 'out'], b: ['o', 'in'] } });
  assert.ok(Math.abs(mean(p)) < 1e-4, 'no cable: silence');
  send(p, { ed: { op: 'connect', a: ['k', 'out'], b: ['o', 'in'] } });
  assert.ok(Math.abs(mean(p) - base) < 1e-3, 'the cable is back');
  send(p, { ed: { op: 'add', id: 'k2', type: 'knob', params: { n: 3, value: 1, min: 0, max: 1 } } });
  send(p, { ed: { op: 'connect', a: ['k2', 'out'], b: ['o', 'in'] } });
  const two = mean(p); assert.ok(two > base * 1.5, `a second knob adds to the input (${base} -> ${two})`);
  send(p, { ed: { op: 'remove', id: 'k2' } });
  assert.ok(Math.abs(mean(p) - base) < 1e-3, 'the module is gone, with its cable');
  assert.equal(p.e.graph, g0, 'still the same graph');
});

test('thunder-wlive {ed}: an op that is not a patch edit is ignored; a {doc} still reloads', () => {
  const p = node(knobDoc()), g0 = p.e.graph, base = mean(p);
  for (const m of [{ op: 'patch', value: { modules: [], cables: [] } }, { op: 'noteOn', pitch: 60, vel: 1 }, { op: 'panic' }, { op: 'quality', value: 'eco' }, null, 7, { op: 5 }]) send(p, { ed: m });
  assert.equal(p.e.graph, g0); assert.ok(Math.abs(mean(p) - base) < 1e-3, 'nothing changed');
  const d = knobDoc(); d.modules[0].params.value = 1; send(p, { doc: d });
  assert.notEqual(p.e.graph, g0, 'a whole patch is a reload'); assert.ok(mean(p) > base * 1.5);
});

// the page's side: cut the three functions out of index.html and run them with stand-ins for WV and the player
const cut = name => { const a = src.indexOf('function ' + name + '('); assert.ok(a >= 0, name + ' not found'); let i = src.indexOf('{', a), n = 0; for (; i < src.length; i++) { if (src[i] === '{') n++; else if (src[i] === '}' && --n === 0) break; } return src.slice(a, i + 1); };
const page = () => {
  const sent = { ed: [], doc: [] };
  const ctx = vm.createContext({ JSON, Object, Array, String, Math, WV: { doc: null }, kit: { waves: null, voices: [] }, rt: { pl: { wlEd: m => sent.ed.push(m), wlDoc: d => sent.doc.push(d) } }, markChange() {}, tpLog() {}, tp: { nc: false }, nslots: () => 0, usesWaves: () => false, dirty: [], cache: [], save() {}, sTimer: 0, setTimeout: () => 0, clearTimeout() {} });
  vm.runInContext(['wvAudioKey', 'wvLiveDoc', 'wvLiveMod', 'ncWavesEdit', 'wavesChanged'].map(cut).join('\n'), ctx);
  return { ctx, sent, run: s => vm.runInContext(s, ctx) };
};

test('wvAudioKey: what is heard, not where things sit', () => {
  const { ctx } = page(), k = ctx.wvAudioKey, a = knobDoc(), b = knobDoc();
  b.view = { x: 9, y: 9, zoom: 2 }; b.modules[0].pos = [500, 20]; b.modules[0].collapsed = true; b.cables[0].bend = .4; b.meta = { modified: 5 }; b.modules.reverse();
  b.modules[1].params = { max: 1, min: 0, value: .5, n: 2 };   // (another key order)
  assert.equal(k(a), k(b), 'view, positions, bends, order: the same sound');
  const c = knobDoc(); c.modules[0].params.value = .51; assert.notEqual(k(a), k(c), 'a value');
  const d = knobDoc(); d.cables = []; assert.notEqual(k(a), k(d), 'a cable');
  const e = knobDoc(); e.cables[0].fb = true; assert.notEqual(k(a), k(e), 'a feedback mark');
  const f = knobDoc(); f.modules[0].text = 'a+b'; assert.notEqual(k(a), k(f), 'a text');
  const g = knobDoc(); g.transport = { tempo: 99 }; assert.notEqual(k(a), k(g), 'the transport');
  assert.equal(k(null), 'null');
});

test('wvLiveMod + wavesChanged: mirrored edits go to the nodes at once and the hand-off does not reload them', () => {
  const { ctx, sent, run } = page();
  ctx.kit.waves = knobDoc(); run('wavesChanged(false)');
  assert.equal(sent.doc.length, 1, 'the first patch goes to the nodes whole');
  // the editor: a value, a new module and its cable (the same messages its own engine gets), then the hand-off of the patch that has them
  const next = knobDoc(); next.modules[0].params.value = .9; next.modules.push(Object.assign(mod('k2', 'knob', { n: 3, value: 1, min: 0, max: 1 }), { pos: [10, 10] })); next.cables.push({ from: ['k2', 'out'], to: ['o', 'in'], bend: 0 }); next.view = { x: 3 };
  for (const m of [{ op: 'params', list: [['k', 'value', .7], ['k', 'value', .9]] }, { op: 'add', id: 'k2', type: 'knob', params: { n: 3, value: 1, min: 0, max: 1 }, pos: [10, 10] }, { op: 'connect', a: ['k2', 'out'], b: ['o', 'in'] }]) ctx.wvLiveMod(m);
  assert.equal(sent.ed.length, 3, 'each edit was forwarded');
  ctx.kit.waves = next; run('wavesChanged(true)');
  assert.equal(sent.doc.length, 1, 'the nodes already play it: no reload');
  // an edit that was NOT mirrored (a value changed behind the editor's back) still gets the whole patch
  const odd = JSON.parse(JSON.stringify(next)); odd.modules[0].params.value = .1; ctx.kit.waves = odd; run('wavesChanged(true)');
  assert.equal(sent.doc.length, 2, 'a difference is a reload');
  // remove (its cables go with it), disconnect, text; junk is neither applied nor forwarded
  const n0 = sent.ed.length;
  for (const m of [null, {}, { op: 'patch', value: {} }, { op: 'noteOn', pitch: 60 }, { op: 'params' }, { op: 'connect', a: 'x' }]) ctx.wvLiveMod(m);
  assert.equal(sent.ed.length, n0, 'not patch edits');
  ctx.wvLiveMod({ op: 'remove', id: 'k2' }); ctx.wvLiveMod({ op: 'disconnect', a: ['k', 'out'], b: ['o', 'in'] }); ctx.wvLiveMod({ op: 'text', id: 'k', value: 'x' });
  const after = JSON.parse(JSON.stringify(odd)); after.modules = after.modules.filter(m => m.id !== 'k2'); after.cables = []; after.modules[0].text = 'x';
  ctx.kit.waves = after; run('wavesChanged(true)');
  assert.equal(sent.doc.length, 2, 'the copy followed remove / disconnect / text');
  // a new song's patch (WV.doc replaced without a hand-off): the copy is made afresh, a stale one is never trusted
  run('WV.doc = ' + JSON.stringify(knobDoc()) + '; kit.waves = WV.doc'); ctx.wvLiveMod({ op: 'param', id: 'k', name: 'value', value: 1 });
  assert.equal(run('WV.live.modules.find(m => m.id === "k").params.value'), 1); assert.equal(run('WV.liveOf === WV.doc'), true);
  assert.equal(sent.doc.length, 3, 'the nodes that were still there may play the old patch: they get the new one whole, once, before the edit');
  ctx.wvLiveMod({ op: 'param', id: 'k', name: 'value', value: .5 }); assert.equal(sent.doc.length, 3, 'and only once');
  run('WV.doc = ' + JSON.stringify(knobDoc()) + '; kit.waves = WV.doc'); ctx.wvLiveMod({ op: 'noteOn', pitch: 60 }); ctx.wvLiveMod(null);
  assert.equal(sent.doc.length, 3, 'something that is not a patch edit sends nothing and makes no copy'); assert.equal(run('WV.liveOf === WV.doc'), false);
  assert.ok(/wlOK\.has\(ctx\)/.test(src.slice(src.indexOf('liveState: '), src.indexOf('liveState: ') + 400)), 'LIVE only when this context has the live worklet');
  assert.ok(!/chip\.offsetParent/.test(ed), 'the chip, hidden at first, is still asked for');
});

test('the editor forwards every engine edit to the host, and the page takes them', () => {
  const n = (s, re) => (s.match(re) || []).length;
  // every place that edits the engine's patch also tells the host (a new bridge call without a hostEd beside it would be heard in the editor only)
  for (const [op, br] of [['add', /bridge\.addModule\(/g], ['remove', /bridge\.removeModule\(/g], ['connect', /bridge\.connect\(/g], ['disconnect', /bridge\.disconnect\(/g]])
    assert.equal(n(ed, new RegExp("hostEd\\([^;]*op:'" + op + "'", 'g')), n(ed, br), op + ': one hostEd per bridge call');
  assert.equal(n(ed, /bridge\.setParam\(/g), n(ed, /hostEd\.param\(/g), 'param: one hostEd.param per bridge.setParam');
  assert.ok(/hostEd\.flush\(\); TW\.save\(/.test(ed), 'waiting values go before the hand-off');
  assert.ok(/const LIVE_MIRROR = true;/.test(ed) && /TW\.mod && \(!bridge \|\| LIVE_MIRROR\)\) TW\.mod\(\{ op:'text'/.test(ed) && /const LIVE_MIRROR = false;/.test(H.read('chains/index.html')), 'a typed formula (the shared block): waves tells the host too, chains as before');
  assert.ok(/mod: m => \{ try \{ wvLiveMod\(m\); \}/.test(src), 'thunderWaves.mod');
  assert.ok(/doc:\(WV\.live && WV\.liveOf === WV\.doc \? WV\.live : WV\.doc\)/.test(src), 'a new node starts from the edited patch');
  const v = src.match(/waves\/waves-worklet\.js\?v=(\d+)/g); assert.ok(v && new Set(v).size === 1, 'one worklet version in the page');
  assert.ok(H.read('sw.js').includes(v[0].replace('waves/', './waves/')) && ed.includes(v[0].replace('waves/', './')), 'the same version in sw.js and the editor');
});

// 29 Nov (build 706): the names (Notes In, Bus) and the LIVE / RENDERED chip.
test('Notes In and Bus: the old names are gone from the pages, the chip is wired', () => {
  const chains = H.read('chains/index.html');
  for (const [n, s] of [['index.html', src], ['waves', ed], ['chains', chains]]) assert.ok(!/Waves In|Host In/.test(s.replace(/\[581,[^\n]*/, '')) || n === 'index.html' && !/Waves In|Host In/.test(s.split('const CHANGES')[0]), n + ': no Waves In / Host In');
  assert.ok(/hostIn:\{ label:'Notes In'/.test(ed) && /'Bus ' \+ \(i \+ 1\)/.test(ed) && /o\.textContent = 'Bus ' \+ k/.test(src), 'module label and both selectors');
  assert.ok(/type:'hostIn'|hostIn/.test(ed) && /Track In/.test(chains) && /Chain Out/.test(chains), 'ids and the chains modules are as before');
  assert.ok(/EMBED\)\{\s*const chip = document\.getElementById\('lvchip'\)/.test(ed) && /TW\.liveState \? TW\.liveState\(\)/.test(ed) && /setInterval\(tick, 1000\)/.test(ed), 'chip polled once a second, embedded only');
  assert.ok(/\.bar > \.lvchip\{display:none\}/.test(ed) && /'cpuv', 'lvchip'/.test(ed), 'chip leaves the narrow bar');
});
