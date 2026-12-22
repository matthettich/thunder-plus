// EFFECT EDITS DURING A NATIVE PLAY (owner, 5 Dec: "I don't think some fx are taking effect until play and stop. I had a cut on a track and heard no difference until I stopped").
// What the page sends to the engine while it plays, case by case, against a FAKE thunderCore that records every message (no browser, a fake clock).
// The song's effects are planned by the core at PLAY only (live.h: PlayPlan); a whole song.load while playing swaps the notes (SeqSession::publish) and NEVER re-plans an effect,
// so an effect edit that is not an fx.plan / fx.set / fx.values is not heard until the next PLAY.
// ROOT CAUSE pinned here: the page's host.fxSlot returned {kind:'mod', v:[]} for every MODFX track effect (CUT = "Low and high cut", Compressor (classic), ...),
// because TFX[k].map(f) of a MODFX effect is an OBJECT keyed by parameter name, and Array.from(object) is []. The client then had no value list and sent nothing for the knob.
// The real fxSlot text is cut out of index.html and run here with a TFX shaped as the page builds it (map returns an object); an opt-in real-page run (TP_BROWSER_TESTS=1) checks every real MODFX effect.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), INDEX = H.read('index.html');

function clock() {
  let now = 1000, id = 0; const T = new Map();
  const add = (fn, ms, every) => { const k = ++id; T.set(k, { fn, at: now + Math.max(0, ms | 0), every: every ? Math.max(1, ms | 0) : 0 }); return k; };
  return {
    now: () => now, setTimeout: (fn, ms) => add(fn, ms, false), clearTimeout: k => T.delete(k), setInterval: (fn, ms) => add(fn, ms, true), clearInterval: k => T.delete(k),
    async advance(ms) { const end = now + ms; for (;;) { let best = null; for (const [k, t] of T) if (t.at <= end && (!best || t.at < best[1].at)) best = [k, t]; if (!best) break; now = Math.max(now, best[1].at); const [k, t] = best; if (t.every) t.at = now + t.every; else T.delete(k); t.fn(); await Promise.resolve(); } now = end; await Promise.resolve(); },
  };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

// ---- the page's own fxSlot (host hook), cut out of index.html and run against a TFX shaped like the page's -------------------------------------
const m = INDEX.match(/\n  fxSlot:\(f, sr, bpm\) => \{[\s\S]*?return \{kind:'fx', p\}; \},/);
assert.ok(m, 'fxSlot moved in index.html (the ncSongHost hook)');
const u8 = v => Math.max(0, Math.min(255, v | 0)) / 255;
// MODFX "cut" as the page builds it (index.html "The MODFX effects as track effects"): map(f) is an OBJECT keyed by the module's parameter names, in the table's order
const MODCUT = { low: ['low', 2, 20, 2000], high: ['high', 2, 1000, 20000], slope: ['slope', 0] };   // the real CUT table: low, high, slope
const TFX = {
  cut: { mod: 'cut', ps: [{ k: 'low' }, { k: 'high' }, { k: 'slope' }], map: f => { const o = {}; for (const p in MODCUT) { const c = MODCUT[p]; o[p] = c[1] === 2 ? c[2] * Math.pow(c[3] / c[2], u8(f[c[0]])) : f[c[0]]; } return o; } },
  // SPRING has a parameter NAMED length: a value list must not be mistaken for an array because of it (its own fixture, not CUT's)
  spring: { mod: 'spring', ps: [{ k: 'decay' }, { k: 'length' }], map: f => ({ decay: f.decay / 255, length: f.length / 255 }) },
  delay: { map: f => [f.time, f.fb] },
  pcomp: { pump: 'comp' },
};
const ctx = vm.createContext({ TFX, Object, Array, Math, pumpSync: () => {}, pumpPv: () => [0.1, 0.2] });
const pageFxSlot = vm.runInContext('({' + m[0].replace(/,\s*$/, '') + '})', ctx).fxSlot;

const mkS = () => ({ name: 'Night', bpm: 120, song: [], master: 255, mout: 255, limiter: true, mst: { on: true, lim: { on: true } },
  mix: Array.from({ length: 32 }, () => ({ vol: 224, trim: 128, pan: 128, mute: false, solo: false })),
  tfx: Array.from({ length: 32 }, () => [null, null, null, null]), mfx: [null, null, null, null], chainPatch: null });
const cutFx = (low = 40, high = 255, slope = 1) => ({ type: 'cut', on: true, low, high, slope });
function rig({ caps = { nativeAudio: true, fxValues: true }, fxvReply = null, verdictFor = null } = {}) {
  const ck = clock(), sent = [], asked = [], handlers = {}; let loads = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: ck.setTimeout, clearTimeout: ck.clearTimeout, setInterval: ck.setInterval, clearInterval: ck.clearInterval };
  sb.window = sb;
  const tc = {
    host: 'android', send: x => { sent.push(JSON.parse(JSON.stringify(x))); },
    ask: x => { asked.push(JSON.parse(JSON.stringify(x)));
      if (x.t === 'hello') return Promise.resolve({ t: 'reply', v: 1, core: 'r1', caps, sr: 48000, outLat: 480, host: 'android' });
      if (x.t === 'song.load') return Promise.resolve(Object.assign({ t: 'reply', rev: x.rev, ok: true, reasons: [], warn: [] }, verdictFor ? verdictFor(++loads) : {}));
      if (x.t === 'fx.values') return Promise.resolve(fxvReply ? fxvReply(x) : { ok: true });
      return Promise.resolve({}); },
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); },
  };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  let S = mkS(), ver = 1; const tp = { on: false }, toasts = [];
  const host = { S: () => S, songVer: () => ver, aset: { core: 'native' }, toast: t => toasts.push(t), tpLog: () => {}, pbLog: () => {}, now: () => ck.now(),
    prerender: () => {}, build: () => 759, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep: () => {},
    begin: (mode, o) => { tp.on = true; return o || {}; }, fallback: () => { tp.on = false; }, stopped: () => { tp.on = false; },
    fxSlot: pageFxSlot, pdc: () => 1, chainMods: () => ({}) };
  const NC = sb.__thunderClient, emit = (t, x) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, x))), beat = () => emit('clock', { f: 0, sr: 48000 });
  return { sb, NC, host, ck, sent, asked, toasts, emit, beat, get S() { return S; }, set S(v) { S = v; },
    msgs: (...t) => sent.concat(asked.filter(x => x.t === 'fx.values')).filter(x => t.includes(x.t)),   // (fx.values is an ask: its reply tells a refusal)
    songLoads: () => asked.filter(x => x.t === 'song.load'), clear() { sent.length = 0; asked.length = 0; },
    edit(fn) { fn(S); ver++; NC.edit(); } };   // an edit as the page makes it: change S, then saveSong() = bump + NC.edit()
}
async function playingWith(S0, opts) {
  const r = rig(opts); r.S = Object.assign(mkS(), S0); await r.NC.attach(r.host); r.beat(); await r.ck.advance(300);
  r.NC.start('song', { row: 0 }); await r.ck.advance(50); await flush(); await r.ck.advance(50); r.beat(); r.clear(); return r;
}
const withTfx = (t, A) => ({ tfx: Array.from({ length: 32 }, (_, i) => i === t ? A : [null, null, null, null]) });
const small = r => r.msgs('mix.set', 'fx.plan', 'fx.set', 'fx.values', 'master.config', 'pdc.set', 'chain.edit');

// ---- the page's hook -----------------------------------------------------------------------------------------------------------------------
test('host.fxSlot for a MODFX effect (CUT) carries its value list in the table\'s order: one finite number per control (the page\'s map() is an object, not an array)', () => {
  const i = pageFxSlot(cutFx(40, 255, 2), 48000, 120);
  assert.equal(i.kind, 'mod'); assert.ok(Array.isArray(i.v), 'a list'); assert.equal(i.v.length, 3, 'low, high, slope: the planned count of the core (n = the effect\'s control count)');
  assert.ok(i.v.every(Number.isFinite)); assert.equal(i.v[2], 2); assert.ok(Math.abs(i.v[0] - 20 * Math.pow(100, 40 / 255)) < 1e-9, 'low is the mapped Hz, first');
});

test('host.fxSlot for a MODFX effect with a parameter NAMED length (SPRING): the list is still its two values, not []', () => {
  const i = pageFxSlot({ type: 'spring', on: true, decay: 255, length: 51 }, 48000, 120);
  assert.deepEqual(i.v, [1, 0.2]);
});
test('a late fx.values refusal for a slot whose effect was REPLACED does not mark the new effect: its knobs still go live', async () => {
  let late = null;
  const r = await playingWith(withTfx(3, [cutFx(40), null, null, null]), { fxvReply: x => (x.kind === 'mod' && !late ? (late = new Promise(res => { r.lateRefuse = () => res({ ok: false, error: 'rc -1' }); })) : { ok: true }) });
  r.edit(S => { S.tfx[3][0].low = 120; }); await r.ck.advance(16);                      // an fx.values for slot 0 is out, unanswered
  r.edit(S => { S.tfx[3][0] = { type: 'spring', on: true, decay: 100, length: 100 }; }); await r.ck.advance(16);   // another effect in the slot: a new plan
  assert.equal(r.msgs('fx.plan').length, 1);
  r.lateRefuse(); await flush();                                                       // the refusal for the OLD plan arrives now
  r.clear(); r.edit(S => { S.tfx[3][0].decay = 150; }); await r.ck.advance(16);
  assert.equal(r.msgs('fx.values').length, 1, 'the new effect\'s knob is sent: the old refusal is ignored');
});

// ---- (a) a track effect edited during PLAY on the native engine ------------------------------------------------------------------------------------
test('(a) a CUT knob moved during PLAY reaches the engine at once as fx.values (caps.fxValues): the whole value list of that slot, no fx.plan', async () => {
  const r = await playingWith(withTfx(3, [cutFx(40), null, null, null]));
  r.edit(S => { S.tfx[3][0].low = 120; }); await r.ck.advance(16);
  const v = r.msgs('fx.values'); assert.equal(v.length, 1, 'sent: ' + JSON.stringify(small(r).map(x => x.t))); assert.equal(v[0].tr, 3); assert.equal(v[0].slot, 0); assert.equal(v[0].kind, 'mod'); assert.equal(v[0].v.length, 3);
  assert.ok(Math.abs(v[0].v[0] - 20 * Math.pow(100, 120 / 255)) < 1e-9); assert.equal(r.msgs('fx.plan').length, 0);
});
test('(a) an effect ADDED to a track during PLAY is an fx.plan at once (16 ms), carrying the slot list and the tempo; the song follows 250 ms later and never replans it', async () => {
  const r = await playingWith(withTfx(3, [null, null, null, null]));
  r.edit(S => { S.tfx[3][0] = cutFx(40); }); await r.ck.advance(16);
  const p = r.msgs('fx.plan'); assert.equal(p.length, 1); assert.equal(p[0].tr, 3); assert.equal(p[0].bpm, 120); assert.equal(p[0].slots[0].type, 'cut'); assert.equal(r.songLoads().length, 0, 'not yet');
  await r.ck.advance(260); assert.equal(r.songLoads().length, 1);
});
test('(a) type change in a slot, bypass (on / off) and removal: each an fx.plan at once; a plain effect\'s knob is fx.set', async () => {
  const r = await playingWith(withTfx(2, [cutFx(40), { type: 'delay', on: true, time: 0.25, fb: 0.4 }, null, null]));
  r.edit(S => { S.tfx[2][0].on = false; }); await r.ck.advance(16); assert.deepEqual(small(r).map(x => x.t), ['fx.plan'], 'bypass');
  r.clear(); r.edit(S => { S.tfx[2][0] = { type: 'delay', on: true, time: 1, fb: 0.1 }; }); await r.ck.advance(16); assert.deepEqual(small(r).map(x => x.t), ['fx.plan'], 'type change');
  r.clear(); r.edit(S => { S.tfx[2][1].fb = 0.9; }); await r.ck.advance(16); assert.deepEqual(small(r).map(x => x.t), ['fx.set'], 'knob of a plain effect');
  r.clear(); r.edit(S => { S.tfx[2][1] = null; }); await r.ck.advance(16); assert.deepEqual(small(r).map(x => x.t), ['fx.plan'], 'removal');
});
test('(a) a knob on a CUT slot just added in the same PLAY goes as fx.values once the plan is the baseline; changed again in the same tick as the add, the plan carries it', async () => {
  const r = await playingWith(withTfx(3, [null, null, null, null]));
  r.edit(S => { S.tfx[3][0] = cutFx(40); }); await r.ck.advance(16); r.clear();
  r.edit(S => { S.tfx[3][0].high = 100; }); await r.ck.advance(16); assert.equal(r.msgs('fx.values').length, 1); assert.equal(r.msgs('fx.plan').length, 0);
});
test('(a) the master track\'s CUT (track 32) works the same', async () => {
  const r = await playingWith({ mfx: [cutFx(40), null, null, null] });
  r.edit(S => { S.mfx[0].slope = 2; }); await r.ck.advance(16); assert.equal(r.msgs('fx.values').length, 1); assert.equal(r.msgs('fx.values')[0].tr, 32);
});
test('(a) without caps.fxValues (a shell that does not take it) a CUT knob is only the song: heard after the next PLAY (documented limit, not a page fault)', async () => {
  const r = await playingWith(withTfx(3, [cutFx(40), null, null, null]), { caps: { nativeAudio: true } });
  r.edit(S => { S.tfx[3][0].low = 120; }); await r.ck.advance(16); assert.equal(small(r).length, 0); await r.ck.advance(260); assert.equal(r.songLoads().length, 1);
});
test('(a) a refusal of fx.values or fx.plan by the shell is silent: no toast, no retry (the knob waits for the next PLAY) [pins today\'s behaviour]', async () => {
  const r = await playingWith(withTfx(3, [cutFx(40), null, null, null]), { fxvReply: () => ({ ok: false, error: 'rc -1' }) });
  r.edit(S => { S.tfx[3][0].low = 120; }); await r.ck.advance(16); await flush(); r.edit(S => { S.tfx[3][0].low = 130; }); await r.ck.advance(16); await flush();
  assert.equal(r.msgs('fx.values').length, 1, 'not sent again for that slot'); assert.equal(r.toasts.length, 0);
});

// ---- (b) a tracker command typed into a pattern during PLAY ---------------------------------------------------------------------------------
test('(b) a CUT / RES command typed into a phrase during PLAY: no small message exists for notes; the whole song.load goes within 20 ms of the first edit (build 814; was 250 ms after the last), then one more after the 120 ms gap, which the engine adopts at the next quantum (SeqSession::publish)', async () => {
  const r = await playingWith({});
  r.edit(S => { S.song[0] = [1]; }); await r.ck.advance(100); assert.equal(r.songLoads().length, 1, 'the first edit of a quiet spell: the whole song at once'); r.edit(S => { S.song[1] = [2]; });
  assert.equal(small(r).length, 0, 'phrase edits have no live op'); assert.equal(r.songLoads().length, 1, 'the second one waits for the rest of the 120 ms gap');
  await r.ck.advance(60); assert.equal(r.songLoads().length, 2, 'then the newest song, once'); assert.equal(r.songLoads()[1].S.song[1][0], 2);
});
test('(b) a refused song (too big, ...) while playing: the old one plays on and the page says so', async () => {
  const r = await playingWith({}, { verdictFor: n => (n >= 2 ? { ok: false, reasons: ['too big'] } : {}) });
  r.edit(S => { S.song[0] = [1]; }); await r.ck.advance(300); await flush(); assert.ok(r.toasts.some(t => /can.t play live/.test(t)), r.toasts.join('|'));
});

// ---- the real page (opt-in) ----------------------------------------------------------------------------------------------------------------
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: every MODFX track effect gives host.fxSlot a value list of exactly its control count, all finite (so fx.values has something to send), and a pump effect still does', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1600, height: 1000 });
  try {
    await B.page.waitForTimeout(800);
    const r = JSON.parse(await app(B.page, `JSON.stringify((() => { const h = ncSongHost(), bad = [], n = {mod: 0, pump: 0, fx: 0};
      for (const k of Object.keys(TFX)) { const T = TFX[k]; if (!T.mod && !T.pump && !T.map) continue; let i; try { i = h.fxSlot(freshTfx(k), 48000, 120); } catch (e) { bad.push(k + ': threw ' + e); continue; }
        if (!i) { bad.push(k + ': null'); continue; } n[i.kind]++;
        if (i.kind === 'mod' && !(Array.isArray(i.v) && i.v.length === T.ps.length && i.v.every(Number.isFinite))) bad.push(k + ': mod list ' + JSON.stringify(i.v) + ' for ' + T.ps.length + ' controls');
        if (i.kind === 'pump' && !(Array.isArray(i.v) && i.v.length)) bad.push(k + ': pump list empty'); }
      return {bad, n}; })())`));
    assert.deepEqual(r.bad, [], r.bad.join('\n')); assert.ok(r.n.mod >= 10, 'the MODFX effects were checked: ' + JSON.stringify(r.n));
  } finally { await B.close(); }
});
