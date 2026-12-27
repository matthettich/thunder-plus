// ARRANGE ANIMATIONS (build 885, owner: "do all of the animation suggestions, but fill the blocks from top to bottom … make it so we can disable any of them").
// Source pins always; the real page (960x690, Flat grip) opt-in: TP_BROWSER_TESTS=1. Screenshots: /tmp/shots/885-*.png.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const block = src.slice(src.indexOf('/* ARRANGE ANIMATIONS (build 885'), src.indexOf('function setAnim(on, say){'));

test('source: a saved switch each, a settings row each under Animations, every hook gated by its switch', () => {
  assert.match(block, /localStorage\.getItem\('thunderplus-anim-' \+ k \+ '-v1'\) !== '0'/);
  for (const [l, k] of [['PLAYING BLOCK FILL', 'fill'], ['MUTE SHUTTER', 'mute'], ['BUS PULSE', 'bus'], ['LIVE DOT', 'dot'], ['LOOP FLICK', 'loop'], ['EFFECT PICTURES', 'fx']]) assert.ok(src.includes(`{l:'${l}', ck:`) && src.includes(`anSet('${k}', !!v)`), l);
  assert.match(src, /\['Animations', \['ANIMATIONS', 'PLAYING BLOCK FILL', 'MUTE SHUTTER', 'BUS PULSE', 'LIVE DOT', 'LOOP FLICK', 'EFFECT PICTURES'\]\]/);
  assert.match(src, /if \(anSwOn\('mute'\)\) anMuteCheck\(NA\); else anMu = null;/);
  assert.match(src, /if \(anSwOn\('bus'\) && buses\.length\) anBusGeo\(/);
  assert.match(src, /if \(anSwOn\('dot'\)\) anWaveHit\(/);
  assert.match(block, /if \(anOn\('fill'\)\) anFillRows\(hear\)/); assert.match(block, /if \(anOn\('loop'\)\) anLoopRows\(\)/);
});
test('source: no frame loop, no timers, and no layout read in what runs while playing', () => {
  assert.doesNotMatch(block, /requestAnimationFrame|setInterval|setTimeout|Observer\(/);
  const hot = ['anFillRows', 'anPulse', 'anLoopRows', 'anFlick', 'anWaveHit', 'anDotCut', 'anShot', 'anNote'].map(n => { const a = block.indexOf('function ' + n + '('); return block.slice(a, block.indexOf('\n}\n', a)); }).join('\n');
  assert.doesNotMatch(hot, /getBoundingClientRect|offset(Width|Height|Top|Left)|client(Width|Height)|getComputedStyle|scrollTop|scrollLeft/);
  assert.doesNotMatch(block, /(arrEl|document\.body|documentElement)\.(classList|style\.|setAttribute)/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;

test('real page: each animation on and off, fill direction and value, nothing when stopped / hidden / low power / reduced motion, settings persist', { skip, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 960, height: 690, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  const p = B.page, A = s => m.app(p, s), wait = t => p.waitForTimeout(t);
  const count = sel => A(`document.querySelectorAll('${sel}').length`);
  // (a one-shot removes itself when it finishes; a loaded machine can take a while to give it its frames)
  const none = sel => p.waitForFunction(s => !document.querySelector(s), sel, { timeout: 20000, polling: 100 });
  const moving = () => A(`arrGrid.getAnimations({subtree:true}).length`);
  try {
    assert.equal(await A(`ANK.every(k => anSw[k])`), true, 'all on by default');
    await A(`S.chainPatch={format:'chains.patch',modules:[{id:'a',type:'trackIn',params:{track:1}},{id:'c',type:'chainOut',params:{track:4}}],cables:[{from:['a','out'],to:['c','in']}]}; S.chainOn=S.chainOn||[]; S.chainOn[0]=S.chainOn[3]=true; go('song'); draw(); 0`);
    await p.mouse.click(2, 2); await wait(4000);
    await A(`tStart('song',{row:0}); 0`);
    await A(`window.__e=[]; { const n = (k, x) => __e.push(k + '@' + Math.round(performance.now()) + (x ? ' ' + x : '')); const st = tStop, as = anStop; tStop = function(...a){ n('tStop', new Error().stack.split('\\n').slice(2,4).join('<').replace(/http\\S*seqtest=1/g,'')); return st.apply(this,a); }; anStop = function(...a){ n('anStop', new Error().stack.split('\\n').slice(2,3).join('<').replace(/http\\S*seqtest=1/g,'')); return as.apply(this,a); }; new MutationObserver(l => { if (l.some(x => x.target === arrGrid)) n('rebuild', document.querySelectorAll('.afl').length + ' row ' + (tp.pos&&tp.pos[0]?tp.pos[0].row+'.'+tp.pos[0].step:'-')); }).observe(arrGrid, {childList:true}); ctx.addEventListener('statechange', () => n('ctx', ctx.state)); } 0`);
    await p.waitForFunction(() => window.__seqTest.ev('document.querySelectorAll(".afl").length > 0'), null, { timeout: 30000 });

    // nothing is written on the Tracker, body or root while playing
    const writes = await A(`new Promise(done => { const hit = [], o = new MutationObserver(l => l.forEach(x => hit.push((x.target.id || x.target.tagName) + ' ' + x.attributeName)));
      for (const e of [arrGrid.closest('.trk'), document.body, document.documentElement]) if (e) o.observe(e, {attributes:true, attributeFilter:['style','class']});
      setTimeout(() => { o.disconnect(); done(hit); }, 2500); })`);
    assert.deepEqual(writes, []);

    // the fill: from the top, inside its block, a step of it per step of the phrase
    await A(`ctx.suspend(); 0`); await wait(500);
    const f = await A(`(() => { const t = anFill.findIndex(Boolean), f = anFill[t], q = tp.pos[t], cs = getComputedStyle(f.i), ms = f.dur / f.len;
      const sy = () => new DOMMatrix(getComputedStyle(f.i).transform).d; f.a.pause(); const at = [0, 0.26, 0.5, 0.99].map(x => { f.a.currentTime = x * f.dur; return [x, sy(), f.len]; });
      f.a.currentTime = q.step * ms + 1; const now = sy();
      return {at, now, step:q.step, len:f.len, plen:plen(q.phrase), origin:cs.transformOrigin, h:f.i.offsetHeight, bh:f.i.parentNode.clientHeight, pe:cs.pointerEvents}; })()`);
    assert.equal(f.len, f.plen); assert.match(f.origin, / 0px$/, 'grows from the top'); assert.equal(f.h, f.bh); assert.equal(f.pe, 'none');
    assert.ok(Math.abs(f.now - (f.step + 1) / f.len) < 1e-3, 'step ' + f.step + ' of ' + f.len + ' -> ' + f.now);
    for (const [x, v, len] of f.at) assert.ok(Math.abs(v - Math.min(len, Math.floor(x * len + 1e-6) + 1) / len) < 1e-3, x + ' -> ' + v);
    await A(`anFill.forEach(f => f && (f.a.pause(), f.a.currentTime = f.dur * 0.55)); 0`);
    for (const skin of ['mustard', 'night', 'matrix']) { await A(`applySkin('${skin}'); 0`); await wait(500); await A(`anFill.forEach(f => f && (f.a.pause(), f.a.currentTime = f.dur * 0.55)); 0`); await wait(150); await p.screenshot({ path: `/tmp/shots/885-${skin}.png` }); await p.screenshot({ path: `/tmp/shots/885-${skin}-zoom.png`, clip:{x:220, y:115, width:240, height:80} }); }

    // fill off: gone at once, and rows make none
    await A(`anSet('fill', false); 0`); assert.equal(await count('.afl'), 0);
    await A(`anRows(ctx.currentTime); 0`); assert.equal(await count('.afl'), 0);
    const D64 = await A(`(() => { anSet('fill', true); anRows(ctx.currentTime); return JSON.stringify({now:Math.round(performance.now()), n:document.querySelectorAll('.afl').length, on:tp.on, lp:lpOn, hid:document.hidden, rm:anRM.matches, st:tp.st, cur:ctx.currentTime, pos:tp.pos && tp.pos.map((q,i)=>q?q.row+'.'+q.step+'/'+q.phrase+(posLive(i)?'':'!'):'-').join(' '), posAt:tp.posAt, kids:arrGrid.children.length}); })()`);
    { const n = await count('.afl'); if (!(n > 0)) console.log('D64', D64, await A(`JSON.stringify(__e.slice(-14))`), 'later', await wait(500).then(() => count('.afl')), await A(`JSON.stringify(PB.log.slice(-12))`)); assert.ok(n > 0); }

    // hidden, low power, reduced motion: the next row takes it all down
    const gone = async (on, off, what) => { await A(on); await A(`anRows(ctx.currentTime); 0`); assert.equal(await count('.afl'), 0, what); await A(off); await A(`anRows(ctx.currentTime); 0`); assert.ok(await count('.afl') > 0, what + ' back'); };
    await gone(`Object.defineProperty(document, 'hidden', {configurable:true, get:() => true}); document.dispatchEvent(new Event('visibilitychange')); 0`, `delete document.hidden; 0`, 'hidden');
    await gone(`lpOn = true; 0`, `lpOn = false; 0`, 'low power');
    await p.emulateMedia({ reducedMotion: 'reduce' }); await gone(`0`, `0`, 'reduced motion').catch(e => { if (!/back/.test(e.message)) throw e; });
    await p.emulateMedia({ reducedMotion: 'no-preference' });

    // mute shutter
    await A(`anSet('fill', false); draw(); 0`); await wait(300);
    const mute = v => A(`S.mix[1].mute = ${v}; arrInvalidate(); draw(); document.querySelectorAll('.ash').length`);
    const n = await mute(true); assert.ok(n > 0 && n <= 40, 'cells wiped ' + n); await none('.ash');
    assert.ok(await mute(false) > 0, 'and back'); await none('.ash');
    await A(`anSet('mute', false); 0`); assert.equal(await mute(true), 0); await mute(false); await A(`anSet('mute', true); draw(); 0`);

    // bus pulse (track 1 feeds track 4)
    await wait(300);
    const pulse = async () => { await none('.abp'); return A(`S.mix[0].mute = false; for (const e of document.querySelectorAll('.abp')) e.remove(); anBusAt = []; anNote(0, {sc:[[0, 48]]}); document.querySelectorAll('.abp').length`); };
    assert.equal(await pulse(), 1); await none('.abp');
    await A(`anSet('bus', false); 0`); await wait(200); assert.equal(await A(`anGeo`), null); assert.equal(await pulse(), 0); await A(`anSet('bus', true); 0`); await wait(200); assert.equal(await pulse(), 1);

    // loop flick: only when the looped rows wrap
    const flickSrc = (row, step) => `tp.loopV = 'song'; loopArm = {v:'song', y0:0, y1:1}; for (let t = 0; t < NT; t++) if (tp.pos[t]) tp.pos[t] = null; tp.pos[0] = {row:${row}, cr:0, step:${step}, phrase:0}; tp.posAt[0] = tp.st; anRows(ctx.currentTime); document.querySelectorAll('.afk').length`;
    // each run of rows in ONE evaluation (24 Dec): between two evaluations the page's own frames could move anLp or leave a flick up, on a slow machine
    const flicks = (...L) => A(`(() => { anLp = null; for (const e of document.querySelectorAll('.afk')) e.remove(); const out = []; ${L.map(([r, st]) => `out.push((() => { ${flickSrc(r, st).replace(/; (document\.querySelectorAll\('\.afk'\)\.length)$/, '; return $1')}; })());`).join(' ')} return out.join(); })()`);
    assert.equal(await flicks([0, 3], [1, 9], [0, 0]), '0,0,2', 'only the wrap flicks'); await none('.afk');
    await A(`anSet('loop', false); 0`); assert.equal(await flicks([1, 9], [0, 0]), '0,0'); await A(`anSet('loop', true); tp.loopV = ''; loopArm = null; 0`);

    // stopped: nothing left, nothing moving
    await A(`anSet('fill', true); anRows(ctx.currentTime); 0`); assert.ok(await moving() > 0);
    // outside song mode with no playhead match: no fill
    assert.equal(await A(`(() => { const m = tp.mode, ph = playhead; tp.mode = 'phrase'; playhead = () => null; anRows(ctx.currentTime); const n = document.querySelectorAll('.afl').length; tp.mode = m; playhead = ph; anRows(ctx.currentTime); return n; })()`), 0);
    // the LFO restarts at the note's heard time, not when it is drained
    console.log('D98', await A(`JSON.stringify({on:tp.on, now:ctx.currentTime, b:fxcTL.beats.slice(-6).map(x => x.map(v => +v.toFixed(3)))})`));
    assert.equal(await A(`(() => { const t = fxcTL.beats.length ? fxcTL.beats[fxcTL.beats.length - 1][0] : 0; anNote(0, {sc:[[0, 48]]}, t - 0.25); const a = anTrig[0]; anNote(0, {sc:[[0, 48]]}, t); return anTrig[0] - a > 0.3; })()`), true);
    // STOP and reduced motion end every one-shot at once
    const oneShots = () => A(`(() => { anStop(); S.mix[1].mute = !S.mix[1].mute; arrInvalidate(); draw(); anRows(ctx.currentTime); anBusAt = []; anPulse(0); anFlick(0, 1);
      return ['.abp', '.afk', '.ash'].map(s => document.querySelectorAll(s).length > 0); })()`);
    assert.deepEqual(await oneShots(), [true, true, true]);
    await p.emulateMedia({ reducedMotion: 'reduce' }); await none('.afl, .ash, .abp, .afk'); assert.equal(await moving(), 0, 'reduced motion turned on');
    await p.emulateMedia({ reducedMotion: 'no-preference' });
    assert.deepEqual(await oneShots(), [true, true, true]);
    assert.equal(await A(`tStop(); document.querySelectorAll('.afl, .ash, .abp, .afk').length`), 0, 'gone with STOP itself'); assert.equal(await moving(), 0);
    await A(`ctx.resume(); 0`);

    // live dot on the Synth page's waveform
    await A(`setView('synth'); 0`); await wait(2500);
    // (design step 5, 24 Dec) unfolded, a Tone drum pad shows the Shape panel in the waveform's box: no waveform, so no dot. The dot is checked on a pad that has one
    assert.equal(await A(`V().engine === 'tone' && !$('vShape').hidden ? (anWaveHit(cur, ctx.currentTime, 0.1), document.querySelectorAll('#shPlot > .awd').length) : -1`), 1, 'Tone drum, unfolded: the dot is on the Shape');
    await A(`select(kit.voices.findIndex(v => v && !SHAPES[v.engine] && !isLivePad(kit.voices.indexOf(v)))); 0`); await wait(1500);
    const hit = () => A(`anWaveHit(cur, ctx.currentTime, 0.1); document.querySelectorAll('.awd').length`);
    assert.equal(await hit(), 1, 'a dot on the sounding pad');
    // a note booked ahead leaves the sounding dot until it is heard; STOP takes both
    assert.deepEqual(await A(`(() => { anWaveStop(); anWaveHit(cur, ctx.currentTime, 0.1); const first = anWave; anWaveHit(cur, ctx.currentTime + 0.25, 0.1); return [document.querySelectorAll('.awd').length, first.d.isConnected, !!first.cut]; })()`), [2, true, true]);
    await p.waitForFunction(() => window.__seqTest.ev('anDots.length') === 1, null, { timeout: 20000 });
    assert.equal(await A(`anWaveHit(cur, heardNow() + 0.25, 0.1); tStop(); document.querySelectorAll('.awd').length`), 0);
    assert.equal(await hit(), 1);
    await A(`anWave.a.pause(); anWave.a.currentTime = 250; 0`); await wait(100); await p.screenshot({ path: '/tmp/shots/885-synth-dot.png' });
    await A(`anSet('dot', false); 0`); assert.equal(await count('.awd'), 0); assert.equal(await hit(), 0);
    assert.equal(await A(`anDotBeat({tm:1}, 4)`), null);

    // the master switch, and saved across a reload
    await A(`anSet('bus', false); setAnim(false); 0`); assert.equal(await A(`ANK.some(k => anSwOn(k))`), false);
    await p.reload(); await wait(2500);
    assert.deepEqual(await A(`[animOn, anSw.bus, anSw.dot, anSw.fill]`), [false, false, false, true]);
    assert.deepEqual(m.takeErrors(B.errors), []);
  } finally { await B.close(); }
});
