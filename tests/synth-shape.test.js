// SHAPE PANEL (design build step 5, 24 Dec; build 902 adds FM Drum, Skin and the live dot; 903 the attack / decay / sustain / release engines): an engine's curves with handles. The maths is pure (cut from index.html); the real-page checks are opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const html = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
const src = html.slice(html.indexOf('/* SHAPE MATHS BEGIN'), html.indexOf('/* SHAPE MATHS END */'));
// (the engines' own classes too: some definitions read their tables)
const classes = html.slice(html.indexOf('class BassCore {'), html.indexOf('const XENG = {'));
const NAMES = 'shapeStep, shapeFit, shapeFitAll, shapePts, shapePick, shapeRange, shapeBend, shapeBendSt, shapeDotPath, shapeFrom, shapeTimes, shapeDef, SHAPES, SHAPE_BOWED';
const { shapeStep, shapeFit, shapeFitAll, shapePts, shapePick, shapeRange, shapeBend, shapeBendSt, shapeDotPath, shapeFrom, shapeTimes, shapeDef, SHAPES, SHAPE_BOWED, ...K } = new Function(
  'const stereoTrim = L => L; const songBpm = () => 120;' + classes + src + '; return {' + NAMES + ', ModalCore, PianoCore, TineEPCore, StringsCore, ScannedCore, ResynthCore, WindCore, PartialsCore, BlipVoice, BassCore, VoxCore};')();
// the …pump synths with a Shape (build 905); their live twins are the same names with an 'l'
const PUMP = ['pmono', 'ppoly', 'porbit', 'pgloss', 'ptract', 'pfreeze', 'pwob', 'pvector', 'pzip', 'pcoil', 'pmodal'];
const isPump = k => PUMP.includes(k) || PUMP.includes(k.slice(0, -1));
// build 907: the engines with an envelope per drum or operator (checked further down)
const LX = ['lxdrum', 'lxsnare', 'lxcym', 'lxhat'], D907 = ['pstrike', 'pkit', 'pboing', 'plife', 'px0x', 'pphase'];
const is907 = k => LX.includes(k) || D907.includes(k) || D907.includes(k.slice(0, -1));
const base = { pitch: 55, bend: 24, bendT: 30, tdec: 450, tLev: 0.85, nDec: 160, nLev: 0 };
const all = G => [...G.pitch, ...G.tone, ...(G.noise || []), ...G.handles.map(k => [k.x, k.y]), ...G.ticks.map(k => [k.x, G.base])];

test('the formulas it draws are ToneDrum.render\'s', () => {
  assert.match(html, /const t = i \/ sr, fe = Math\.exp\(-t \/ bt\), f = f0 \* Math\.pow\(2, p\.bend \* fe \/ 12\)/);
  assert.match(html, /aT = Math\.exp\(-t \/ td \* 1\.0\)/);
  assert.match(html, /nz \* Math\.exp\(-t \/ nd\) \* p\.nLev/);
});
test('extremes: no NaN, everything inside the box', () => {
  for (const [w, h] of [[640, 100], [740, 176], [120, 60]])
    for (const tdec of [1, 4000]) for (const bendT of [1, 800]) for (const bend of [-24, 0, 48]) for (const nLev of [0, 1]) for (const tLev of [0, 1]) for (const pitch of [20, 4000]) {
      const G = shapePts({ ...base, pitch, bend, bendT, tdec, tLev, nLev, nDec: 3000 }, w, h, { pad: 20 });
      for (const [x, y] of all(G)) assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= 0 && x <= w && y >= 0 && y <= h, `${x},${y} in ${w}x${h} ${[tdec, bendT, bend, nLev, tLev, pitch]}`);
    }
  for (const [x, y] of all(shapePts({ pitch: 'x', bend: NaN, tdec: undefined }, 300, 90))) assert.ok(Number.isFinite(x) && Number.isFinite(y));
});
test('the knee sits at t = tdec with 1/e of the start; the noise knee likewise, and noise hides at level 0', () => {
  const G = shapePts({ ...base, nLev: 0.6 }, 700, 176);
  const [ls, lk, nk] = ['ls', 'lk', 'nk'].map(id => G.handles.find(k => k.id === id));
  assert.ok(Math.abs(lk.x - (G.x0 + Math.sqrt(450 / G.T) * (G.x1 - G.x0))) < 1e-9, 'square-root time axis');
  assert.ok(Math.abs((G.base - lk.y) / (G.base - ls.y) - 1 / Math.E) < 1e-9);
  assert.ok(G.tone.some(q => q[0] === lk.x && q[1] === lk.y), 'the handle is on the curve');
  assert.ok(Math.abs((G.base - nk.y) - 0.6 / Math.E * G.amp) < 1e-9);
  const pk = G.handles.find(k => k.id === 'pk'); assert.ok(G.pitch.some(q => q[0] === pk.x && q[1] === pk.y));
  assert.ok(G.tone.length >= 5 && G.tone.length <= 7, 'about six points');
  const Q = shapePts(base, 700, 176); assert.equal(Q.noise, null); assert.ok(!Q.handles.some(k => k.id === 'nk'));
  assert.ok(shapePts(base, 700, 176, { noise: true }).handles.some(k => k.id === 'nk'), 'kept while a drag holds it');
});
test('range from the longest time, frozen on request; negative bend starts below and rises', () => {
  assert.ok(Math.abs(shapeRange(base) - 1500) < 1e-9);
  assert.ok(shapeRange({ ...base, nDec: 3000 }) === shapeRange(base), 'a silent noise does not stretch the axis');
  assert.ok(shapeRange({ ...base, nDec: 3000, nLev: 0.5 }) > 9000);
  assert.equal(shapePts({ ...base, tdec: 4000 }, 700, 176, { range: 1500 }).T, 1500);
  const down = shapePts({ ...base, bend: -12, pitch: 400 }, 700, 176).pitch; assert.ok(down[0][1] > down[down.length - 1][1]);
  for (const b of [-24, -1, 0, 7, 48]) for (const bf of [0.25, 0.55]) assert.ok(Math.abs(shapeBendSt(shapeBend(b, bf), bf) - b) < 1e-9);
});
test('every bend from -24 to +48 has its own place at every pitch, inside the box (review: it pinned from about +26 and below -6)', () => {
  for (const pitch of [20, 55, 160, 1000, 4000]) for (const [w, h] of [[640, 100], [740, 176]]){
    let last = Infinity;
    for (let bend = -24; bend <= 48; bend++){
      const G = shapePts({ ...base, pitch, bend }, w, h), y = G.handles[0].y;
      assert.ok(y < last - 0.05 && y >= G.top - 1e-9 && y <= G.base + 1e-9, `${pitch} Hz ${bend} st: ${y} after ${last}`); last = y;
    }
  }
});
test('ticks: the decay with its unit, no two crowded', () => {
  const G = shapePts(base, 640, 100);
  assert.ok(G.ticks.some(k => k.label === '450 ms') && G.ticks.some(k => k.label === '30') && G.ticks.some(k => k.label === '1 s'));
  const xs = G.ticks.map(k => k.x).sort((a, b) => a - b); for (let i = 1; i < xs.length; i++) assert.ok(xs[i] - xs[i - 1] >= 36);
});
test('overlapping handles: the nearest wins, a tie goes to the one last used, outside every square nothing', () => {
  const H = [{ id: 'ps', x: 20, y: 20 }, { id: 'ls', x: 20, y: 30 }];
  assert.equal(shapePick(H, 20, 22, 20, '').id, 'ps');
  assert.equal(shapePick(H, 20, 28, 20, 'ps').id, 'ls');
  assert.equal(shapePick(H, 20, 25, 20, 'ls').id, 'ls');
  assert.equal(shapePick(H, 20, 25, 20, 'ps').id, 'ps');
  assert.equal(shapePick(H, 200, 25, 20, 'ps'), null);
});

/* ---------- FM Drum and Skin (build 902) ---------- */
const fm = { pitch: 52, bend: 30, bendT: 40, dec: 450, curve: 0.6, ndec: 120, noise: 0 };
const sk = { pitch: 110, tension: 0.5, tenT: 80, dec: 600, muffle: 0.5, damp: 0.5 };
const by = (G, id) => G.handles.find(k => k.id === id), onLine = (line, k) => line.some(q => Math.abs(q[0] - k.x) < 1e-9 && Math.abs(q[1] - k.y) < 1e-9);
const lev = (G, k) => (G.base - k.y) / G.amp;   // loudness at a handle, 1 = the start

test('the formulas it draws are FmDrumCore.render\'s and SkinCore.render\'s', () => {
  // FM Drum: amp, bend and noise
  assert.ok(html.includes('const env = Math.exp(-t / dec) * (1 - p.curve) + p.curve * (t < dec ? 1 - Math.pow(t / dec, 2) * 0.5 : 0.5 * Math.exp(-(t - dec) / (dec * 0.4)));'));
  assert.ok(html.includes('f = Math.min(sr * 0.4, f0 * Math.pow(2, p.bend / 12 * Math.exp(-t / bT)))'));
  assert.ok(html.includes('y += lpn2 * p.noise * 1.6 * Math.exp(-t / nd);'));
  // Skin: each mode's time, the bend, and the strike noise living inside the mallet hit
  assert.ok(html.includes('const tau = dec / (1 + (ratio - 1) * (0.3 + p.damp * 2)) / (1 + p.muffle * 3 * ratio * ratio * 0.3);'));
  assert.ok(html.includes('const tT = Math.max(0.005, p.tenT / 1000), bend = p.tension * p.tension * 24'));
  assert.ok(html.includes('const t = i0 / sr, fm = Math.pow(2, bend / 12 * Math.exp(-t / tT));'));
  assert.ok(html.includes('(i < hitLen * 6 ? p.noise'));
});
test('every definition: its rows are the engine\'s own sliders', () => {
  const own = { blip: 'BLU', bass: 'BU', vox: 'VU' };
  for (const [eng, S] of [...Object.entries(SHAPES).filter(([k]) => !isPump(k) && k !== 'layers' && !is907(k)), ['modal', SHAPE_BOWED]]){
    const from = own[eng] ? html.indexOf(`const ${own[eng]} = {`) : html.indexOf(`  ${eng}:{title:`, html.indexOf('const XUI = {')), rows = html.slice(from, html.indexOf(own[eng] ? '\n};' : 'secs:[', from));
    const keys = [...Object.values(S.handles).flatMap(d => [d.x, d.y]).filter(Boolean), ...S.say];
    for (const k of keys) assert.match(rows, new RegExp(`\\b${k}:\\{l:`), eng + ' has no row ' + k);
  }
});
test('FM Drum: the decay handle sits at t = dec, where Curve leaves 37% to 50%; the bend and noise handles on their lines; no level handle', () => {
  for (const [curve, want] of [[0, 1 / Math.E], [1, 0.5], [0.6, 0.4 / Math.E + 0.3]]){
    const G = shapePts({ ...fm, curve }, 700, 176, { eng: 'fmdrum' }), lk = by(G, 'lk');
    assert.ok(Math.abs(lk.x - (G.x0 + Math.sqrt(450 / G.T) * (G.x1 - G.x0))) < 1e-9);
    assert.ok(Math.abs(lev(G, lk) - want) < 1e-9, curve + ': ' + lev(G, lk));
    assert.ok(onLine(G.tone, lk)); assert.ok(onLine(G.pitch, by(G, 'pk')));
    assert.ok(Math.abs((G.base - G.tone[0][1]) / G.amp - 1) < 1e-9, 'starts at full');
  }
  const Q = shapePts(fm, 700, 176, { eng: 'fmdrum' }); assert.deepEqual(Q.handles.map(k => k.id), ['ps', 'pk', 'lk']); assert.equal(Q.noise, null);
  const N = shapePts({ ...fm, noise: 0.5 }, 700, 176, { eng: 'fmdrum' }), nk = by(N, 'nk');
  assert.ok(Math.abs(lev(N, nk) - 0.5 / Math.E) < 1e-9 && onLine(N.noise, nk));
  assert.ok(Math.abs(nk.x - (N.x0 + Math.sqrt(120 / N.T) * (N.x1 - N.x0))) < 1e-9);
  assert.equal(shapeRange({ ...fm, ndec: 2000 }, 'fmdrum'), 1500);
  assert.ok(shapeRange({ ...fm, ndec: 2000, noise: 0.1 }, 'fmdrum') > 6000);
});
test('Skin: the decay handle sits where the lowest mode has fallen to 37% (dec / (1 + 0.9 muffle)); Tension bend is tension² x 24 st; no noise curve', () => {
  const G = shapePts(sk, 700, 176, { eng: 'skin' }), lk = by(G, 'lk'), tau = 600 / 1.45;
  assert.ok(Math.abs(lk.x - (G.x0 + Math.sqrt(tau / G.T) * (G.x1 - G.x0))) < 1e-9 && Math.abs(lev(G, lk) - 1 / Math.E) < 1e-9 && onLine(G.tone, lk));
  assert.ok(Math.abs(shapeFrom(SHAPES.skin, 'dec', tau, sk) - 600) < 1e-9, 'and a drag there writes dec');
  assert.equal(G.noise, null); assert.deepEqual(G.handles.map(k => k.id), ['ps', 'pk', 'lk']);
  assert.ok(Math.abs(shapeBendSt((G.base - by(G, 'ps').y) / G.H - G.baseF, G.baseF) - 0.25 * 24) < 1e-9);
  assert.ok(Math.abs(shapeFrom(SHAPES.skin, 'tension', 6, sk) - 0.5) < 1e-9);
  assert.equal(shapeFrom(SHAPES.skin, 'tension', -3, sk), 0);
  assert.ok(!G.ticks.some(k => /41\d/.test(k.label)), 'no second figure for the decay when the slider says another');
  assert.ok(shapePts({ ...sk, muffle: 0 }, 700, 176, { eng: 'skin' }).ticks.some(k => k.label === '600 ms'));
});
test('FM Drum and Skin extremes: no NaN, everything inside the box', () => {
  for (const eng of ['fmdrum', 'skin']) for (const [w, h] of [[640, 100], [120, 60]])
    for (const dec of [1, 4000]) for (const bt of [2, 1000]) for (const amt of [0, 1]) for (const pitch of [30, 2000]){
      const G = shapePts({ pitch, bend: 48 * amt, bendT: bt, tenT: Math.min(600, bt), tension: amt, dec, curve: amt, noise: amt, ndec: 2000, muffle: amt }, w, h, { eng, pad: 20 });
      for (const [x, y] of all(G)) assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= 0 && x <= w && y >= 0 && y <= h, `${eng} ${x},${y} ${[dec, bt, amt, pitch]}`);
    }
});
test('the dot\'s way: on the drawn line, in time, forwards and reversed; off the picture: none', () => {
  const G = shapePts(base, 700, 176), T = G.T / 1000;
  const lineY = x => { const L = G.loud; let i = 1; while (i < L.length - 1 && L[i][0] < x) i++; const [ax, ay] = L[i - 1], [bx, b] = L[i]; return ay + (b - ay) * (x - ax) / (bx - ax); };
  for (const [a, b] of [[0, 9], [9, 0], [0.2, 0.9]]){
    const P = shapeDotPath(G, a, b);
    assert.ok(Math.abs(P.s0 - Math.min(a, T)) < 1e-9 && Math.abs(P.s1 - Math.min(b, T)) < 1e-9);
    assert.equal(P.pts[0].at, 0); assert.equal(P.pts[P.pts.length - 1].at, 1);
    for (let i = 0; i < P.pts.length; i++){ const q = P.pts[i];
      assert.ok(Math.abs(q.y - lineY(q.x)) < 1e-6, 'on the line'); assert.ok(!i || q.at >= P.pts[i - 1].at);
      const s = P.s0 + (P.s1 - P.s0) * q.at; assert.ok(Math.abs(q.x - (G.x0 + Math.sqrt(Math.max(0, s) / T) * (G.x1 - G.x0))) < 0.02, 'x is the time\'s place'); }
    for (const [x] of G.loud) if (x > Math.min(P.pts[0].x, P.pts[P.pts.length - 1].x) && x < Math.max(P.pts[0].x, P.pts[P.pts.length - 1].x)) assert.ok(P.pts.some(q => Math.abs(q.x - x) < 1e-6), 'no corner cut');
  }
  assert.equal(shapeDotPath(G, T + 1, T + 2), null); assert.equal(shapeDotPath(G, 0.3, 0.3), null);
  const hat = shapePts({ ...base, tLev: 0, nLev: 0.9 }, 700, 176); assert.equal(hat.loud, hat.noise, 'a silent tone: the noise line');
  assert.equal(G.loud, G.tone);
});

/* ---------- attack / decay / sustain / release engines (build 903) ---------- */
const ENV = ['acid', 'mach', 'table', 'breath', 'phase', 'swarm', 'drift', 'vector', 'bytebeat', 'chip', 'organ'];   // build 903's
// the engines' own render code, cut from the page
const cores = new Function('const stereoTrim = L => L; const songBpm = () => 120;' + html.slice(html.indexOf('class AcidCore {'), html.indexOf('const XENG = {'))
  + '; return {AcidCore, MachCore, renderLiveCore, TableCore, BreathCore, PhaseCore, SwarmCore, DriftCore, VectorCore, BytebeatCore, ChipCore, OrganCore};')();
const xui = eng => { const from = html.indexOf(`  ${eng}:{title:`, html.indexOf('const XUI = {')); return html.slice(from, html.indexOf('secs:[', from)); };
const rowRange = (eng, key) => { const m = xui(eng).match(new RegExp(`\\b${key}:\\{l:'[^']*'(?:, s:'[^']*')?, min:(-?[\\d.]+), max:([\\d.]+)`)); assert.ok(m, eng + ' ' + key); return [+m[1], +m[2]]; };
// the drawn loudness at time t (ms), read off the line
const drawn = (G, t) => { const [Th, Tr] = G.T, x = t <= Th ? G.x0 + Math.sqrt(t / Th) * (G.off - G.x0) : G.off + Math.sqrt(Math.min(1, (t - Th) / Tr)) * (G.x1 - G.off), L = G.tone;
  let i = 1; while (i < L.length - 1 && L[i][0] < x) i++; const a = L[i - 1], b = L[i]; return (G.base - (b[0] > a[0] ? a[1] + (b[1] - a[1]) * Math.max(0, Math.min(1, (x - a[0]) / (b[0] - a[0]))) : b[1])) / G.amp; };

test('the engines drawn, and the ones left out', () => {
  assert.deepEqual(Object.keys(SHAPES), ['tone', 'fmdrum', 'skin', ...ENV, 'modal', 'piano', 'ep', 'strings', 'scanned', 'resynth', 'wind', 'partials', 'blip', 'bass', 'vox', ...PUMP.flatMap(k => [k, k + 'l']), 'layers', ...LX, ...D907.flatMap(k => [k, k + 'l'])]);
  for (const e of ['sf', 'wavesl']) assert.ok(!SHAPES[e], e);
});
test('the formulas they draw are the renders\' own', () => {
  for (const line of [
    // acid, machine
    'if (this.stage === 1){ e1 = e0 + dt * 1000 / 2; if (e1 >= 1){ e1 = 1; this.stage = 2; } }', 'else if (this.stage === 2) e1 = p.sus + (e0 - p.sus) * Math.exp(-dt * 1000 * 4.6 / Math.max(1, p.ampDec));',
    'this.fe *= Math.exp(-dt * 1000 * 4.6 / Math.max(10, fd));', 'p.cut * Math.pow(2, p.envAmt * 5 * this.fe',
    'e1 = e0 + dt * 1000 / Math.max(0.5, p.atk);', 'e1 = p.sus + (e0 - p.sus) * Math.exp(-dt * 1000 * 4.6 / Math.max(1, p.dec));', 'e1 = e0 * Math.exp(-dt * 1000 * 4.6 / Math.max(1, p.rel));',
    'this.fe *= Math.exp(-dt * 1000 * 4.6 / Math.max(5, p.fdec));', 'p.lp * Math.pow(2, p.fenv * 6 * this.fe',
    // table, breath, phase, vector
    'if (tt < h){ if (st === 0){ env += (1 / (atk * sr)); if (env >= 1){ env = 1; st = 1; } } else env += (p.sus - env) * (1 / (dec * sr)) * 2.2; }', 'else env -= env * (1 / (rel * sr)) * 3;',
    'fe = Math.exp(-t / Math.max(0.005, p.fdec / 1000));', 'fe = Math.exp(-t / Math.max(0.003, p.fdec / 1000));', 'p.lp * Math.pow(2, p.fenv * 4 * fe)',
    'denv += (p.dsus - denv) * 2.2 / (dd * sr); }', 'else { env -= env * 3 / (rel * sr); denv -= denv * 3 / (dr * sr); }', 'const d = Math.max(0, Math.min(1, p.dcw * denv * kf));', 'kf = Math.pow(261.6 / f0, p.key * 0.7);',
    'let fm = p.fenv * 5 * Math.exp(-t0 / fdec);',
    // swarm, drift
    'out[i] = v2 * (t < atk ? t / atk : t < h ? sus + (1 - sus) * Math.exp(-6.9 * (t - atk) / dec) : ah * Math.exp(-6.9 * (t - h) / rel));',
    'const fe = Math.exp(-6.9 * t0 / Math.max(0.005, p.fdec / 1000))', 'const env = t => t < atk ? t / atk : t < h ? sus + (1 - sus) * Math.exp(-6.9 * (t - atk) / dec) : ah * Math.exp(-6.9 * (t - h) / rel);',
    'const fv = t => t < fat ? t / fat : fsu + (1 - fsu) * Math.exp(-6.9 * (t - fat) / fdc), fh = fv(h);', 'const fenv = t => t < h ? fv(t) : fh * Math.exp(-6.9 * (t - h) / rel);',
    // bytebeat, chip, organ
    'env = tt < h ? (tt < atk ? tt / atk : sus + (1 - sus) * Math.exp(-6.9 * (tt - atk) / dec)) : gLv * Math.exp(-6.9 * (tt - h) / rel);',
    'if (fr < holdF){ vol = atkF > 0 && fr < atkF ? fr / atkF : fr - atkF < decF ? 1 - (1 - sus) * (fr - atkF) / decF : sus; }', 'else vol = relF ? Math.max(0, sus * (1 - (fr - holdF) / relF)) : 0;',
    't = i0 / sr, env = (t < atk ? t / atk : 1) * (t < h ? 1 : Math.exp(-(t - h) / rel));', 'const pl = p.pluck > 0 ? 1 - p.pluck * (1 - Math.exp(-t / Math.max(0.01, p.pluckDec / 1000))) : 1;'
  ]) assert.ok(html.includes(line), 'gone from the render: ' + line);
  // the pad render's note length, which the live dot stops at
  for (const e of ENV){ const [fb, most] = SHAPES[e].hold, fn = e === 'acid' ? 'renderLiveCore\\(AcidCore' : e === 'mach' ? 'renderLiveCore\\(MachCore' : e[0].toUpperCase() + e.slice(1) + 'Core\\.render';
    assert.match(html, new RegExp(`if \\(k === '${e}'\\) return ${fn}.*hold \\|\\| Math\\.min\\(V\\.len \\|\\| ${fb}, ${most}\\)`), e); }
});
test('the other rows a definition names are the engine\'s, and the cutoff range is its slider\'s', () => {
  for (const e of ENV){ const M = SHAPES[e].mod; if (!M) continue;
    if (M.rel) rowRange(e, M.rel);
    if (M.rest) assert.deepEqual([M.rest[1], M.rest[2]], rowRange(e, M.rest[0]), e); }
});
test('the drawn loudness is the render\'s: attack, decay, sustain and release, filter wide open', { timeout: 120000 }, () => {
  const sr = 48000, slow = { atk: 100, dec: 400, sus: 0.4, rel: 300 }, C = cores;
  const R = { acid: [C.AcidCore, { ampDec: 900, sus: 0.4, rel: 300, cut: 6000, envAmt: 0, res: 0 }, (p, h) => C.renderLiveCore(C.AcidCore, p, sr, h)],
    mach: [C.MachCore, { ...slow, lp: 16000, fenv: 0, res: 0, det: 0 }, (p, h) => C.renderLiveCore(C.MachCore, p, sr, h)],
    table: [C.TableCore, { ...slow, cut: 20000, fenv: 0, res: 0, key: 0 }, (p, h) => C.TableCore.render(p, sr, h)],
    phase: [C.PhaseCore, { ...slow, det: 0, dcw: 0 }, (p, h) => C.PhaseCore.render(p, sr, h)] };
  for (const [e, [Core, extra, render]] of Object.entries(R)){
    const p = { ...Core.defaults(), ...extra }, G = shapePts(p, 640, 176, { eng: e }), [Th, Tr] = G.T, d = render(p, Th / 1000), pts = [];
    for (let t = 0.01; t < Math.min((Th + Tr) / 1000, d.length / sr - 0.01); t += 0.01){
      let s = 0, c = 0; const a = Math.round((t - 0.01) * sr), b = Math.round((t + 0.01) * sr);
      for (let i = a; i < b; i++){ s += d[i] * d[i]; c += drawn(G, i / sr * 1000) ** 2; }
      pts.push([t, Math.sqrt(s / (b - a)), Math.sqrt(c / (b - a))]); }
    const k = pts.reduce((a, q) => a + q[1] * q[2], 0) / pts.reduce((a, q) => a + q[1] * q[1], 0);
    for (const [t, got, want] of pts) assert.ok(Math.abs(got * k - want) < 0.1, `${e} at ${t.toFixed(2)} s: sound ${(got * k).toFixed(2)}, drawn ${want.toFixed(2)}`);
  }
});
test('chip is in frames and straight lines, Sustain in 15ths; organ\'s Pluck is the drop', () => {
  const G = shapePts({ atk: 6, dec: 24, sus: 0.4, rel: 18 }, 700, 176, { eng: 'chip' });
  assert.deepEqual(shapeTimes(SHAPES.chip, { atk: 6, dec: 24, rel: 18 }), { a: 100, d: 400, r: 300, ma: 0, md: 0, mr: 0 });
  const lk = by(G, 'lk'); assert.ok(Math.abs(lev(G, lk) - 6 / 15) < 1e-9); assert.ok(Math.abs(shapeFrom(SHAPES.chip, 'dec', 400, {}) - 24) < 1e-9);
  assert.equal(shapeTimes(SHAPES.chip, { atk: 0, dec: 0, rel: 0 }).d, 0, '0 frames is at once');
  const O = shapePts({ atk: 3, pluck: 0.5, pluckDec: 400, rel: 40 }, 700, 176, { eng: 'organ' }), k = by(O, 'lk');
  assert.ok(Math.abs(lev(O, k) - (0.5 + 0.5 / Math.E)) < 1e-9);
  assert.ok(Math.abs(k.vOf(k.yOf(0.8)) - 0.8) < 1e-9, 'and a drag there writes Pluck');
});
test('envelopes: handles on their curves, up-and-down drags invert, note off parts the two sides', () => {
  for (const e of ENV){
    const S = SHAPES[e], p = { ...S.d, sus: 0.5, fsus: 0.5, dsus: 0.5, pluck: 0.5, atk: e === 'chip' ? 6 : 200 }, G = shapePts(p, 700, 176, { eng: e, pad: 20 });
    assert.ok(G.handles.length >= 3 && G.handles.length <= 6, e + ' handles');
    assert.deepEqual(G.handles.map(k => k.id), Object.keys(S.handles));
    assert.equal(!!G.pitch, !!S.mod, e + ': a second line only where there is a second envelope');
    assert.ok(by(G, 'lk').tx < G.off && by(G, 'rl').tx > G.off, e);
    for (const k of G.handles){
      const d = S.handles[k.id];
      if (k.x === k.tx) assert.ok([G.tone, G.pitch || []].some(line => line.some((q, i) => { if (!i) return false; const a = line[i - 1]; if (k.x < a[0] - 1e-6 || k.x > q[0] + 1e-6) return false;
        const y = q[0] > a[0] ? a[1] + (q[1] - a[1]) * (k.x - a[0]) / (q[0] - a[0]) : k.y; return Math.abs(y - k.y) < 4; })), e + ' ' + k.id + ' is on a line');
      if (d.y){ const v = isFinite(+p[d.y]) ? +p[d.y] : S.d[d.y]; assert.ok(Math.abs(k.vOf(k.yOf(v)) - v) < 1e-6 * Math.max(1, Math.abs(v)), `${e} ${k.id}: ${d.y} ${v} -> ${k.vOf(k.yOf(v))}`); }
    }
    for (let i = 0; i < G.handles.length; i++) for (let j = 0; j < i; j++){ const a = G.handles[i], b = G.handles[j]; assert.ok(Math.abs(a.x - b.x) >= 16 || Math.abs(a.y - b.y) >= 16, `${e}: ${a.id} on ${b.id}`); }
  }
});
test('envelope extremes: no NaN, everything inside the box, at every slider\'s ends', () => {
  for (const e of ENV){
    const S = SHAPES[e], keys = [...new Set([...S.say, ...Object.values(S.handles).flatMap(d => [d.x, d.y]).filter(Boolean)])];
    for (let n = 0; n < 60; n++){
      const p = {}; keys.forEach((k, i) => { const [lo, hi] = rowRange(e, k); p[k] = n === 0 ? lo : n === 1 ? hi : (n * 7 + i * 3) % 5 < 2 ? lo : (n + i) % 3 ? hi : (lo + hi) / 2; });
      for (const [w, h] of [[640, 100], [120, 60]]){
        const G = shapePts(p, w, h, { eng: e, pad: 20 });
        for (const [x, y] of [...G.tone, ...(G.pitch || []), ...G.handles.map(k => [k.x, k.y]), ...G.ticks.map(k => [k.x, G.base])])
          assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= -1e-6 && x <= w + 1e-6 && y >= -1e-6 && y <= h + 1e-6, `${e} ${x},${y} ${JSON.stringify(p)}`);
        for (const k of G.handles) if (k.vOf){ const v = k.vOf(k.yOf(rowRange(e, S.handles[k.id].y)[0]) - 5); assert.ok(Number.isFinite(v), e + ' ' + k.id); }
      }
    }
    for (const [x, y] of shapePts({ atk: 'x', dec: NaN }, 300, 90, { eng: e }).tone) assert.ok(Number.isFinite(x) && Number.isFinite(y));
  }
});
test('every up-and-down drag reaches both ends of its row and takes at least 100 px for them, also at amount 0 and with the DCW key follow above 1', () => {
  for (const e of ENV){
    const S = SHAPES[e];
    for (const extra of [{}, ...(S.mod ? [{ [S.handles.ms.y]: 0 }] : []), ...(S.mod && S.mod.scale ? [{ oct: 0, key: 1 }] : [])])
      for (const [w, h] of [[640, 176], [520, 100]]){
        const G = shapePts({ ...S.d, ...extra }, w, h, { eng: e, pad: 20 });
        for (const k of G.handles){ const key = S.handles[k.id].y; if (!key) continue; const [lo, hi] = rowRange(e, key), at = `${e} ${k.id} ${key} ${h} ${JSON.stringify(extra)}`;
          assert.ok(Math.abs(k.yOf(hi) - k.yOf(lo)) >= 100 - 1e-9, at + ': ' + Math.abs(k.yOf(hi) - k.yOf(lo)));
          for (const v of [lo, hi]) assert.ok(Math.abs(k.vOf(k.yOf(v)) - v) < 1e-6 * Math.max(1, Math.abs(v)), `${at}: ${v} -> ${k.vOf(k.yOf(v))}`); }
      }
  }
});
test('DCW with key follow above 1 is drawn as the render holds it: after the envelope', () => {
  const p = { ...SHAPES.phase.d, oct: 0, key: 1, dcw: 0.7 }, G = shapePts(p, 700, 176, { eng: 'phase' }), kf = Math.pow(261.6 / 65.406, 0.7);
  const off = G.pitch.find(q => Math.abs(q[0] - G.off) < 1e-6), level = p.dsus + (1 - p.dsus) * Math.exp(-2.2 * (G.T[0] - p.datk) / p.ddec);
  assert.ok(Math.abs((G.base - off[1]) / G.H - 0.95 * Math.min(1, p.dcw * level * kf)) < 1e-9);
});
test('envelope dot: along the held part only', () => {
  const G = shapePts({ ...SHAPES.table.d }, 700, 176, { eng: 'table' }), P = shapeDotPath(G, 0, 99);
  assert.ok(Math.abs(P.s1 - G.T[0] / 1000) < 1e-9 && Math.abs(P.pts[P.pts.length - 1].x - G.off) < 1e-6, 'ends at note off');
});

/* ---------- build 904: ringing engines, envelope-only engines, Bass / Blip / Voice ---------- */
const NEW = ['modal', 'piano', 'ep', 'strings', 'scanned', 'resynth', 'wind', 'partials', 'blip', 'bass', 'vox'];
const CLS = { modal: 'ModalCore', piano: 'PianoCore', ep: 'TineEPCore', strings: 'StringsCore', scanned: 'ScannedCore', resynth: 'ResynthCore', wind: 'WindCore', partials: 'PartialsCore', blip: 'BlipVoice', bass: 'BassCore', vox: 'VoxCore' };
const defs = e => K[CLS[e]].defaults();
const rows904 = e => { const own = { blip: 'BLU', bass: 'BU', vox: 'VU' }[e], from = own ? html.indexOf(`const ${own} = {`) : html.indexOf(`  ${e}:{title:`, html.indexOf('const XUI = {')); return html.slice(from, html.indexOf(own ? '\n};' : 'secs:[', from)); };
const range904 = (e, key) => { if (isPump(e)) { const r = PS.ui[e].rows[key]; return [r.min, r.max]; } const m = rows904(e).match(new RegExp(`\\b${key}:\\{l:(?:'[^']*'|"[^"]*")(?:, s:'[^']*')?, min:(-?[\\d.]+), max:([\\d.]+)`)); assert.ok(m, e + ' ' + key); return [+m[1], +m[2]]; };
const words = { scanned: 'envelope', resynth: 'envelope', wind: 'envelope', partials: 'envelope', vox: 'envelope' };

test('904: the formulas are the renders\' own', () => {
  for (const line of [
    // modal
    'const tau = baseT / (1 + (r - 1) * p.dtilt * M[1] * 0.6);', "const h = sus ? Math.max(0.08, hold || 1) : 0, baseT = Math.max(0.005, p.dec) * M[0];",
    // piano
    'const e = q.a * (0.68 * Math.exp(-t / q.tau) + 0.32 * Math.exp(-t / (q.tau * 4.5))) * damp;', 'const tau = T0 / (1 + (n - 1) * (0.12 + (1 - p.bright) * 0.18)), ids = [];', 'const T0 = Math.max(0.15, 7 * p.dec * reg)',
    // tine
    'const tau = Math.max(0.2, 4.5 * p.dec * reg), rel = Math.max(0.002, p.rel / 1000);', 'let y = (1 / ((d - k * x) * (d - k * x)) - 1) / (2 * k);',
    // strings
    'const G = Math.exp(-D / (T * sr)), dc = 0.08 + (1 - p.damp) * (1 - p.damp) * 0.9;', 'let x = s.lp * s.G * (t < h ? 1 : Math.pow(rl, 0.08))', 'out[i] = (y * (1 - wet * 0.6) + b * wet * 3) * (t < h ? 1 : rl);',
    // scanned, resynth
    'if (t < h){ if (st === 0){ env += 1 / (atk * sr); if (env >= 1){ env = 1; st = 1; } } else env += (sus - env) * 2.2 / (dec * sr); }',
    // wind, partials
    't = i0 / sr, env = quiet ? Math.min(1, t / 0.02) : t < h ? Math.min(1, t / atk) : Math.exp(-(t - h) / rel);',
    "const t = i0 / sr, env = (t < h ? Math.min(1, t / atk) * (p.sus + (1 - p.sus) * Math.exp(-t / T)) : eh * Math.exp(-(t - h) / rel));",
    // blip, bass, voice
    'ad = Math.exp(-inv * 1000 * 6.9 / Math.max(this.decMin, p.decay));', 'const kk = p.kick * 5 * this.ke',
    'else if (this.stage === 2 || this.stage === 3){ e1 = p.sus + (e0 - p.sus) * Math.exp(-dt * 1000 * 4.6 / Math.max(1, p.dec));', 'p.cut * Math.pow(2, p.fenv * this.fe + p.wCut * u)',
    'const er = this.envT > this.env ? 1 - Math.exp(-dt * 1000 / Math.max(0.5, p.atk)) : 1 - Math.exp(-dt * 1000 * 4.6 / Math.max(1, p.rel));'
  ]) assert.ok(html.includes(line), 'gone from the render: ' + line);
});

test('904: legend words, handles on their curves, six at most, up-and-down drags invert, mod rest ranges are the sliders\'', () => {
  for (const e of NEW){
    const p = { ...defs(e), ...(e === 'bass' ? { sus: 0.5 } : e === 'blip' ? { atk: 0.5 } : {}) }, S = shapeDef(e, p), G = shapePts(p, 700, 176, { eng: e, pad: 20 });
    assert.equal(S.word, words[e], e);
    assert.ok(G.handles.length >= 1 && G.handles.length <= 6, e); assert.deepEqual(G.handles.map(k => k.id), Object.keys(S.handles), e);
    for (const k of G.handles){
      const d = S.handles[k.id];
      assert.ok([G.tone, G.pitch || []].some(L => L.some((q, i) => { if (!i) return false; const a = L[i - 1]; if (k.x < a[0] - 0.5 || k.x > q[0] + 0.5) return false;
        const y = q[0] > a[0] ? a[1] + (q[1] - a[1]) * Math.max(0, Math.min(1, (k.x - a[0]) / (q[0] - a[0]))) : k.y; return Math.abs(y - k.y) < 4 || (k.y >= Math.min(a[1], q[1]) - 4 && k.y <= Math.max(a[1], q[1]) + 4 && q[0] - a[0] < 2); })), e + ' ' + k.id + ' is on a line');
      if (d.y && k.vOf){ const v = +p[d.y]; assert.ok(Math.abs(k.vOf(k.yOf(v)) - v) < 1e-6 * Math.max(1, Math.abs(v)), `${e} ${k.id} ${d.y}`); }
    }
    for (let i = 0; i < G.handles.length; i++) for (let j = 0; j < i; j++){ const a = G.handles[i], b = G.handles[j]; assert.ok(Math.abs(a.x - b.x) >= 16 || Math.abs(a.y - b.y) >= 16, `${e}: ${a.id} on ${b.id}`); }
    if (S.mod && S.mod.rest) assert.deepEqual([S.mod.rest[1], S.mod.rest[2]], range904(e, S.mod.rest[0]), e);
  }
});

test('904: every handle sits at the time its slider means, and a drag there writes it back', () => {
  const at = (e, id, p, ms) => { const G = shapePts(p, 700, 176, { eng: e }), k = by(G, id), [Th] = G.off ? G.T : [G.T], end = G.off || G.x1;
    assert.ok(Math.abs(k.x - (G.x0 + Math.sqrt(ms / Th) * (end - G.x0))) < 1e-6, `${e} ${id}: ${k.x}`);
    const key = shapeDef(e, p).handles[id].x; assert.ok(Math.abs(shapeFrom(shapeDef(e, p), key, ms, p) - p[key]) < 1e-9, e + ' back'); };
  at('modal', 'lk', { ...defs('modal'), mat: 2, dec: 1.5 }, 1500 * 3);   // Vibes ring 3× the Decay
  at('modal', 'lk', { ...defs('modal'), exc: 2, dec: 1 }, 1000);
  at('piano', 'lk', { ...defs('piano'), oct: 2, dec: 1 }, 7000 * Math.pow(261.6 / (65.406 * 4), 0.55));
  at('ep', 'lk', { ...defs('ep'), oct: 2, dec: 1 }, 4500 * Math.pow(261.6 / (65.406 * 4), 0.5));
  at('strings', 'lk', { ...defs('strings'), decay: 2 }, 2000);
  at('partials', 'lk', { ...defs('partials'), decay: 2, sus: 0.5 }, 2000);
  const B = shapePts({ ...defs('blip'), decay: 690 }, 700, 176, { eng: 'blip' }); assert.ok(Math.abs(by(B, 'lk').x - (B.x0 + Math.sqrt(100.5 / B.T) * (B.x1 - B.x0))) < 1e-6);
});

test('904: ringing pictures: no release handle with the pedal down, Bow and Breath get a note off, Partials falls from where it was', () => {
  const P = shapePts({ ...defs('piano'), pedal: 1 }, 700, 176, { eng: 'piano' }); assert.deepEqual(P.handles.map(k => k.id), ['lk']);
  assert.equal(shapePts(defs('modal'), 700, 176, { eng: 'modal' }).off, undefined);
  for (const exc of [2, 4]) assert.ok(shapePts({ ...defs('modal'), exc }, 700, 176, { eng: 'modal' }).off > 0);
  const G = shapePts({ ...defs('partials'), sus: 0.2 }, 700, 176, { eng: 'partials' }), at = G.tone.filter(q => Math.abs(q[0] - G.off) < 1e-9), after = G.tone.filter(q => q[0] >= G.off - 1e-9);
  assert.ok(at.length && after.every(q => q[1] >= at[0][1] - 1e-9), 'no jump up at note off');
});

test('904: Blip\'s range holds the attack and every Grain repeat', () => {
  const p = { ...defs('blip'), decay: 70, grain: 6, grainT: 120 }, G = shapePts(p, 700, 176, { eng: 'blip' });
  assert.ok(G.T >= 6 * 120 + 70 / 6.9 * 10 / 3, 'T ' + G.T);
  for (let i = 1; i <= 6; i++){ const x = G.x0 + Math.sqrt((i * 120 + 0.5) / G.T) * (G.x1 - G.x0), q = G.tone.find(a => Math.abs(a[0] - x) < 1e-6);
    assert.ok(q && Math.abs((G.base - q[1]) / G.amp - Math.pow(0.72, i)) < 1e-9, 'repeat ' + i + ' shows'); }
});
test('904: Blip\'s Decay square sits after the attack, on the fall, and a drag there writes Decay', () => {
  const p = { ...defs('blip'), atk: 100, decay: 69 }, G = shapePts(p, 700, 176, { eng: 'blip' }), k = by(G, 'lk'), X = t => G.x0 + Math.sqrt(t / G.T) * (G.x1 - G.x0);
  assert.ok(G.T >= 100 + 10 * 10 / 3 - 1e-9);
  assert.ok(Math.abs(k.x - X(110)) < 1e-6 && k.x > X(100), 'past the top');
  assert.ok(Math.abs((G.base - k.y) / G.amp - 1 / Math.E) < 1e-9, 'at 37%');
  const u = (k.x - k.seg.x0) / k.seg.w; assert.ok(Math.abs(shapeFrom(SHAPES.blip, 'decay', k.seg.T * u * u - k.seg.ofs, p) - 69) < 1e-6);
});
test('the second envelope\'s amount takes 100 to 220 px for the whole of its own row (Bass: -6 to 6)', () => {
  for (const [e, S] of Object.entries(SHAPES)){
    if (!S.mod || !S.handles.ms) continue;
    const key = S.handles.ms.y, [lo, hi] = range904(e, key);
    for (const [w, h] of [[640, 176], [520, 100]]){
      const k = by(shapePts({ ...S.d }, w, h, { eng: e, pad: 20, rows: { [key]: { min: lo, max: hi } } }), 'ms'), px = Math.abs(k.yOf(hi) - k.yOf(lo));
      assert.ok(px >= 100 - 1e-9 && px <= 220, `${e} ${key} ${h}: ${px}`);
      for (const v of [lo, hi]) assert.ok(Math.abs(k.vOf(k.yOf(v)) - v) < 1e-9, e);
    }
  }
});
test('904: extremes: no NaN, everything inside the box', { timeout: 120000 }, () => {
  for (const e of NEW){
    const S = SHAPES[e], keys = [...new Set([...S.say, ...Object.values(S.handles).flatMap(d => [d.x, d.y]).filter(Boolean)])].filter(k => k !== 'exc');
    for (let n = 0; n < 30; n++){
      const p = defs(e); keys.forEach((k, i) => { const [lo, hi] = range904(e, k); p[k] = n === 0 ? lo : n === 1 ? hi : (n * 7 + i * 3) % 5 < 2 ? lo : (n + i) % 3 ? hi : (lo + hi) / 2; });
      p.exc = n % 5;
      for (const [w, h] of [[640, 100], [120, 60]]){
        const G = shapePts(p, w, h, { eng: e, pad: 20 });
        for (const [x, y] of [...G.tone, ...(G.pitch || []), ...G.handles.map(k => [k.x, k.y]), ...G.ticks.map(k => [k.x, G.base])])
          assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= -1e-6 && x <= w + 1e-6 && y >= -1e-6 && y <= h + 1e-6, `${e} ${x},${y} ${n}`);
      }
    }
    for (const [x, y] of shapePts({ dec: 'x', atk: NaN, oct: 2 }, 300, 90, { eng: e }).tone) assert.ok(Number.isFinite(x) && Number.isFinite(y), e);
  }
});

// The drawn line against the render: RMS in 40 ms windows, one best-fit scale. `worst` is the most one window may differ (share of full), `mean` the average.
test('904: the drawn loudness against a real render', { timeout: 300000 }, () => {
  const sr = 48000, line = (G, t) => { const [Th, Tr] = G.off ? G.T : [G.T, 0], L = G.tone, x = !G.off || t <= Th ? G.x0 + Math.sqrt(Math.min(1, t / Th)) * ((G.off || G.x1) - G.x0) : G.off + Math.sqrt(Math.min(1, (t - Th) / Tr)) * (G.x1 - G.off);
    let i = 1; while (i < L.length - 1 && L[i][0] < x) i++; const a = L[i - 1], b = L[i]; return (G.base - (b[0] > a[0] ? a[1] + (b[1] - a[1]) * Math.max(0, Math.min(1, (x - a[0]) / (b[0] - a[0]))) : b[1])) / G.amp; };
  // [engine, values, worst, mean]
  for (const [e, x, worst, mean] of [['modal', {}, 0.03, 0.01], ['modal', { mat: 4, dec: 3 }, 0.06, 0.02], ['modal', { exc: 3, mat: 8 }, 0.12, 0.03],
    ['piano', { thump: 0, det: 0 }, 0.1, 0.03], ['piano', { det: 0 }, 0.3, 0.03], ['ep', {}, 0.05, 0.01], ['ep', { rel: 900 }, 0.05, 0.01], ['strings', {}, 0.45, 0.03], ['strings', { decay: 6, damp: 0 }, 0.4, 0.02]]){
    const p = { ...defs(e), ...x }, G = shapePts(p, 640, 176, { eng: e }), th = G.off ? G.T[0] : G.T, d = K[CLS[e]].render(p, sr, th / 1000), pts = [];
    for (let t = 0.02; t < Math.min((G.off ? G.T[0] + G.T[1] : G.T) / 1000, d.length / sr - 0.02, 12); t += 0.02){
      let s = 0, c = 0; const a = Math.round((t - 0.02) * sr), b = Math.round((t + 0.02) * sr);
      for (let i = a; i < b; i++){ s += d[i] * d[i]; c += line(G, i / sr * 1000) ** 2; }
      pts.push([t, Math.sqrt(s / (b - a)), Math.sqrt(c / (b - a))]); }
    const k = pts.reduce((a, q) => a + q[1] * q[2], 0) / pts.reduce((a, q) => a + q[1] * q[1], 0);
    let sum = 0; for (const [t, got, want] of pts){ const err = Math.abs(got * k - want); sum += err; assert.ok(err < worst, `${e} ${JSON.stringify(x)} at ${t.toFixed(2)} s: sound ${(got * k).toFixed(2)}, drawn ${want.toFixed(2)}`); }
    assert.ok(sum / pts.length < mean, `${e} ${JSON.stringify(x)} mean ${sum / pts.length}`);
  }
});

/* ---------- the …pump synths (build 905): their curves were measured from the wasm (tools/pump-shape-measure.mjs) ---------- */
const PS = (() => { const vm = require('vm'), c = { console: { warn() {}, log() {} }, Math, Float32Array, Uint8Array, WebAssembly, Object, Array, Set, Map, JSON, String, Number, isFinite };
  c.globalThis = c; c.self = c; vm.createContext(c);
  for (const f of ['pump-synth-meta.js', 'pump-synth-engine.js']) vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'pump/synth', f), 'utf8'), c);
  c.PsynCore.attachModule(new WebAssembly.Module(fs.readFileSync(path.join(__dirname, '..', 'pump/synth/pump-synth.wasm'))));
  return { core: c.PsynCore, ui: c.PsynCore.xui(), x: c.PsynCore.xeng() }; })();
const psDefs = e => Object.assign(PS.x[e].d(), { tune: 0, level: 0, drive: 0 });
const psKeys = S => [...new Set([...S.say, ...Object.values(S.handles).flatMap(d => [d.x, d.y]).filter(Boolean)])];

test('905: the pump definitions name the synths\' own rows; a live twin shares its engine\'s; cutoff ranges are the sliders\'', () => {
  for (const e of PUMP){
    assert.equal(SHAPES[e], SHAPES[e + 'l'], e);
    for (const k of [e, e + 'l']){
      const S = shapeDef(k, psDefs(k)), rows = PS.ui[k].rows, shown = PS.ui[k].secs.flatMap(q => q[1]);
      for (const key of psKeys(S)) assert.ok(rows[key] && shown.includes(key), k + ' has no row ' + key);
      assert.ok(Object.keys(S.handles).length <= 6, k);
      if (S.mod) assert.deepEqual([S.mod.rest[1], S.mod.rest[2]], [rows[S.mod.rest[0]].min, rows[S.mod.rest[0]].max], k);
    }
  }
  // the ones left out: the note in HANDOVER, build 905, says why
  for (const e of PS.core.rendered) assert.equal(!!SHAPES[e], PUMP.includes(e) || D907.includes(e), e);
  const g = shapeDef('pgloss', { ...psDefs('pgloss'), filter_type: 3 }); assert.ok(!g.mod && !g.handles.ms, 'GLOSS with its filter Off: no second line');
  assert.ok(SHAPES.pcoil.off({ bowed: 1 }) && !SHAPES.pcoil.off(psDefs('pcoil')));
  assert.ok(SHAPES.pmodal.off({ exciter: 2 }) && SHAPES.pmodal.off({ exciter: 3 }) && !SHAPES.pmodal.off({ exciter: 1 }));
});

test('905: pump pictures: handles on their curves, percent rows drag as percent, both ends in reach, extremes stay in the box', () => {
  for (const e of PUMP){
    const S = shapeDef(e, psDefs(e)), rows = PS.ui[e].rows, p = { ...psDefs(e), ...(S.mod ? { [S.handles.ms.y]: e === 'pwob' ? 3 : 50, ...(S.handles.mr ? { [S.handles.mk.y]: 40 } : {}) } : {}), ...(S.handles.lk.y ? { [S.handles.lk.y]: 40, [S.handles.at.x]: 200 } : {}) };
    const G = shapePts(p, 700, 176, { eng: e, pad: 20 });
    assert.deepEqual(G.handles.map(k => k.id), Object.keys(S.handles), e);
    assert.equal(!!G.pitch, !!S.mod, e);
    if (S.handles.lk.y) assert.ok(Math.abs(lev(G, by(G, 'lk')) - (0.4 + 0.6 * Math.exp(-9.21))) < 1e-6, e + ': the sustain square at Sustain');
    for (const k of G.handles){
      const d = S.handles[k.id];
      assert.ok([G.tone, G.pitch || []].some(L => L.some((q, i) => { if (!i) return false; const a = L[i - 1]; if (k.tx < a[0] - 0.5 || k.tx > q[0] + 0.5) return false;
        const y = q[0] > a[0] ? a[1] + (q[1] - a[1]) * Math.max(0, Math.min(1, (k.tx - a[0]) / (q[0] - a[0]))) : k.y; return Math.abs(y - k.y) < 4; })), e + ' ' + k.id + ' is on a line');
      if (d.y && k.vOf){
        const v = p[d.y], { min, max } = rows[d.y];
        assert.ok(Math.abs(k.vOf(k.yOf(v)) - v) < 1e-6 * Math.max(1, Math.abs(v)), `${e} ${k.id} ${d.y}`);
        if (d.y !== 'cutoff'){ const travel = Math.abs(k.yOf(max) - k.yOf(min)); assert.ok(travel >= 90 && travel <= 400, `${e} ${k.id} ${d.y}: the whole row over ${travel} px`); }
      }
    }
    for (let n = 0; n < 30; n++){
      const q = psDefs(e); psKeys(S).forEach((k, i) => { const { min, max } = rows[k]; q[k] = n === 0 ? min : n === 1 ? max : (n * 7 + i * 3) % 5 < 2 ? min : (n + i) % 3 ? max : (min + max) / 2; });
      for (const [w, h] of [[640, 100], [120, 60]]){
        const H = shapePts(q, w, h, { eng: e, pad: 20 });
        for (const [x, y] of [...H.tone, ...(H.pitch || []), ...H.handles.map(k => [k.x, k.y]), ...H.ticks.map(k => [k.x, H.base])])
          assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= -1e-6 && x <= w + 1e-6 && y >= -1e-6 && y <= h + 1e-6, `${e} ${x},${y} ${n}`);
      }
    }
  }
});

// (MONO and POLY with no detune: at Init their oscillators beat about the line)
const MONO0 = { osc2_pitch: 0, osc3_pitch: 0, drift: 0 }, POLY0 = { b_fine: 0, slop: 0 };

// Each pump picture against a real render, in 50 ms windows. Full is the loudness with no attack and full sustain (the wave's own, averaged), so nothing is fitted
// to the line; COIL and MODAL have no sustain row, so theirs is fitted at the start. `worst`: one window; `mean`: the average. TRACT, FREEZE, COIL wander.
test('905: the drawn loudness against a real render of each pump synth', { timeout: 300000 }, () => {
  const sr = 48000, rms = (d, a, b) => { let s = 0; for (let i = a; i < b; i++) s += ((d[i] || 0) ** 2 + ((d.r || d)[i] || 0) ** 2) / 2; return Math.sqrt(s / (b - a)); };
  // [engine, values, worst, mean]
  for (const [e, x, worst, mean] of [['pmono', MONO0, 0.05, 0.02], ['ppoly', POLY0, 0.05, 0.02], ['porbit', {}, 0.05, 0.01], ['porbit', { attack: 150, sustain: 30, release: 700 }, 0.05, 0.01], ['pgloss', {}, 0.3, 0.02], ['ptract', {}, 0.3, 0.07], ['pfreeze', {}, 0.35, 0.09],
    ['pwob', {}, 0.1, 0.03], ['pvector', {}, 0.05, 0.01], ['pvector', { sustain: 25, decay: 300 }, 0.05, 0.01], ['pzip', {}, 0.08, 0.03], ['pcoil', {}, 0.25, 0.07], ['pmodal', {}, 0.02, 0.01], ['pmodal', { decay: 5, damp: 0.3 }, 0.03, 0.01]]){
    const p = { ...psDefs(e), ...x }, G = shapePts(p, 640, 176, { eng: e }), [Th] = G.T, hold = Th / 1000, render = q => PS.core.render(e, q, sr, hold, { len: hold }, 120), d = render(p);
    const line = t => drawn(G, t * 1000), win = t => { let c = 0; for (let i = 0; i < 40; i++) c += line(Math.max(0, t - 0.025 + 0.05 * (i + 0.5) / 40)) ** 2; return Math.sqrt(c / 40); };
    const loud = t => rms(d, Math.round((t - 0.025) * sr), Math.round((t + 0.025) * sr));
    let full;
    const H = SHAPES[e].handles;
    if (H.lk.y){ const flat = render({ ...p, [H.at.x]: 0.5, [H.lk.y]: 100 }); let s = 0, n = 0; for (let t = 0.1; t < hold - 0.05; t += 0.05, n++) s += rms(flat, Math.round((t - 0.025) * sr), Math.round((t + 0.025) * sr)); full = s / n; }
    else full = loud(0.03) / win(0.03);
    let sum = 0, n = 0;
    for (let t = 0.03; t < d.length / sr - 0.025; t += 0.05, n++){
      const err = Math.abs(loud(t) / full - win(t)); sum += err;
      assert.ok(err < worst, `${e} ${JSON.stringify(x)} at ${t.toFixed(2)} s: sound ${(loud(t) / full).toFixed(2)}, drawn ${win(t).toFixed(2)}`);
    }
    assert.ok(n > 8 && sum / n < mean, `${e} ${JSON.stringify(x)}: mean ${sum / n} over ${n}`);
  }
});

/* ---------- Layers: the selected layer's envelope (build 905) ---------- */
const lay = { n: 2, adsr: false, lines: false, atk: 40, hold: 60, dec: 300, sus: 0.5, rel: 150, gate: 500, burst: 0, spacing: 10, bpm: 120, lpb: 4, atkL: 1, holdL: 2, decL: 4, relL: 3 };
const layPic = x => shapePts({ ...lay, ...x }, 700, 176, { eng: 'layers', pad: 20 });
const xAt = (G, t) => G.x0 + Math.sqrt(t / G.T) * (G.x1 - G.x0);

/* ---------- build 907: a picker for the engines with an envelope per drum or operator; LXR ---------- */
const LXE = (() => { const vm = require('vm'), c = { console: { warn() {}, log() {} }, Math, Float32Array, Uint8Array, Int16Array, Int32Array, Uint16Array, DataView, WebAssembly, Object, Array, Set, Map, JSON, String, Number, isFinite };
  c.globalThis = c; c.self = c; vm.createContext(c); vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'lxr/lxr-engine.js'), 'utf8'), c);
  return { ui: c.LxrCore.xui(), x: c.LxrCore.xeng() }; })();
const hKeys = S => Object.values(S.handles).flatMap(d => [d.x, d.y]).filter(Boolean);

test('907: every part\'s rows are the engine\'s own sliders, six squares at most; a live twin shares its engine\'s; a kit\'s picker is its Drum row', () => {
  const check = (e, S, rows) => { assert.ok(Object.keys(S.handles).length <= 6, e); for (const k of [...hKeys(S), ...S.say]) assert.ok(rows[k], e + ' has no row ' + k); };
  for (const e of D907){
    assert.equal(SHAPES[e], SHAPES[e + 'l'], e);
    for (const k of [e, e + 'l']){
      const p = psDefs(k), L = SHAPES[k].parts(p), rows = PS.ui[k].rows;
      for (const engine of e === 'pphase' ? [0, 1, 2, 3, 4, 5] : [p.engine]){
        const names = SHAPES[k].parts({ ...p, engine }).names;
        names.forEach((n, i) => { const S = shapeDef(k, { ...p, engine, kd: i }, i); if (!S.none) check(`${k} ${n}`, S, rows); });
      }
      if (e === 'pphase') assert.ok(!L.row);
      else if (e !== 'plife' || L.row){ assert.equal(L.row, 'kd'); assert.equal(rows.kd.max + 1, L.names.length, k); assert.deepEqual(L.names, L.names.map((_, i) => rows.kd.f(i)), k); }
    }
  }
  for (const e of LX){ const rows = LXE.ui[e].rows; for (const open of [0, 1]) check(e, shapeDef(e, { ...LXE.x[e].d(), open }), rows); }
  assert.deepEqual([shapeDef('lxhat', { open: 0 }).handles.lk.x, shapeDef('lxhat', { open: 1 }).handles.lk.x], ['p60', 'p61']);
  assert.ok(SHAPES.lxsnare.off({ p68: 2 }) && SHAPES.lxcym.off({ p69: 1 }) && !SHAPES.lxsnare.off(LXE.x.lxsnare.d()));
});

test('907: a drum\'s square sits where 37 % is left; choices and drums that do not follow Decay have no line', () => {
  const G = shapePts({ ...psDefs('pstrike'), kd: 1, snare_decay: 690 }, 700, 176, { eng: 'pstrike' }), k = by(G, 'lk');
  assert.ok(Math.abs(k.x - (G.x0 + Math.sqrt(100 / G.T) * (G.x1 - G.x0))) < 1e-6 && Math.abs(lev(G, k) - 1 / Math.E) < 1e-6, 'the kit\'s Drum picks the part');
  for (const [eng, p] of [['pboing', { kd: 1 }], ['pkit', { kd: 3, chat_model: 2 }], ['pstrike', { kd: 7, cym_engine: 4 }], ['px0x', { kd: 2, cp_machine: 1 }]]){
    const q = { ...psDefs(eng), ...p }; assert.ok(shapeDef(eng, q).none, eng); assert.equal(shapePts(q, 700, 176, { eng }), null, eng);
  }
  // X0X's Decay is a percentage: the time and back, at every step, both ends
  const S = shapeDef('px0x', { kd: 0 });
  for (let v = 0; v <= 100; v += 5) assert.ok(Math.abs(shapeFrom(S, 'bd_decay', S.conv.bd_decay.to(v), {}) - v) < 1e-6, 'x0x ' + v);
});

test('907: pump Phase says what each operator is; Level, Sustain and the LXR Slope drag back to the value they came from', () => {
  const p = psDefs('pphase'), full = (q, i) => shapeDef('pphase', { ...p, ...q }, i).word, word = (q, i) => full(q, i).replace(' · height: Level', '');
  // an operator's height is its Level setting, and it says so (DCW's is its own amount)
  assert.match(full({}, 0), /height: Level/); assert.match(shapeDef('pphase', p, 3).tell, /Level setting/); assert.doesNotMatch(full({ engine: 5 }, 2), /Level/);
  assert.deepEqual([0, 1, 2, 3].map(i => word({}, i)), ['modulator: brightness', 'modulator: brightness', 'modulator: brightness', 'carrier: loudness']);
  assert.equal(word({ algorithm: 7 }, 0), 'carrier: loudness'); assert.equal(word({ engine: 5 }, 2), 'DCW: brightness'); assert.equal(word({ engine: 5 }, 1), 'line not heard');
  assert.deepEqual([0, 1, 2, 3, 4, 5].map(engine => SHAPES.pphase.parts({ engine }).names.length), [4, 4, 2, 4, 6, 3]);
  for (const [eng, q, part] of [['pphase', p, 0], ['pphase', { ...p, engine: 5 }, 2], ...LX.map(e => [e, LXE.x[e].d(), 0])]){
    const G = shapePts(q, 700, 176, { eng, part, pad: 20 });
    for (const k of G.handles) if (k.vOf){ const key = shapeDef(eng, q, part).handles[k.id].y, v = +q[key]; assert.ok(Math.abs(k.vOf(k.yOf(v)) - v) < 1e-6, `${eng} ${k.id}: ${k.vOf(k.yOf(v))} for ${v}`);
      const span = Math.abs(k.yOf(key.startsWith('p') && eng !== 'pphase' ? 127 : key.startsWith('pd_') ? 100 : key.endsWith('level') ? 99 : 100) - k.yOf(0)); assert.ok(span >= 99 && span <= 220, `${eng} ${key} takes ${span} px`); }
    assert.ok(G.handles.every(k => Number.isFinite(k.x) && Number.isFinite(k.y) && k.x >= 0 && k.x <= 700 && k.y >= 0 && k.y <= 176), eng);
  }
});

test('907 review: away from Init', () => {
  // Life's Decay (all) stretches every tone's line, and the square writes the tone's own Decay back
  const life = psDefs('plife'), at = d => shapeDef('plife', { ...life, decay: d }, 0).conv.t1_decay;
  for (const d of [25, 100, 400]){ assert.ok(Math.abs(at(d).to(320) - at(100).to(320) * d / 100) < 1e-9, 'life ' + d); assert.ok(Math.abs(at(d).from(at(d).to(320)) - 320) < 1e-9); }
  // Strike's closed hat with a String or West voice dies early: no line
  for (const chat_engine of [1, 4]) assert.match(shapeDef('pstrike', { ...psDefs('pstrike'), kd: 5, chat_engine }).none, /dies early/);
  // Boing: springs heard apart from the envelope
  const boing = (kd, pre, v) => shapeDef('pboing', { ...psDefs('pboing'), kd, [pre + '_decay']: v }).word || 'loudness';
  assert.deepEqual([boing(0, 'kick', 100), boing(0, 'kick', 101), boing(0, 'kick', 3000), boing(3, 'ltom', 380), boing(4, 'htom', 1000), boing(6, 'ohat', 80)], ['envelope', 'loudness', 'loudness', 'loudness', 'envelope', 'envelope']);
  // the Kit's Clap model: nothing to draw up to 30 ms, the tail only up to 100, and a drag stops above 30
  const clap = v => shapeDef('pkit', { ...psDefs('pkit'), kd: 2, clap_model: 2, clap_decay: v });
  assert.ok(clap(30).none); assert.equal(clap(31).word, 'envelope'); assert.equal(clap(101).word, undefined); assert.equal(clap(260).conv.clap_decay.from(0.01), 31);
  // LXR: the last three steps of Decay are three places, and the top is reachable
  const conv = shapeDef('lxdrum', LXE.x.lxdrum.d()).conv.p50;
  for (const v of [125, 126, 127]) assert.equal(Math.round(conv.from(conv.to(v))), v);
});

test('907: the drawn lines against renders of each part alone, at the Init values', { timeout: 300000 }, async () => {
  const { measure } = await import('../tools/drum-shape-measure.mjs');
  for (const k of [...LX, 'pstrike', 'pboing', 'px0x', 'pkit', 'plife', 'pphase']) for (const r of measure(k, () => {}, true)){
    // LIFE: its kit's delay repeats the tone (one window high); PHASE: the console chip's own floor under its first operator at its low Init level
    if (k === 'plife') assert.ok(r.mean < 0.05, `${k} ${r.label} ${r.mean}`);
    else if (!(k === 'pphase' && r.label === 'engine 0 Operator 1')) assert.ok(r.worst < 0.2, `${k} ${r.label} ${r.worst}`);
  }
});

test('905 Layers: the envelope is renderLayer\'s', () => {
  for (const line of ['const atk = Math.max(L.atk, 0.05) / 1000, hold = L.hold / 1000, dec = Math.max(L.dec, 1) / 1000, sus = L.sus,', 'rel = Math.max(L.rel, 1) / 1000, gate = V.gate / 1000, adsr = L.mode === \'ADSR\';',
    'const lv = t => t < atk ? t / atk : sus + (1 - sus) * Math.exp(-6.9 * (t - atk) / dec);', 'if (adsr) return t < gate ? lv(t) : gLv * Math.exp(-6.9 * (t - gate) / rel);',
    'if (t < atk) return t / atk; if (t < atk + hold) return 1; return Math.exp(-6.9 * (t - atk - hold) / dec);', 'const nb = L.burst | 0, sp = L.spacing / 1000, bd = Math.max(Math.min(dec, sp*1.5), 0.003);',
    'const e = tk < 0.0004 ? tk / 0.0004 : Math.exp(-6.9 * (tk - 0.0004) / bd); if (e > m) m = e; }'])
    assert.ok(html.includes(line), 'gone from the render: ' + line);
});

test('905 Layers: AHD has Attack, Hold, Decay; ADSR has note off at the Gate; bars + lines are drawn as they sound', () => {
  const A = layPic({});
  assert.deepEqual(A.handles.map(k => k.id), ['at', 'hd', 'lk']); assert.equal(A.off, undefined);
  for (const [id, t] of [['at', 40], ['hd', 100], ['lk', 400]]) assert.ok(Math.abs(by(A, id).x - xAt(A, t)) < 1e-6, id);
  assert.ok(Math.abs((A.base - by(A, 'hd').y) / A.amp - 1) < 1e-9);
  assert.equal(shapeDef('layers', lay).word, 'layer 2');
  const S = layPic({ adsr: true });
  assert.deepEqual(S.handles.map(k => k.id), ['at', 'lk', 'rl']);
  assert.ok(Math.abs(S.off - xAt(S, 500)) < 1e-6, 'note off at the Gate'); assert.equal(S.ghost, null);
  assert.ok(Math.abs(by(S, 'rl').x - xAt(S, 650)) < 1e-6);
  assert.ok(Math.abs((S.base - by(S, 'lk').y) / S.amp - 0.5) < 1e-9);
  const k = by(S, 'lk'); assert.ok(Math.abs(k.vOf(k.yOf(0.8)) - 0.8) < 1e-9);
  const short = layPic({ adsr: true, gate: 100 }); assert.ok(short.ghost && short.ghost.length > 3 && by(short, 'lk').x > short.off, 'note off before the decay is done: the decay goes on dashed');
  // at 120 BPM, 4 lines a beat, a line is 125 ms
  const L = layPic({ lines: true }), D = shapeDef('layers', { ...lay, lines: true });
  assert.deepEqual(D.handles, { at: { x: 'atkL' }, hd: { x: 'holdL' }, lk: { x: 'decL' } });
  for (const [id, t] of [['at', 125], ['hd', 375], ['lk', 875]]) assert.ok(Math.abs(by(L, id).x - xAt(L, t)) < 1e-6, id);
  assert.equal(shapeFrom(D, 'decL', 990, lay), 8, 'a drag writes whole lines');
  const B = layPic({ burst: 3, spacing: 20 }); assert.ok(Math.abs(by(B, 'at').x - xAt(B, 100)) < 1e-6, 'the burst hits come first');
  assert.ok(SHAPES.layers.off({ chip: true }) && !SHAPES.layers.off(lay));
});

test('905 Layers: the axis leaves room to drag longer, and in bars + lines at least a line', () => {
  for (const x of [{}, { adsr: true }, { dec: 1, hold: 0 }]){
    const G = layPic(x), end = x.adsr ? 650 : 40 + (x.hold ?? 60) + (x.dec || 300);
    assert.ok(Math.abs(G.T - Math.max(40, 2.5 * end)) < 1e-9, JSON.stringify(x) + ' ' + G.T);
    const k = by(G, 'lk'), far = G.T * ((G.x1 - G.x0) / G.dW) ** 2 - k.seg.ofs;
    assert.ok(far > 2 * (x.dec || 300), 'one drag more than doubles the Decay: ' + far);
  }
  // Decay of 1, 2, 3 lines: the end of the picture is past the next line
  for (const decL of [1, 2, 3]) for (const adsr of [false, true]){
    const p = { lines: true, adsr, decL, atkL: 0, holdL: 0, relL: 1, gate: 5 }, G = layPic(p), D = shapeDef('layers', { ...lay, ...p });
    const k = by(G, 'lk'); assert.ok(shapeFrom(D, 'decL', G.T - k.seg.ofs, lay) >= decL + 1, `${decL} ${adsr}`);
  }
});

test('905 Layers: a Held pad has note off at a fixed place and the Release on its own axis', () => {
  for (const gate of [300, 6000, 30000]){
    const G = layPic({ adsr: true, held: true, gate }), k = by(G, 'rl');
    assert.ok(Math.abs(G.off - (G.x0 + (G.x1 - G.x0) * 0.66)) < 1e-9 && Math.abs(G.T[0] - 2.5 * 340) < 1e-9 && G.T[1] === 450, JSON.stringify(G.T));
    assert.ok(Math.abs(k.x - (G.off + Math.sqrt(150 / 450) * (G.x1 - G.off))) < 1e-6 && k.seg.ofs === 0 && k.seg.x0 === G.off);
    for (const id of ['at', 'lk']) assert.equal(by(G, id).seg.end, G.off, id);
  }
  assert.equal(layPic({ held: true }).T, layPic({}).T, 'A·H·D has no note off: as a one-shot');
});

test('905 Layers: extremes stay in the box', () => {
  for (const adsr of [false, true]) for (const lines of [false, true]) for (const atk of [0, 2000]) for (const dec of [1, 6000]) for (const gate of [5, 4000]) for (const burst of [0, 8]) for (const held of [false, true]) for (const [w, h] of [[640, 100], [120, 60]]){
    const G = shapePts({ ...lay, held, adsr, lines, atk, atkL: atk, hold: atk * 100, holdL: atk, dec, decL: dec, rel: dec, relL: dec, gate, burst, spacing: 200, sus: 0 }, w, h, { eng: 'layers', pad: 20 });
    for (const [x, y] of [...G.tone, ...(G.ghost || []), ...G.handles.map(k => [k.x, k.y]), ...G.ticks.map(k => [k.x, G.base])])
      assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= -1e-6 && x <= w + 1e-6 && y >= -1e-6 && y <= h + 1e-6, `${x},${y}`);
  }
  for (const [x, y] of shapePts({ atk: NaN, dec: 'x' }, 300, 90, { eng: 'layers' }).tone) assert.ok(Number.isFinite(x) && Number.isFinite(y));
});

test('the axis at rest is stepped: a shorter envelope is drawn shorter until it is under a third of the range', () => {
  assert.equal(shapeFit(0, 300, 50), 500); assert.equal(shapeFit(0, 450, 50), 1000, 'a quarter to spare'); assert.equal(shapeFit(0, 5, 50), 50);
  for (const need of [500, 300, 170]) assert.equal(shapeFit(500, need, 50), 500, 'kept: ' + need);
  assert.equal(shapeFit(500, 166, 50), 250, 'under a third: down'); assert.equal(shapeFit(500, 501, 50), 1000, 'does not fit: up');
  assert.deepEqual(shapeFitAll(0, [300, 80]), [500, 100]); assert.deepEqual(shapeFitAll([500, 100], [200, 40]), [500, 100]);
  assert.equal(shapeStep(1000 * 1.5, 0), 2000, 'the next step, pushed past the edge');
  // an envelope: the same pictures, each saying how long it is; on a held range a shorter Decay draws shorter
  const p = { atk: 2, dec: 300, sus: 0.5, rel: 80, fenv: 0, fdec: 250, cut: 400 }, pic = (dec, range) => shapePts({ ...p, dec }, 700, 176, { eng: 'bass', range });
  assert.deepEqual(pic(300).need, [302, 80]);
  const T = shapeFitAll(0, pic(300).need), at = G => G.handles.find(k => k.id === 'lk').x;
  assert.deepEqual(T, [500, 100]); assert.deepEqual(shapeFitAll(T, pic(200).need), T); assert.ok(at(pic(200, T)) < at(pic(300, T)) - 30);
});

// The page's own drawing and pointer code for the picture, on a stub DOM: BASS, a plot 700 x 176
function stubShape(){
  const draw = html.slice(html.indexOf('const SHAPE_CLS = '), html.indexOf("window.addEventListener('resize', () => drawWave());"));
  const node = () => { const on = {}, kids = {}; return {on, style:{}, dataset:{}, hidden:false, clientWidth:700, clientHeight:176, classList:{contains:() => false, toggle(){}, add(){}, remove(){}}, firstElementChild:{classList:{toggle(){}}},
    addEventListener:(t, f) => { on[t] = f; }, removeEventListener:t => { delete on[t]; }, setAttribute(){}, setPointerCapture(){}, append(){}, after(){}, insertBefore(){}, closest:() => null, getBoundingClientRect:() => ({left:0, top:0}),
    getComputedTextLength:() => 40, querySelectorAll:() => [], querySelector:q => (q === '.shtype' ? null : kids[q] = kids[q] || node())}; };
  const ids = {}, clock = {t:0}, values = {atk:2, dec:300, sus:0.5, rel:80, fenv:0, fdec:250, cut:400};
  const row = key => ({key, def:{l:key, min:key === 'sus' || key === 'fenv' ? 0 : 1, max:key === 'sus' ? 1 : 20000, d:1, f:v => String(v)}, inp:{}, getObj:() => values, set:v => { values[key] = v; }});
  const rows = Object.fromEntries(Object.keys(values).map(k => [k, row(k)]));
  const env = {$:id => ids[id] = ids[id] || node(), document:{createElementNS:node, activeElement:null}, matchMedia:() => ({matches:false}), addEventListener(){}, removeEventListener(){}, performance:{now:() => clock.t},
    requestAnimationFrame:() => 1, V:() => ({engine:'bass', bass:values, sel:0}), cur:0, view:'synth', cache:[], anDots:null, XENG:{}, XUI:{}, BU:Object.fromEntries(Object.values(rows).map(r => [r.key, r.def])), bassRows:Object.values(rows),
    isSyn:() => false, isMobile:() => false, innerHeight:900, window:{}, midi:{}, ctxPress:() => false, resetClick:() => false, dragMul:() => 1, snapDef:(d, v) => Math.round(v * 100) / 100, clamp:(v, a, b) => Math.max(a, Math.min(b, v)), MODK:'Ctrl'};
  const page = new Function(...Object.keys(env), 'const stereoTrim = L => L; const songBpm = () => 120;' + classes + src + draw + '; return {draw:shapeDraw, geo:() => shGeo};')(...Object.values(env));
  page.draw();
  const plot = env.$('shPlot');
  const at = () => page.geo().handles.find(k => k.id === 'lk');
  const ev = (x, y) => ({button:0, pointerId:1, pointerType:'mouse', clientX:x, clientY:y, target:plot, preventDefault(){}, stopPropagation(){}});
  return {values, at, T:() => page.geo().T.slice(), draw:page.draw,
    down:() => { const k = at(); plot.on.pointerdown(ev(k.x, k.y)); return {x:k.x, y:k.y}; },
    move:(x, y) => { clock.t += 400; plot.on.pointermove(ev(x, y)); page.draw(); },
    up:() => { plot.on.pointerup({...ev(0, 0), type:'pointerup'}); page.draw(); }};
}

test('a drag holds the axis, grows it a step only past its end, and it steps down only once the envelope is under a third of it', () => {
  const P = stubShape(); assert.deepEqual(P.T(), [500, 100]);
  let a = P.down(); const u0 = (a.x - 12) / (676 * 0.66);
  P.move(a.x - 60, a.y);
  assert.deepEqual(P.T(), [500, 100], 'held'); assert.ok(Math.abs(P.at().x - (a.x - 60)) < 0.5, 'under the pointer, so drawn shorter');
  assert.ok(Math.abs(P.values.dec - (500 * (u0 - 60 / (676 * 0.66)) ** 2 - 2)) < 0.1, 'the time of that steady axis: ' + P.values.dec);
  P.up(); assert.deepEqual(P.T(), [500, 100], 'still over a third: the same axis after release');
  a = P.down(); P.move(a.x + 900, a.y);
  assert.equal(P.T()[0], 1000, 'past the end: one step'); P.move(a.x + 900, a.y); assert.equal(P.T()[0], 1000, 'held still there: no more');
  for (let i = 1; i <= 4; i++) P.move(a.x + 900 + i, a.y);
  assert.equal(P.T()[0], 2000, 'pushed on, a pixel at a time');
  const far = P.values.dec; P.move(a.x + 700, a.y);
  assert.equal(P.values.dec, far, 'still past the end: the handle waits there'); P.move(a.x - 5, a.y);
  assert.equal(P.T()[0], 2000, 'never shrinks in a drag'); assert.ok(P.values.dec < far && Math.abs(P.at().x - (a.x - 5)) < 0.5, 'picked up under the pointer');
  P.up(); assert.equal(P.T()[0], 2000);
  P.values.dec = 700; P.draw(); assert.equal(P.T()[0], 2000, 'over a third: kept');
  P.values.dec = 40; P.draw(); assert.equal(P.T()[0], 500, 'the filter’s own Decay (250 ms) has a square to show too');
  P.values.fdec = 20; P.draw(); assert.deepEqual(P.T(), [100, 100], 'far under: down');
});

/* ---------- the real page ---------- */
const flat = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
async function open(w, h, touch, storage) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: w, height: h, ...(storage ? { storage } : {}), ...(touch ? { mobile: true, dpr: 2 } : {}) });
  await app(B.page, "loadElectro(); setView('synth'); 0"); await B.page.waitForTimeout(1200);
  return { ...B, app: c => app(B.page, c), errs: () => takeErrors(B.errors) };
}
const P0 = 'JSON.parse(JSON.stringify(V().tone))';
const handle = (B, id) => B.page.locator(`#shPlot .shhit[data-h="${id}"]`).boundingBox().then(q => q && { x: q.x + q.width / 2, y: q.y + q.height / 2, w: q.width });

test('computer: drag the decay handle: the handle lands under the pointer, the slider follows, one Undo; menu, typing, engine switch, outside changes', { skip, timeout: 180000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(600);
    const p0 = await B.app(P0), a = await handle(B, 'lk');
    const T = await B.app('shGeo.T'), x0 = await B.app('shGeo.x0'), x1 = await B.app('shGeo.x1');
    await P.mouse.move(a.x, a.y); await P.mouse.down();
    for (let i = 1; i <= 8; i++){ await P.mouse.move(a.x + 10 * i, a.y + i); await P.waitForTimeout(60); }   // (longer than the undo's 350 ms settle, pointer down)
    await P.waitForTimeout(500);
    const mid = await B.app(P0), b = await handle(B, 'lk');
    assert.ok(mid.tdec > p0.tdec + 50, 'longer: ' + mid.tdec); assert.ok(Math.abs(b.x - (a.x + 80)) < 2, 'under the pointer ' + (b.x - a.x));
    assert.equal(await B.app('shGeo.T'), T, 'the range holds still during the drag');
    const u = Math.sqrt(p0.tdec / T) + 80 / (x1 - x0); assert.ok(Math.abs(mid.tdec - T * u * u) <= 2, 'the time of the axis there');
    await P.mouse.up(); await P.waitForTimeout(700);
    assert.equal(await B.app('shGeo.T'), await B.app(`shapeFit(${T}, shGeo.need, 50)`), 'after release: the same axis while it fits');
    assert.match(await P.locator('#r_xtonetdec').evaluate(e => e.closest('.row').querySelector('output').textContent), new RegExp(String(mid.tdec >= 1000 ? (mid.tdec / 1000).toFixed(1) : mid.tdec)));
    assert.equal(await P.locator('#r_xtonetdec').evaluate(e => +e.value), await B.app("Math.round(toPos(XUI.tone.rows.tdec, V().tone.tdec) * 1000)"), 'the slider moved too');
    assert.deepEqual({ ...mid, tdec: 0 }, { ...p0, tdec: 0 }, 'a sideways drag changes nothing else');
    await B.app('undoStep(-1); 0'); await P.waitForTimeout(500);
    assert.equal((await B.app(P0)).tdec, p0.tdec, 'one Undo puts it back');
    // Shift is ten times finer
    let c = await handle(B, 'lk'); await P.keyboard.down('Shift'); await P.mouse.move(c.x, c.y); await P.mouse.down(); await P.mouse.move(c.x + 60, c.y, { steps: 6 }); await P.mouse.up(); await P.keyboard.up('Shift'); await P.waitForTimeout(200);
    c = { d: (await handle(B, 'lk')).x }; assert.ok((await B.app(P0)).tdec > p0.tdec && (await B.app(P0)).tdec < p0.tdec * 1.2);
    // up and down: Bend and Tone level follow
    const s = await handle(B, 'ps'); await P.mouse.move(s.x, s.y); await P.mouse.down(); await P.mouse.move(s.x, s.y + 30, { steps: 5 }); await P.mouse.up(); await P.waitForTimeout(200);
    assert.ok((await B.app(P0)).bend < p0.bend);
    // double-click types; right-click is the slider's menu
    const k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); await P.locator('#shPlot .shtype input').fill('900'); await P.keyboard.press('Enter'); await P.waitForTimeout(200);
    assert.equal((await B.app(P0)).tdec, 900); assert.equal(await P.locator('#shPlot .shtype').count(), 0);
    const k2 = await handle(B, 'lk'); await P.mouse.click(k2.x, k2.y, { button: 'right' });
    assert.deepEqual(await P.locator('.sxmenu button').allTextContents(), ['Reset to default', 'Type a value…', 'Learn a MIDI knob for it']);
    await P.locator('.sxmenu button', { hasText: 'Reset' }).click(); assert.equal((await B.app(P0)).tdec, 320);
    // a change from outside (slider) redraws; noise shows with its level; another engine brings the waveform back
    await P.locator('#r_xtonenLev').evaluate(e => { e.value = 600; e.dispatchEvent(new Event('input', { bubbles: true })); }); await P.waitForTimeout(200);
    assert.ok(await P.locator('#shSvg .sh-noise').count() === 1 && await P.locator('#shPlot .shhit[data-h="nk"]').isVisible());
    assert.match(await P.locator('#shSvg').getAttribute('aria-label'), /noise level 60%/);
    await B.app('select(2); 0'); await P.waitForTimeout(400);
    assert.equal(await P.locator('#vShape').isVisible(), await B.app("!!shShape()"), 'the panel follows the pad: ' + await B.app("shEng()"));
    await B.app("kit.voices[cur] = mkVoice('x', [{type:'sine'}]); afterVoiceSwap(); 0"); await P.waitForTimeout(400);
    assert.equal(await P.locator('#shLegInkT').textContent(), 'layer 1', 'a Layers pad: the selected layer (build 905)'); assert.ok(await P.locator('#wave').isVisible());
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('843x543 touch Flat grip: the Shape is in the waveform\'s box beside Level / Tune; a finger on a handle drags, a swipe off it scrolls; five rows stay', { skip, timeout: 180000 }, async () => {
  const B = await open(843, 543, true, flat), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(600);
    const r = await P.evaluate(() => { const q = id => document.getElementById(id).getBoundingClientRect(), dock = q('dock').top;
      return { inScreen: document.getElementById('vShape').parentNode.classList.contains('screen'), wave: q('wave').width, sh: q('vShape'), lv: q('vRows'),
        rows: [...document.querySelectorAll('#xSecs .sec:first-child .row')].filter(e => { const b = e.getBoundingClientRect(); return b.height && b.bottom <= dock + 0.5; }).length }; });
    assert.ok(r.inScreen && r.wave === 0, 'in place of the waveform'); assert.ok(r.sh.right <= r.lv.left && Math.abs(r.sh.top - r.lv.top) < 6, 'beside Level / Tune');
    assert.ok(r.rows >= 5, 'five rows above the pads: ' + r.rows);
    const a = await handle(B, 'lk'); assert.equal(a.w, 40);
    const cdp = await B.ctx.newCDPSession(P), tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y, id: 1 }] });
    const drag = async (x, y, dx, dy) => { await tch('touchStart', x, y); for (let i = 1; i <= 10; i++){ await tch('touchMove', x + dx * i / 10, y + dy * i / 10); await P.waitForTimeout(30); } await tch('touchEnd'); await P.waitForTimeout(600); };
    const p0 = await B.app(P0), top = () => P.evaluate(() => document.getElementById('main').scrollTop);
    await drag(a.x, a.y, 80, 3);
    const p1 = await B.app(P0); assert.ok(p1.tdec > p0.tdec + 50, 'dragged: ' + p1.tdec); assert.equal(await top(), 0, 'the page stayed');
    await B.app('undoStep(-1); 0'); await P.waitForTimeout(500); assert.equal((await B.app(P0)).tdec, p0.tdec, 'one Undo');
    // a swipe up that starts off a handle scrolls the page and changes nothing
    const s = await P.locator('#vShape').boundingBox(); await drag(s.x + s.width * 0.8, s.y + 25, 0, -90);
    assert.ok(await top() > 20, 'scrolled: ' + await top()); assert.deepEqual(await B.app(P0), p0);
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('computer, review fixes: a text box lets go on a handle press, the type box goes with its pad, travel stops at the row\'s end', { skip, timeout: 180000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(600);
    const drag = async (id, dx) => { const a = await handle(B, id); await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y, { steps: 6 }); await P.mouse.up(); await P.waitForTimeout(600); };
    // 1: the pad name doesn't keep the keys
    await P.locator('#vName').fill('Kik'); await P.waitForTimeout(600); const t0 = (await B.app(P0)).tdec;
    await drag('lk', 80); assert.notEqual(await P.evaluate(() => document.activeElement.id), 'vName');
    await P.keyboard.press('Control+z'); await P.waitForTimeout(500);
    assert.equal((await B.app(P0)).tdec, t0, 'Ctrl+Z undid the drag'); const nm = await P.locator('#vName').inputValue(); await P.keyboard.press('x'); assert.equal(await P.locator('#vName').inputValue(), nm, 'keys no longer type into the name');
    // ... and an open type box commits and closes
    let k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); await P.locator('#shPlot .shtype input').fill('900'); await drag('ps', 0);
    assert.equal(await P.locator('.shtype').count(), 0); assert.equal((await B.app(P0)).tdec, 900);
    // 2: another pad (Layers, then another engine or not) takes the box with it, and nothing is written
    const lay = await B.app("kit.voices.findIndex((v, i) => i && (!v.engine || v.engine === 'layers'))");
    await B.app(`if (${lay} < 0) kit.voices[2] = mkVoice('x', [{type:'sine'}]); 0`);
    k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); await P.locator('#shPlot .shtype input').fill('777');
    await B.app(`select(${lay < 0 ? 2 : lay}); 0`); await P.waitForTimeout(400);
    assert.equal(await P.locator('.shtype').count(), 0); await B.app('select(0); 0'); await P.waitForTimeout(400);
    assert.equal((await B.app(P0)).tdec, 900); assert.equal(await P.locator('.shtype').count(), 0);
    k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); assert.equal(await P.locator('#shPlot .shtype input').count(), 1, 'typing works again'); await P.keyboard.press('Escape');
    // 4: 120 px past full, then 60 back: it answers at once (Tone level)
    const a = await handle(B, 'ls'); await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x, a.y - 120, { steps: 6 }); assert.equal((await B.app(P0)).tLev, 1);
    await P.mouse.move(a.x, a.y - 60, { steps: 4 }); assert.ok((await B.app(P0)).tLev < 0.7, 'back at once: ' + (await B.app(P0)).tLev); await P.mouse.up();
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('475x694 folded: no Shape, the waveform stays', { skip, timeout: 120000 }, async () => {
  const B = await open(475, 694, true, { ...flat, 'thunderplus-passport-v1': '1' });
  try {
    assert.equal(await B.page.locator('#vShape').isVisible(), false); assert.ok(await B.page.locator('#wave').isVisible());
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

// FM Drum and Skin on the real page: each handle moves its own rows, one Undo puts them back
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: every FM Drum and Skin handle drags its own sliders, one Undo each`, { skip, timeout: 300000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const drag = async (id, dx, dy) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 8; i++){ await tch('touchMove', a.x + dx * i / 8, a.y + dy * i / 8); await P.waitForTimeout(30); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y + dy, { steps: 8 }); await P.mouse.up(); }
      await P.waitForTimeout(700); };
    try {
      for (const [eng, noise, cases] of [['fmdrum', 0.6, [['ps', 0, 30, ['bend']], ['pk', 40, -20, ['bendT', 'pitch']], ['lk', 60, 0, ['dec']], ['nk', 50, -20, ['ndec', 'noise']]]],
        ['skin', null, [['ps', 0, -25, ['tension']], ['pk', 40, -20, ['tenT', 'pitch']], ['lk', 60, 0, ['dec']]]]]){
        await B.app(`setEngine('${eng}'); ${noise == null ? '' : `V().fmdrum.noise = ${noise}; `}changed(cur, true); refreshAll(); 0`); await P.waitForTimeout(1500);
        const state = () => B.app(`JSON.parse(JSON.stringify(V().${eng}))`);
        assert.equal(await P.locator('#shPlot .shhit:visible').count(), cases.length, eng);
        for (const [id, dx, dy, keys] of cases){
          const p0 = await state(); await drag(id, dx, dy); const p1 = await state();
          assert.deepEqual(Object.keys(p1).filter(k => p1[k] !== p0[k]).sort(), [...keys].sort(), `${eng} ${id}`);
          for (const k of keys) assert.equal(await P.locator('#r_x' + eng + k).evaluate(e => +e.value), await B.app(`Math.round(toPos(XUI.${eng}.rows.${k}, V().${eng}.${k}) * 1000)`), 'the slider moved: ' + k);
          await B.app('undoStep(-1); 0'); await P.waitForTimeout(600);
          assert.deepEqual(await state(), p0, `one Undo: ${eng} ${id}`);
        }
      }
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });

test('843x543 Flat grip: the live dot runs on the Shape\'s loudness line, a new hit cuts it, a changed line drops it', { skip, timeout: 180000 }, async () => {
  const B = await open(843, 543, true, flat), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(800);
    await B.app('audio(); V().tone.tdec = 2000; changed(cur, true); refreshAll(); 0'); await P.waitForTimeout(1500);
    const n = () => B.app('document.querySelectorAll(".awd").length');
    assert.equal(await B.app('anWaveStop(); anWaveHit(cur, ctx.currentTime, 1); document.querySelectorAll("#shPlot > .awd").length'), 1);
    // part-way through, by the animation's own clock (a busy machine or the output's latency can't move it)
    const off = await B.app(`(() => { anWave.a.pause(); anWave.a.currentTime = anWave.a.effect.getTiming().delay + 400; const d = anWave.d.getBoundingClientRect(), b = $('shPlot').getBoundingClientRect(), x = d.x + 4 - b.x, y = d.y + 4 - b.y, L = shGeo.loud;
      let i = 1; while (i < L.length - 1 && L[i][0] < x) i++; const [ax, ay] = L[i - 1], [bx, by] = L[i]; return [x - shGeo.x0, y - (ay + (by - ay) * (x - ax) / (bx - ax))]; })()`);
    assert.ok(off[0] > 20 && Math.abs(off[1]) < 3, 'part-way along, on the line: ' + off);
    await B.app('anWave.a.play(); 0');
    assert.deepEqual(await B.app('(() => { const first = anWave; anWaveHit(cur, ctx.currentTime + 0.25, 1); return [document.querySelectorAll(".awd").length, !!first.cut]; })()'), [2, true]);
    await P.waitForFunction(() => document.querySelectorAll(".awd").length === 1, null, { timeout: 20000 }); assert.equal(await n(), 1, 'the first is gone once the next is heard');
    // a value that changes the line takes the dot with it (an Audition of the new sound gets its own, on the new line)
    await B.app('window.__old = anWave; V().tone.tdec = 600; changed(cur, true); 0'); await P.waitForTimeout(300);
    assert.ok(await B.app('!__old.d.isConnected && anDots.every(n => n.sh === shapeSig(shGeo))'));
    // reversed, and another engine: nothing stays
    await P.waitForTimeout(800); assert.equal(await B.app('anWaveStop(); anWaveHit(cur, ctx.currentTime, 1, false, {rev:1}); document.querySelectorAll("#shPlot > .awd").length'), 1);
    await B.app("setEngine('layers'); 0"); await P.waitForTimeout(900); assert.equal(await n(), 0);
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('review fixes: the engine changes in mid-drag, or just before a press; a pad switch or a hit past the picture ends the old dot', { skip, timeout: 240000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="ls"]'); await P.waitForTimeout(800);
    // Tone's level handle held while the engine goes to one without it
    let a = await handle(B, 'ls'); await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x, a.y + 12, { steps: 4 });
    await B.app("setEngine('skin'); shapeSoon(); 0"); await P.waitForTimeout(700); assert.deepEqual(B.errs(), []);
    assert.equal(await P.locator('#shPlot .sh-lab').count(), 2, 'the new picture has its labels'); await P.mouse.up();
    // a press on a handle the new engine does not have, before the picture is redrawn: nothing starts, and the next drag works
    await B.app("setEngine('tone'); 0"); await P.waitForTimeout(900); a = await handle(B, 'ls');
    assert.equal(await B.app(`(() => { setEngine('skin'); document.getElementById('shPlot').dispatchEvent(new PointerEvent('pointerdown', {bubbles:true, cancelable:true, button:0, pointerId:77, clientX:${a.x}, clientY:${a.y}})); return shDrag; })()`), null);
    await P.waitForTimeout(700); const d0 = await B.app('V().skin.dec'); a = await handle(B, 'lk'); await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + 40, a.y, { steps: 6 }); await P.mouse.up();
    assert.notEqual(await B.app('V().skin.dec'), d0); assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
  const F = await open(843, 543, true, flat), Q = F.page;
  try {
    await Q.waitForSelector('#shPlot .shhit[data-h="lk"]'); await Q.waitForTimeout(800);
    await F.app("audio(); V().tone.tdec = 2000; const j = JSON.stringify(V()); kit.voices[1] = JSON.parse(j); changed(0, true); changed(1, true); refreshAll(); 0"); await Q.waitForTimeout(1800);
    assert.equal(await F.app('anWaveStop(); anWaveHit(cur, ctx.currentTime, 1); anDots.length'), 1);
    await F.app('window.__old = anWave; select(1); 0'); await Q.waitForTimeout(500); assert.equal(await F.app('__old.d.isConnected'), false, 'the same line on another pad does not keep it');
    await F.app('V().tone.tdec = 300; changed(cur, true); refreshAll(); 0'); await Q.waitForTimeout(1500); assert.ok(await F.app('cache[cur].data.length / cache[cur].sr > shGeo.T / 1000 + 0.1'), 'the sound outlasts the picture');
    assert.equal(await F.app('anWaveStop(); anWaveHit(cur, ctx.currentTime, 1); window.__old = anWave; anWaveHit(cur, ctx.currentTime + 0.1, 1, false, {ofsSec:shGeo.T / 1000 + 0.01, durSec:0.05}); JSON.stringify([!!__old.cut, anDots.length])'), '[true,1]', 'a hit past the picture still ends the dot before');
    assert.deepEqual(F.errs(), []);
  } finally { await F.close(); }
});

// every envelope engine on the real page: each handle moves its own rows (and only those), the sliders follow, one Undo puts them back
const CASES = {   // [handle, dx, dy, the rows it writes]
  acid: [['lk', -40, 20, ['ampDec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, 14, ['envAmt']], ['mk', 40, -12, ['dec', 'cut']]],
  mach: [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, -14, ['fenv']], ['mk', 40, -12, ['fdec', 'lp']]],
  table: [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, -14, ['fenv']], ['mk', 40, -12, ['fdec', 'cut']]],
  breath: [['at', 50, 0, ['atk']], ['lk', 40, -20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, -14, ['fenv']], ['mk', 40, 14, ['fdec', 'lp']]],
  phase: [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', -40, 0, ['rel']], ['ms', 30, 14, ['datk', 'dcw']], ['mk', 40, -14, ['ddec', 'dsus']], ['mr', 40, 0, ['drel']]],
  swarm: [['at', 40, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, -14, ['fenv']], ['mk', 40, -12, ['fdec', 'cut']]],
  drift: [['at', 30, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 30, -14, ['fatk', 'fenv']], ['mk', 30, -14, ['fdec', 'fsus']]],
  vector: [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, -14, ['fenv']], ['mk', 40, -12, ['fdec', 'cut']]],
  bytebeat: [['at', 40, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']]],
  chip: [['at', 40, 0, ['atk']], ['lk', -50, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']]],
  organ: [['at', 40, 0, ['atk']], ['lk', -40, 20, ['pluckDec', 'pluck']], ['rl', 40, 0, ['rel']]] };
const SETUP = { acid: { sus: 0.6 }, bytebeat: { sus: 0.6 }, breath: { sus: 0.3 }, chip: { atk: 6, dec: 24, rel: 12 }, organ: { pluck: 0.4, atk: 40 }, mach: { sus: 0.6 } };
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: every envelope handle drags its own sliders, one Undo each`, { skip, timeout: 600000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const drag = async (id, dx, dy) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 8; i++){ await tch('touchMove', a.x + dx * i / 8, a.y + dy * i / 8); await P.waitForTimeout(30); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y + dy, { steps: 8 }); await P.mouse.up(); }
      await P.waitForTimeout(700); };
    try {
      for (const [eng, cases] of Object.entries(CASES)){
        await B.app(`setEngine('${eng}'); Object.assign(V().${eng}, ${JSON.stringify(SETUP[eng] || {})}); changed(cur, true); refreshAll(); 0`); await P.waitForTimeout(1500);
        const state = () => B.app(`JSON.parse(JSON.stringify(V().${eng}))`);
        assert.equal(await P.locator('#shPlot .shhit:visible').count(), cases.length, eng);
        assert.equal(await P.locator('#shSvg .sh-off').count(), 1, eng);
        for (const [id, dx, dy, keys] of cases){
          const p0 = await state(); await drag(id, dx, dy); const p1 = await state();
          assert.deepEqual(Object.keys(p1).filter(k => p1[k] !== p0[k]).sort(), [...keys].sort(), `${eng} ${id}: ${keys.map(k => k + ' ' + p0[k] + ' -> ' + p1[k])}`);
          for (const k of keys) assert.equal(await P.locator('#r_x' + eng + k).evaluate(e => +e.value), await B.app(`Math.round(toPos(XUI.${eng}.rows.${k}, V().${eng}.${k}) * 1000)`), 'the slider moved: ' + k);
          await B.app('undoStep(-1); 0'); await P.waitForTimeout(600);
          assert.deepEqual(await state(), p0, `one Undo: ${eng} ${id}`);
        }
      }
      // the drums' picture has no note off
      await B.app("setEngine('tone'); 0"); await P.waitForTimeout(800);
      assert.equal(await P.locator('#shSvg .sh-off').count(), 0); assert.equal(await P.locator('#shLegPiT').textContent(), 'pitch');
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });

test('843x543 Flat grip: an envelope\'s dot stops at note off; none for a synth slot\'s song notes', { skip, timeout: 180000 }, async () => {
  const B = await open(843, 543, true, flat), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(800);
    await B.app("audio(); setEngine('table'); changed(cur, true); refreshAll(); 0"); await P.waitForTimeout(2000);
    const x = await B.app(`(() => { anWaveStop(); anWaveHit(cur, ctx.currentTime, 1); const k = anWave.a.effect.getKeyframes(); return [parseFloat(k[k.length - 1].transform.slice(10)), shGeo.off, shGeo.x0]; })()`);
    assert.ok(x[0] <= x[1] + 0.2 && x[0] > x[2] + 40, 'held part only: ' + x);
    assert.equal(await B.app("select(9); setEngine('table'); 0"), 0); await P.waitForTimeout(2000);
    assert.ok(await B.app('isSyn(cur)'));
    assert.equal(await B.app('anWaveStop(); anWaveHit(cur, ctx.currentTime, 1, false, {ofs:0}); anDots.length'), 0, 'its length is not known');
    assert.equal(await B.app('anWaveHit(cur, ctx.currentTime, 1); anDots.length'), 1, 'Audition: the render\'s own length');
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('computer: the axis holds through a drag, grows a step past its end, and steps down only when the envelope is small on it', { skip, timeout: 180000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    await P.waitForTimeout(3000);
    await B.app("setEngine('bass'); Object.assign(V().bass, {atk:2, dec:300, sus:0.5, rel:80, fenv:0, fdec:20}); changed(cur, true); refreshAll(); 0"); await P.waitForTimeout(1200);
    const T = () => B.app('JSON.stringify(shGeo.T)'), dec = () => B.app('V().bass.dec');
    const press = async () => { const a = await handle(B, 'lk'); await P.mouse.move(a.x, a.y); await P.mouse.down(); return a; };
    const to = async (x, y) => { await P.mouse.move(x, y, { steps: 5 }); await P.waitForTimeout(450); };
    const start = await T(); assert.equal(start, '[500,100]');
    let a = await press(); await to(a.x - 40, a.y);
    assert.equal(await T(), start, 'held'); assert.ok(await dec() < 300); assert.ok(Math.abs((await handle(B, 'lk')).x - (a.x - 40)) < 3, 'under the pointer');
    await P.mouse.up(); await P.waitForTimeout(500); assert.equal(await T(), start, 'a little shorter: the same axis, drawn shorter');
    a = await press(); await to(a.x + 900, a.y);
    assert.ok(JSON.parse(await T())[0] > 500, 'past the end: grown'); assert.ok(await dec() > 500);
    await P.mouse.up(); await P.waitForTimeout(500); const long = JSON.parse(await T())[0];
    await B.app(`shRow('dec').set(${Math.round(long / 2)}); 0`); await P.waitForTimeout(500); assert.equal(JSON.parse(await T())[0], long, 'half: kept');
    await B.app("shRow('dec').set(40); 0"); await P.waitForTimeout(500); assert.equal(await T(), '[100,100]', 'far under a third: down');
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

// every build 904 engine on the real page: each handle moves its own rows (and only those), the slider follows, one Undo puts them back
const CASES904 = [   // [engine, its values first, [handle, dx, dy, the rows it writes]]
  ['modal', {}, [['lk', 50, 0, ['dec']]]], ['modal', { exc: 2 }, [['lk', 40, 0, ['dec']]]],
  ['piano', {}, [['lk', 50, 0, ['dec']], ['rl', 40, 0, ['rel']]]], ['ep', {}, [['lk', 50, 0, ['dec']], ['rl', 40, 0, ['rel']]]], ['strings', {}, [['lk', 50, 0, ['decay']], ['rl', 40, 0, ['rel']]]],
  ['scanned', {}, [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, -14, ['fenv']], ['mk', 40, -12, ['fdec', 'cut']]]],
  ['resynth', { sus: 0.6 }, [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']]]],
  ['wind', {}, [['at', 40, 0, ['atk']], ['rl', 40, 0, ['rel']]]],
  ['partials', { sus: 0.5, atk: 200 }, [['at', 30, 0, ['atk']], ['lk', 30, -20, ['decay', 'sus']], ['rl', 40, 0, ['rel']]]],
  ['blip', {}, [['ps', 0, 25, ['kick']], ['pk', 40, -20, ['kickT', 'pitch']], ['lk', 50, 0, ['decay']]]],
  ['bass', { sus: 0.6 }, [['at', 50, 0, ['atk']], ['lk', -40, 20, ['dec', 'sus']], ['rl', 40, 0, ['rel']], ['ms', 0, 12, ['fenv']], ['mk', 40, -12, ['fdec', 'cut']]]],
  ['vox', {}, [['at', 40, 0, ['atk']], ['rl', 40, 0, ['rel']]]]];
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: every build 904 handle drags its own sliders, one Undo each`, { skip, timeout: 600000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const drag = async (id, dx, dy) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 8; i++){ await tch('touchMove', a.x + dx * i / 8, a.y + dy * i / 8); await P.waitForTimeout(30); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y + dy, { steps: 8 }); await P.mouse.up(); }
      await P.waitForTimeout(700); };
    try {
      for (const [eng, set, cases] of CASES904){
        await B.app(`setEngine('${eng}'); Object.assign(V().${eng}, ${JSON.stringify(set)}); changed(cur, true); refreshAll(); 0`); await P.waitForTimeout(1500);
        const state = () => B.app(`JSON.parse(JSON.stringify(V().${eng}))`);
        assert.equal(await P.locator('#shPlot .shhit:visible').count(), cases.length, eng);
        for (const [id, dx, dy, keys] of cases){
          const p0 = await state(); await drag(id, dx, dy); const p1 = await state();
          assert.deepEqual(Object.keys(p1).filter(k => p1[k] !== p0[k]).sort(), [...keys].sort(), `${eng} ${id}`);
          for (const k of keys) assert.ok(await B.app(`(() => { const r = shRow('${k}'); return Math.abs(+r.inp.value - Math.round(toPos(r.def, V().${eng}.${k}) * 1000)) <= 1; })()`), `the slider moved: ${eng} ${k}`);
          await B.app('undoStep(-1); 0'); await P.waitForTimeout(600);
          assert.deepEqual(await state(), p0, `one Undo: ${eng} ${id}`);
        }
      }
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });
// the pump synths on the real page: every handle moves its own rows, one Undo puts them back
const ADSR = [['at', 40, 0, ['attack']], ['lk', -40, 20, ['decay', 'sustain']], ['rl', 40, 0, ['release']]];
const FOUR = pre => [...ADSR, ['ms', 30, -14, [pre + 'attack', 'env_cut']], ['mk', 30, -14, [pre + 'decay', pre + 'sustain']], ['mr', 30, 0, [pre + 'release']]];
const FILT = amt => [...ADSR, ['ms', 0, -14, [amt]], ['mk', 40, -12, ['filter_decay', 'cutoff']]];
const TWO = [['at', 40, 0, ['a_a']], ['lk', -40, 20, ['a_d', 'a_s']], ['rl', 40, 0, ['a_r']], ['ms', 30, -14, ['f_a', 'filter_env']], ['mk', 30, -14, ['f_d', 'f_s']], ['mr', 30, 0, ['f_r']]];
const TWOSET = { a_s: 60, filter_env: 40, f_s: 40, f_a: 100, cutoff: 1000 };
const CASES905 = [['pmono', TWOSET, TWO], ['ppoly', TWOSET, TWO], ['pmonol', TWOSET, TWO], ['ppolyl', TWOSET, TWO], ['porbit', { sustain: 60, env_cut: 40, mod_sustain: 40, mod_attack: 100 }, FOUR('mod_')], ['pvector', { sustain: 60, env_cut: 40, f_sustain: 40, f_attack: 100, cutoff: 1000 }, FOUR('f_')],
  ['pgloss', { sustain: 60, cutoff: 1000 }, FILT('filter_env')], ['pwob', { sustain: 60, attack: 40 }, FILT('filter_env')], ['ptract', { sustain: 60 }, ADSR], ['pfreeze', { sustain: 60 }, ADSR], ['pzip', { sustain: 60 }, ADSR],
  ['pcoil', {}, [['lk', 40, 0, ['decay']], ['rl', 40, 0, ['release']]]], ['pmodal', {}, [['lk', 40, 0, ['decay']], ['rl', 40, 0, ['damp']]]],
  ['porbitl', { sustain: 60 }, [...ADSR, ['ms', 0, -14, ['env_cut']], ['mk', 30, -14, ['mod_decay', 'mod_sustain']], ['mr', 30, 0, ['mod_release']]]]];
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: every pump synth handle drags its own sliders, one Undo each`, { skip, timeout: 600000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const drag = async (id, dx, dy) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 8; i++){ await tch('touchMove', a.x + dx * i / 8, a.y + dy * i / 8); await P.waitForTimeout(30); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y + dy, { steps: 8 }); await P.mouse.up(); }
      await P.waitForTimeout(700); };
    try {
      for (const [eng, set, cases] of CASES905){
        await B.app(`setEngine('${eng}'); XEV(); Object.assign(V().${eng}, ${JSON.stringify(set)}); changed(cur, true); refreshAll(); 0`); await P.waitForTimeout(1500);
        const state = () => B.app(`JSON.parse(JSON.stringify(V().${eng}))`);
        assert.equal(await P.locator('#shPlot .shhit:visible').count(), cases.length, eng);
        for (const [id, dx, dy, keys] of cases){
          const p0 = await state(); await drag(id, dx, dy); const p1 = await state();
          assert.deepEqual(Object.keys(p1).filter(k => p1[k] !== p0[k]).sort(), [...keys].sort(), `${eng} ${id}: ${keys.map(k => k + ' ' + p0[k] + ' -> ' + p1[k])}`);
          for (const k of keys) assert.ok(await B.app(`(() => { const r = shRow('${k}'); return Math.abs(+r.inp.value - Math.round(toPos(r.def, V().${eng}.${k}) * 1000)) <= 1; })()`), `the slider moved: ${eng} ${k}`);
          await B.app('undoStep(-1); 0'); await P.waitForTimeout(600);
          assert.deepEqual(await state(), p0, `one Undo: ${eng} ${id}`);
        }
      }
      // MODAL's Bow has no picture (the waveform is back on the phone); a struck one has it again
      await B.app("setEngine('pmodal'); changed(cur, true); refreshAll(); 0"); await P.waitForTimeout(900);
      await B.app("shRow('exciter').set(2); 0"); await P.waitForTimeout(700);
      assert.equal(await P.locator('#vShape').isVisible(), false); if (touch) assert.ok(await P.locator('#wave').isVisible());
      await B.app("shRow('exciter').set(0); 0"); await P.waitForTimeout(700);
      assert.ok(await P.locator('#vShape').isVisible());
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });

for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: every Layers handle drags its own slider (ms and bars + lines), one Undo each; the drawn line is the render's`, { skip, timeout: 600000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const drag = async (id, dx, dy) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 8; i++){ await tch('touchMove', a.x + dx * i / 8, a.y + dy * i / 8); await P.waitForTimeout(30); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y + dy, { steps: 8 }); await P.mouse.up(); }
      await P.waitForTimeout(700); };
    const state = () => B.app('JSON.parse(JSON.stringify(V().layers.map(L => { const o = {...L}; delete o.sample; return o; })))');
    const check = async (label, cases) => {
      assert.equal(await P.locator('#shPlot .shhit:visible').count(), cases.length, label);
      for (const [id, dx, dy, keys] of cases){
        const p0 = await state(); await drag(id, dx, dy); const p1 = await state(), i = await B.app('V().sel');
        assert.deepEqual(p1.map((L, n) => Object.keys(L).filter(k => L[k] !== p0[n][k]).map(k => n + '.' + k)).flat().sort(), keys.map(k => i + '.' + k).sort(), `${label} ${id}`);
        await B.app('undoStep(-1); 0'); await P.waitForTimeout(600);
        assert.deepEqual(await state(), p0, `one Undo: ${label} ${id}`);
      }
    };
    try {
      await B.app("kit.voices[cur] = mkVoice('x', [{type:'sine', atk:40, hold:60, dec:300, level:1}, {type:'sine', atk:20, dec:200, sus:0.6, rel:300, mode:'ADSR', level:1}], {gate:500, tune:36}); kit.voices[cur].layers[1].on = false; afterVoiceSwap(); 0"); await P.waitForTimeout(1500);
      await check('AHD', [['at', 30, 0, ['atk']], ['hd', 30, 0, ['hold']], ['lk', 40, 0, ['dec']]]);
      // the drawn line against the render (one layer on, a sine three octaves up: the peak of each 10 ms is the envelope)
      const worst = () => B.app(`(() => { const sr = 48000, d = renderVoice(V(), sr), G = shGeo, L = G.tone, lv = V().layers[V().sel].level ** 2;
        const line = ms => { const x = G.x0 + Math.sqrt(ms / G.T) * (G.x1 - G.x0); let i = 1; while (i < L.length - 1 && L[i][0] < x) i++; const a = L[i - 1], b = L[i];
          return (G.base - (b[0] > a[0] ? a[1] + (b[1] - a[1]) * Math.max(0, Math.min(1, (x - a[0]) / (b[0] - a[0]))) : b[1])) / G.amp; };
        let most = 0; for (let t = 15; t + 5 < d.length / sr * 1000; t += 10){ let pk = 0, want = 0; for (let i = Math.round((t - 5) * sr / 1000); i < Math.round((t + 5) * sr / 1000); i++){ pk = Math.max(pk, Math.abs(d[i])); want = Math.max(want, line(i / sr * 1000)); }
          most = Math.max(most, Math.abs(pk / lv - want)); } return most; })()`);
      assert.ok(await worst() < 0.08, 'AHD against the render: ' + await worst());
      await B.app('V().sel = 1; V().layers[0].on = false; V().layers[1].on = true; refreshLayer(); changed(); 0'); await P.waitForTimeout(1200);
      assert.equal(await P.locator('#shLegInkT').textContent(), 'layer 2');
      await check('ADSR', [['at', 30, 0, ['atk']], ['lk', -20, 20, ['dec', 'sus']], ['rl', -30, 0, ['rel']]]);
      assert.ok(await worst() < 0.08, 'ADSR against the render: ' + await worst());
      await B.app("V().layers[1].aU = 'l'; Object.assign(V().layers[1], {atkL:2, holdL:0, decL:4, relL:4}); refreshLayer(); changed(); 0"); await P.waitForTimeout(1200);
      await check('lines', [['at', 80, 0, ['atk', 'atkL']], ['lk', -20, 20, ['dec', 'decL', 'sus']], ['rl', -30, 0, ['rel', 'relL']]]);
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });

// a Held pad: note off at a fixed place, an example, with the Release on its own axis: whatever the pad's length, it can be steered
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: a Held Layers pad: note off as an example; every handle reaches both ends and Release is fine at 150 ms, for notes of 0.3, 6 and 30 s`, { skip, timeout: 300000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const drag = async (id, dx) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 8; i++){ await tch('touchMove', a.x + dx * i / 8, a.y); await P.waitForTimeout(30); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y, { steps: 8 }); await P.mouse.up(); }
      await P.waitForTimeout(700); };
    const L = () => B.app('(() => { const L = V().layers[0]; return {atk:L.atk, dec:L.dec, rel:L.rel}; })()'), G = () => B.app('(() => { const G = shGeo; return {off:(G.off - G.x0) / (G.x1 - G.x0), x0:G.x0, x1:G.x1, offx:G.off, T:G.T, dT:G.dT, dW:G.dW}; })()');
    try {
      await B.app("kit.voices[cur] = mkVoice('x', [{type:'sine', mode:'ADSR', atk:20, dec:200, sus:0.6, rel:150, level:1}], {gate:100, len:1.5}); kit.held = Array.from({length:kit.voices.length}, () => false); syncHeld(); afterVoiceSwap(); changed(); 0"); await P.waitForTimeout(1200);
      let g = await G(); assert.ok(typeof g.T === 'number' && Math.abs(g.off - Math.sqrt(100 / g.T)) < 1e-6, 'one-shot: one axis, the Gate ' + JSON.stringify(g)); assert.match(await P.locator('#shSvg').getAttribute('aria-label'), /note off at the pad’s Gate/);
      for (const len of [0.3, 6, 30]){
        await B.app(`kit.held[cur] = true; V().len = ${len}; Object.assign(V().layers[0], {atk:20, dec:200, rel:150}); refreshLayer(); changed(); 0`); await P.waitForTimeout(1200);
        g = await G(); assert.ok(Math.abs(g.off - 0.66) < 1e-6 && Math.abs(g.dW - (g.offx - g.x0)) < 1e-6 && g.dT === g.T[0], `${len} s: note off at 66%, the dot ends there`);
        assert.match(await P.locator('#shSvg').getAttribute('aria-label'), /note off shown as an example/);
        // Release per pixel at 150 ms, on its own axis
        const per = await B.app("(() => { const k = shGeo.handles.find(q => q.id === 'rl'), s = k.seg, u = (k.tx - s.x0) / s.w; return (s.T * (u + 1 / s.w) ** 2 - s.T * u * u) / (s.T * u * u); })()");
        assert.ok(per <= 0.1, `${len} s: Release moves ${per} per px`);
        for (const [id, key] of [['at', 'atk'], ['lk', 'dec'], ['rl', 'rel']]){
          // to the start of its axis: the shortest; to its end: all the room there is (at least twice as long)
          const set = () => B.app(`Object.assign(V().layers[0], {atk:20, dec:200, rel:150}); refreshLayer(); changed(); 0`);
          await set(); await P.waitForTimeout(500); await drag(id, -900); const lo = (await L())[key];
          await set(); await P.waitForTimeout(500); const was = (await L())[key]; await drag(id, 900); const hi = (await L())[key];
          assert.ok(lo <= 1.5 && hi >= 2 * was, `${len} s ${key}: ${lo} .. ${was} .. ${hi}`);
        }
      }
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });

// a Layers pad that plays a sample keeps the unfolded phone's waveform (tap to play, length and peak, its dot); a computer shows both
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: a sample on a Layers pad: ${touch ? 'the waveform, not the Shape' : 'waveform and Shape'}; loading one and turning its layer off switch it`, { skip, timeout: 180000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page;
    const shows = async (shape, label) => { await P.waitForTimeout(900);
      assert.equal(await P.locator('#vShape').isVisible(), shape, 'Shape: ' + label);
      assert.equal(await P.locator('#wave').isVisible(), !touch || !shape, 'waveform: ' + label); };
    try {
      await B.app("kit.voices[cur] = mkVoice('x', [{type:'sine'}]); afterVoiceSwap(); changed(); 0");
      await shows(true, 'no sample');
      await B.app("(() => { const d = new Float32Array(12000).map((_, i) => Math.sin(i / 20) * 0.6); assignSample(cur, d, 48000, 'beep'); })(); 0");
      await shows(!touch, 'a sample loaded');
      if (touch) assert.match(await P.locator('#wMeta').textContent(), /peak .*to play/);
      await B.app("window.smpLi = V().sel; V().layers[smpLi].on = false; changed(); refreshAll(); 0");
      await shows(true, 'its layer off');
      await B.app("V().layers[smpLi].on = true; changed(); refreshAll(); 0");
      await shows(!touch, 'on again');
      // another layer picked: the pad still plays the sample
      await B.app("V().sel = smpLi ? 0 : 1; refreshAll(); 0");
      await shows(!touch, 'another layer picked');
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });

test('the second line reads in every skin: its ink edge is 3 : 1 on the panel; an envelope\'s is dashed', { skip, timeout: 180000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    const ids = await B.app('SKINS.map(k => k.id)'), bad = [];
    for (const eng of ['tone', 'acid']){
      await B.app(`setEngine('${eng}'); changed(cur, true); refreshAll(); 0`); await P.waitForTimeout(900);
      for (const id of ids){
        await B.app(`applySkin('${id}'); shapeSoon(); 0`); await P.waitForTimeout(250);
        const [r, dash] = await B.app(`(() => { const lum = c => rgbOf(c).reduce((t, v, i) => { const x = v / 255; return t + [.2126, .7152, .0722][i] * (x <= .04045 ? x / 12.92 : Math.pow((x + .055) / 1.055, 2.4)); }, 0);
          const e = document.querySelector('#shSvg .sh-edge'), a = lum(getComputedStyle(e).stroke), b = lum(getComputedStyle($('vShape')).backgroundColor);
          return [(Math.max(a, b) + .05) / (Math.min(a, b) + .05), getComputedStyle(document.querySelector('#shSvg .sh-pitch')).strokeDasharray]; })()`);
        if (!(r >= 3)) bad.push(id + ' ' + r.toFixed(2));
        assert.equal(dash !== 'none', eng === 'acid', id + ' ' + eng + ' ' + dash);
      }
    }
    assert.deepEqual(bad, []); assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

// (one page a size: the picker, then one drag of every square build 907 added)
for (const [vw, vh, touch] of [[1440, 900, false], [843, 543, true]])
  test(`${vw}x${vh}: the part picker and every build 907 square`, { skip, timeout: 600000 }, async () => {
    const B = await open(vw, vh, touch, touch ? flat : null), P = B.page, cdp = touch && await P.context().newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    const settle = () => P.waitForTimeout(500);
    const drag = async (id, dx, dy) => { const a = await handle(B, id);
      if (touch){ await tch('touchStart', a.x, a.y); for (let i = 1; i <= 6; i++){ await tch('touchMove', a.x + dx * i / 6, a.y + dy * i / 6); await P.waitForTimeout(20); } await tch('touchEnd'); }
      else { await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y + dy, { steps: 6 }); await P.mouse.up(); }
      await settle(); };
    const set = async (eng, o = {}) => { await B.app(`setEngine('${eng}'); XEV(); V().${eng} = Object.assign(XENG.${eng}.d(), ${JSON.stringify(o)}); delete shPart[cur]; changed(cur, true); refreshAll(); 0`); await P.waitForTimeout(900); };
    const state = eng => B.app(`JSON.parse(JSON.stringify(V().${eng}))`), name = () => P.locator('#shName').textContent();
    const rects = () => P.evaluate(() => ['shPrev', 'shName', 'shNext', 'shPlot'].map(id => { const r = document.getElementById(id).getBoundingClientRect(); return [r.x, r.y, r.width, r.height].map(Math.round); }));
    try {
      // a kit's picker is its Drum row
      await set('pstrike');
      assert.equal(await name(), 'Kick'); const at = await rects();
      for (const r of at.slice(0, 3)) assert.ok(r[3] >= (touch ? 40 : 24), 'size ' + r);
      assert.ok(at[0][1] + at[0][3] <= at[3][1] + 1 && at[3][3] >= (touch ? 70 : 170), 'the head line is above the picture: ' + at);
      await P.locator('#shNext').click(); await settle();
      assert.equal(await name(), 'Snare'); assert.equal((await state('pstrike')).kd, 1); assert.deepEqual(await rects(), at, 'nothing moved');
      await B.app('undoStep(-1); 0'); await settle(); assert.equal(await name(), 'Kick', 'one Undo');
      await P.locator('#shPrev').focus(); await P.keyboard.press('Enter'); await settle(); assert.equal(await name(), 'Cymbal', 'by keyboard, and round the end');
      assert.match(await P.locator('#shName').getAttribute('aria-label'), /Cymbal: choose the drum/);
      await P.locator('#shName').click(); await P.getByRole('button', { name: 'Rim', exact: true }).click(); await settle(); assert.equal((await state('pstrike')).kd, 2);
      // the Drum slider moves the picker
      await B.app("shRow('kd').set(5); 0"); await settle(); assert.equal(await name(), 'Closed Hat');
      // a part with no line keeps the picker
      await set('pboing', { kd: 1 }); assert.equal(await P.locator('#shPlot .shhit:visible').count(), 0); assert.match(await P.locator('#shSvg').textContent(), /do not follow Decay/); assert.ok(await P.locator('#shNext').isVisible());
      // Phase: the view's own, per pad, saved nowhere, and auditioning leaves it
      await set('pphase'); const before = await state('pphase');
      await P.locator('#shNext').click(); await settle(); assert.equal(await name(), 'Operator 2'); assert.deepEqual(await state('pphase'), before);
      await B.app('audition(cur); 0'); await settle(); assert.equal(await name(), 'Operator 2');
      // the part changes under a press: the drag ends
      { const a = await handle(B, 'lk'); await P.mouse.move(a.x, a.y); await P.mouse.down(); await B.app('shPart[cur] = 2; shapeSoon(); 0'); await settle(); await P.mouse.move(a.x + 60, a.y, { steps: 4 }); await P.mouse.up(); await settle();
        assert.deepEqual(await state('pphase'), before, 'nothing written to another part'); }
      // a switch that changes which slider a square writes ends the drag
      for (const [eng, o, part, row, val] of [['lxhat', { p60: 30, p61: 60 }, 0, 'open', 1], ['pphase', {}, 2, 'engine', 5]]){
        await set(eng, o); if (part){ await B.app(`shPart[cur] = ${part}; shapeSoon(); 0`); await settle(); }
        const a = await handle(B, 'lk'); await P.mouse.move(a.x, a.y); await P.mouse.down(); await B.app(`shRow('${row}').set(${val}); 0`); await settle();
        const p0 = await state(eng); await P.mouse.move(a.x - 60, a.y, { steps: 4 }); await P.mouse.up(); await settle();
        assert.deepEqual(await state(eng), p0, `${eng}: nothing written after ${row} changed`);
      }
      // another song opened: the shown operator starts again
      await set('pphase'); await P.locator('#shNext').click(); await settle();
      await B.app('setSong(demoSong()); 0'); await settle(); assert.equal(await B.app('shPart.length'), 0);
      const CASES = [
        ['pstrike', {}, 0, [['lk', 60, 0, ['kick_decay']]]], ['pboing', {}, 0, [['lk', 60, 0, ['kick_decay']]]], ['px0x', {}, 0, [['lk', 60, 0, ['bd_decay']]]],
        ['pkit', {}, 0, [['lk', 60, 0, ['kick_decay']]]], ['plife', {}, 0, [['lk', 60, 0, ['t1_decay']]]],
        ['pphase', {}, 3, [['at', 0, 30, ['op4_level']], ['lk', 0, 30, ['op4_sustain']], ['lk', -50, 0, ['op4_decay']], ['rl', -30, 0, ['op4_release']]]],
        ['pphase', { engine: 5 }, 2, [['at', 40, 0, ['pd_attack']], ['at', 0, 30, ['pd_dcw1']], ['lk', -50, 0, ['pd_decay']], ['rl', -30, 0, ['pd_release']]]],
        ...LX.map(e => { const k = { lxdrum: ['p49', 'p50', 'p62'], lxsnare: ['p55', 'p56', 'p65'], lxcym: ['p57', 'p58', 'p66'], lxhat: ['p59', 'p60', 'p67'] }[e];
          return [e, { [k[0]]: 30, [k[1]]: 50, [k[2]]: 60 }, 0, [['at', 40, 0, [k[0]]], ['lk', 40, 0, [k[1]]], ['hd', 0, -30, [k[2]]]]]; })];
      for (const [eng, o, part, cases] of CASES){
        await set(eng, o); if (part){ await B.app(`shPart[cur] = ${part}; shapeSoon(); 0`); await settle(); }
        for (const [id, dx, dy, keys] of cases){
          const p0 = await state(eng); await drag(id, dx, dy); const p1 = await state(eng);
          assert.deepEqual(Object.keys(p1).filter(k => p1[k] !== p0[k]).sort(), keys, `${eng} ${id}: ${keys.map(k => k + ' ' + p0[k] + ' -> ' + p1[k])}`);
          await B.app('undoStep(-1); 0'); await settle(); assert.deepEqual(await state(eng), p0, `one Undo: ${eng} ${id}`);
        }
      }
      assert.deepEqual(B.errs(), []);
    } finally { await B.close(); }
  });
