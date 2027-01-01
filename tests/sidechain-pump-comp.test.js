// SIDECHAIN INTO THE TRACK-SLOT COMPRESSORS (1 Jan; owner: "unsure if sidechain is working correctly using pump compressor"). A held
// tone on track 2 through an FX slot keyed by short kicks on track 1, rendered through pass() (the offline path of RENDER SONG, the same
// player and effect nodes as live). The levels are measured; the numbers are printed with --test-reporter=spec.
// How pump COMP is wired: SC SOURCE must be External AND SC FROM must name the key; either one alone does nothing.
// Also the SEND route's render fix: a Sidechain Out on a track the pass does not hear (muted, another stem) still keys. Real page:
// opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: a render builds the chain nodes of unheard tracks when something listens to a Send', () => {
  assert.match(src, /const senders = listens\.length && sckHasSend\(listens\)/);
  assert.match(src, /for \(const t of senders\) pl\.routeTrack\(t, \[\], ok\)/);
});

// Page-side helpers, evaluated in the app's own script scope (?seqtest=1).
const PAGE = `(() => {
  const SR = 48000, NOTE = (t, tr) => ({type:'note', t, track:tr, poly:false, col:0, pad:tr, rate:1, gain:1, pan:128, ofs:0, rev:false, cut:null, rel:null, slide:null, vk:null, tw:null, slc:null, fdi:0, trm:0, apn:0, wob:null, acc:false, arp:null, bend:null, vib:null, ii:0, mn:60, vel:1, tick:0.0104, vc:-1});
  const H = window.__sc = {};
  H.bufs = () => {
    const kick = new AudioBuffer({length:SR * 0.08, sampleRate:SR}), tone = new AudioBuffer({length:SR * 12, sampleRate:SR});
    const k = kick.getChannelData(0); for (let i = 0; i < k.length; i++) k[i] = 0.9 * Math.sin(2 * Math.PI * 80 * i / SR) * Math.min(1, (k.length - i) / 480);
    const s = tone.getChannelData(0); for (let i = 0; i < s.length; i++) s[i] = 0.25 * Math.sin(2 * Math.PI * 440 * i / SR);
    return pad => pad === H.kickPad ? kick : tone;
  };
  H.setup = (o = {}) => {
    const kt = o.kt ?? 0, bt = o.bt ?? 1;
    for (const r of S.song) r.fill(-1);
    for (let t = 0; t < NT; t++){ S.tfx[t] = freshFxSlots(); Object.assign(S.mix[t], {vol:200, trim:128, pan:128, mute:false, solo:false, chn:false}); }
    S.mfx = freshFxSlots(); S.limiter = false; if (S.mst) S.mst.on = false; S.chainPatch = null;
    H.kickPad = kt;
    let f;
    if (o.fx === 'compressor'){ f = freshTfx('compressor'); Object.assign(f, o.set || {}); }
    else { f = freshTfx('pcomp'); Object.assign(f.pump, {sc_source:o.ext ?? 1, threshold:-32, ratio:8, knee:0, attack:1, release:60, range:60}, o.set || {}); pumpBytes(f); }
    f.sck = o.sck ?? (9 + kt);
    S.tfx[bt][o.slot || 0] = f;
    if (o.mix) for (const t in o.mix) Object.assign(S.mix[t], o.mix[t]);
    H.kt = kt; H.bt = bt;
    return f;
  };
  H.events = (o = {}) => { const ev = [NOTE(0, H.bt)]; if (!o.noKick) for (let i = 0; i < 6; i++) ev.push(NOTE(0.5 + i * 0.5, H.kt)); return ev; };
  const rms = (d, a, b) => { let s = 0; const i0 = Math.round(a * SR), i1 = Math.round(b * SR); for (let i = i0; i < i1; i++) s += d[i] * d[i]; return Math.sqrt(s / (i1 - i0)); };
  const db = v => 20 * Math.log10(v + 1e-12);
  H.measure = d => { let hit = 0, gap = 0; for (let i = 1; i < 6; i++){ const k = 0.5 + i * 0.5; hit += db(rms(d, k + 0.015, k + 0.07)); gap += db(rms(d, k + 0.40, k + 0.47)); } const r = x => Math.round(x * 10) / 10; return {duck:r((gap - hit) / 5), hit:r(hit / 5), gap:r(gap / 5), pre:r(db(rms(d, 0.2, 0.45)))}; };
  H.render = async (o = {}) => {
    const keep = new Set(o.keep || [H.bt]);
    const r = await pass(H.events(o), keep, SR * 3.6, SR, H.bufs(), false, false);
    return H.measure(r[0]);
  };
})()
;(() => {
  const H = window.__sc;
  // SEND route: track kt's chain = Track In -> Chain Out and -> Sidechain Out (Send 1); the bass's COMP keyed by SEND 1
  H.send = () => {
    H.setup({sck:1});
    S.chainPatch = {format:'chains.patch', version:1, modules:[{id:'i1', type:'trackIn', params:{track:1}}, {id:'o1', type:'chainOut', params:{track:1, level:1}}, {id:'so', type:'scout', params:{snd:1, level:1}}],
      cables:[{from:['i1','out'], to:['o1','in']}, {from:['i1','out'], to:['so','in']}]};
    S.mix[H.kt].chn = true;
  };
})()
`;

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;

test('real page: pump COMP and the classic compressor keyed by another track duck the tone', { skip, timeout: 300000 }, async t => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs'), B = await m.boot({});
  try {
    await m.app(B.page, PAGE);
    const run = code => m.app(B.page, `(async () => { ${code} })()`);
    // [what, page code, ducks?]  ducks: the level just after a kick against the level just before the next one
    const cases = [
      ['pump COMP, External, SC FROM track 1', `__sc.setup(); return __sc.render()`, true],
      ['classic compressor, Source track 1', `__sc.setup({fx:'compressor'}); return __sc.render()`, true],
      ['key track muted', `__sc.setup({mix:{0:{mute:true}}}); return __sc.render()`, true],
      ['key track VOL 0', `__sc.setup({mix:{0:{vol:0}}}); return __sc.render()`, true],
      ['keyed track soloed', `__sc.setup({mix:{1:{solo:true}}}); return __sc.render()`, true],
      ['key track after the keyed one', `__sc.setup({kt:5}); return __sc.render()`, true],
      ['key track 31, comp in slot 3', `__sc.setup({kt:30, slot:2}); return __sc.render()`, true],
      ['preset "Bass: ducked by kick (ext SC)"', `__sc.setup({ext:0}); PumpFX.applyPreset(1, 0, 'Bass: ducked by kick (ext SC)'); return __sc.render()`, true],
      ['SEND 1, mix', `__sc.send(); S.mix[0].vol = 0; return __sc.render({keep:[0, 1]})`, true],
      ['SEND 1, the keyed stem alone', `__sc.send(); return __sc.render({keep:[1]})`, true],
      ['SEND 1, key track muted', `__sc.send(); S.mix[0].mute = true; return __sc.render({keep:[1]})`, true],
      ['SEND 1 into the classic compressor, stem', `__sc.send(); S.tfx[1][0] = Object.assign(freshTfx('compressor'), {sck:1}); return __sc.render({keep:[1]})`, true],
      ['SEND 1, key silent', `__sc.send(); return __sc.render({keep:[1], noKick:true})`, false],
      ['key silent', `__sc.setup(); return __sc.render({noKick:true})`, false],
      ['SC FROM None', `__sc.setup({sck:0}); return __sc.render()`, false],
      ['SC SOURCE Internal (SC FROM is ignored)', `__sc.setup({ext:0}); return __sc.render()`, false],
    ];
    for (const [what, code, ducks] of cases){
      const r = await run(code);
      t.diagnostic(`${what}: ${r.duck} dB (after a kick ${r.hit}, between ${r.gap})`);
      if (ducks) assert.ok(r.duck >= 4, `${what}: expected ducking, got ${r.duck} dB`);
      else assert.ok(Math.abs(r.duck) < 0.5, `${what}: expected none, got ${r.duck} dB`);
    }
  } finally { await B.close(); }
});

test('real page: picking SC FROM turns SC SOURCE to External, None leaves it, and the info line asks for a key', { skip, timeout: 300000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs'), B = await m.boot({});
  try {
    const r = await m.app(B.page, `(() => {
      go('fx'); cFxT = 1; S.tfx[1] = freshFxSlots(); S.tfx[1][0] = freshTfx('pcomp'); fxChanged(1); cs.fx.y = FXSLOTS + 2;
      const f = S.tfx[1][0], row = l => fxRows().find(x => x.l === l), src = () => [f.sck, f.pump.sc_source, f.p_sc_source], out = {};
      row('SC FROM').set(9); out.fx = src();
      row('SC FROM').set(0); out.none = src();
      f.pump.sc_source = 0; f.p_sc_source = 0; row('SC FROM').set(0); out.noneInternal = src();
      PumpFX.setSck(1, 0, 10); out.api = src();
      row('SC SOURCE').set(0); row('ATTACK').set(100); out.byHand = src();
      PumpFX.setSck(1, 0, 0); PumpFX.applyPreset(1, 0, 'Bass: ducked by kick (ext SC)'); out.preset = src();
      const pre = () => fxRows().find(x => x.l.startsWith('› PRESET')).info();
      out.ask = [row('SC FROM').info(), pre()];
      row('SC FROM').set(9); out.picked = [row('SC FROM').info(), pre()];
      return out; })()`);
    assert.deepEqual(r.fx, [9, 1, 1]);
    assert.deepEqual(r.none, [0, 1, 1], 'None leaves External');
    assert.deepEqual(r.noneInternal, [0, 0, 0], 'None leaves Internal');
    assert.deepEqual(r.api, [10, 1, 1]);
    assert.deepEqual(r.byHand, [10, 0, 0], 'Internal picked by hand stays while other rows change');
    assert.deepEqual(r.preset, [0, 1, 1], 'the preset stores what it stored');
    for (const s of r.ask) assert.match(s, /pick the key track in SC FROM/i);
    for (const s of r.picked) assert.doesNotMatch(s, /pick the key track/i);
  } finally { await B.close(); }
});
