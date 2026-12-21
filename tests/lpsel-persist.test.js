// LOOP SEL STAYS ON (5 Dec 2026, build 760; owner: "make it so loop selection persists until it's turned off again. Currently it clears if playback is stopped
// and the only play button you have on mobile when the FX screen is available is normal play"). LOOP SEL is a state: STOP leaves it, and tStart() itself starts
// every song PLAY looping the held rows (so the pad's PLAY, the control bar's Play, the header Play, Space and a restart all do), with the same loop range
// going to the native engine. It ends with LP.SEL / LOOP SEL again (the phone's lit LOOP key), a new song, or when the rows are empty or gone.
// Logic: the pieces are cut out of index.html and run in a vm; wiring: source pins; real behaviour: opt-in browser run (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const fnBody = name => { const i = src.indexOf('function ' + name + '('); assert.ok(i >= 0, name + ' moved'); return src.slice(i, src.indexOf('\n}', i) + 2); };
const hookLine = (src.match(/\n  (if \(mode === 'song' && !tp\.on && loopSel && [^\n]*)\n/) || [])[1]; assert.ok(hookLine, 'tStart hook moved');

function rig({ loopSel = true, arm = { v: 'song', y0: 4, y1: 7 }, song = null, on = false, lock = true } = {}) {
  const log = [], rows = song || Array.from({ length: 256 }, () => Array(33).fill(-1));
  if (!song) for (let y = 4; y <= 7; y++) rows[y][0] = 1;
  const c = { loopSel, loopArm: arm, lsLock: lock, tp: { on }, S: { song: rows }, hx: n => n.toString(16).padStart(2, '0'), toast: m => log.push('toast:' + m), log };
  vm.createContext(c);
  vm.runInContext('var lsLock = this.lsLock;\n' + fnBody('lpSelClear') + fnBody('lpSelHeld') + `\nthis.start = function(mode, o){ ${hookLine}\n return o; };\nthis.clear = lpSelClear; this.lock = () => lsLock;`, c);
  return c;
}
test('every plain song PLAY gets the held rows as its loop, starting on the first of them (what the native engine is sent too)', () => {
  const c = rig(); const o = c.start('song', { row: 9 });
  assert.equal(JSON.stringify(o.loop), JSON.stringify({ v: 'song', y0: 4, y1: 7 })); assert.equal(o.row, 4);
  assert.equal(c.start('song').loop.y0, 4, 'no options at all (a bare tStart)');
});
test('LOOP SEL off, or armed on another screen, or one row: a PLAY is plain', () => {
  for (const c of [rig({ loopSel: false }), rig({ arm: { v: 'phrase', y0: 0, y1: 7 } }), rig({ arm: null })]) { const o = c.start('song', { row: 9 }); assert.equal(o.loop, undefined); assert.equal(o.row, 9); }
});
test('not for a phrase / sect play, a bus play, a hand-over, a resume at positions, a warm-up retry, a restart while playing, or an explicit loop', () => {
  const c = rig(); assert.equal(c.start('phrase', { phrase: 1 }).loop, undefined);
  for (const o of [{ row: 9, only: new Set([1]) }, { row: 9, rz: { row: 9 } }, { row: 9, at: [] }, { row: 9, _warm: true }, { row: 9, loop: { v: 'bus', y0: 9, y1: 9 } }]) assert.equal(rig().start('song', o).row, 9);
  assert.equal(rig({ on: true }).start('song', { row: 12 }).loop, undefined, 'a row jump while playing keeps its row');
});
test('a MIDI-clock slave start and the diagnostics never take the held loop (_plain); the person\'s own starts do', () => {
  assert.equal(rig().start('song', { row: 9, _plain: true }).row, 9); assert.equal(rig().start('song', { row: 9, _plain: true }).loop, undefined);
  const k = src.indexOf('if (st === 0xFA || st === 0xFB){'), mid = src.slice(k, k + 1500);
  assert.match(mid, /tStart\('song', \{row:at\.row, _plain:true\}\)/); assert.match(mid, /tStart\('song', \{row:songRow\(\), _plain:true\}\); else if \(loopSel\) tStart\('song', \{row:songRow\(\), _plain:true\}\); else playCtx\(\);/);
  const diag = (src.match(/tStart\('song', \{row:0, _plain:true\}\)/g) || []).length; assert.equal(diag, 5, 'pbshow play, the three probes, the self-test');
  assert.doesNotMatch(src.replace(/tStart\('song', \{row:0, _plain:true\}\)/g, ''), /(?:pbPlay|createAnalyser|busLR|beatClock)[^\n]*tStart\('song', \{row:0\}\)/);
  assert.match(src, /if \(e\.key === 'F5'\) tStart\('song', \{row:0\}\);/, 'the F-keys are the person\'s own starts');
});
test('the loop playCtx / the lock passes is the armed one: still validated, and kept', () => {
  const c = rig(); const o = c.start('song', { row: 4, loop: c.loopArm }); assert.equal(o.loop, c.loopArm);
});
test('the looped rows empty or gone: LOOP SEL goes off, the lock too, a toast says so, and the PLAY is plain', () => {
  const song = Array.from({ length: 256 }, () => Array(33).fill(-1)), c = rig({ song }); const o = c.start('song', { row: 9 });
  assert.equal(o.loop, undefined); assert.equal(o.row, 9); assert.equal(c.loopSel, false); assert.equal(c.loopArm, null); assert.equal(c.lock(), false);
  assert.match(c.log.join(), /LOOP SEL is off: the looped rows 04–07 are empty or gone/);
  const d = rig({ arm: { v: 'song', y0: 250, y1: 300 } }); d.start('song', { row: 1 }); assert.equal(d.loopSel, false, 'past the end of the song');
  const e = rig({ song }); const arm = e.loopArm; assert.equal(e.start('song', { row: 4, loop: arm }).loop, undefined, 'the loop playCtx gave is dropped too');
});
test('STOP does not touch it: no tStop / stopKey / draw code clears LOOP SEL or its lock; the old give-back is gone', () => {
  for (const f of ['tStop', 'stopKey']) assert.doesNotMatch(fnBody(f), /loopSel|lsLock|lpSelClear|lpSelRestore/, f);
  assert.doesNotMatch(src, /lpSelRestore|\blsW\b/);
  assert.match(src, /if \(lsLock && !loopSel\) lsLock = false;/);
});
test('wiring: the hook is the first thing tStart does (before the native branch), and the lock holds while stopped', () => {
  const t = fnBody('tStart'); assert.ok(t.indexOf("mode === 'song' && !tp.on && loopSel") > 0 && t.indexOf("mode === 'song' && !tp.on && loopSel") < t.indexOf('NC().can(mode, o)'), 'before NC().can / NC().start');
  assert.match(t, /NC\(\)\.start\(mode, o\)/);
  assert.match(fnBody('syncLoop'), /if \(!lsLock && tv === tp\.loopV/); assert.match(fnBody('loopFor'), /if \(!lsLock && selA/);
  assert.match(fnBody('toggleLoop'), /loopSel = !loopSel; lsLock = false;/);
});
test('a new or opened song clears it (setSong), and it is not part of the song file', () => {
  assert.match(src, /function setSong\(s, msg\)\{ songRelease\('a song was opened'\); tStop\(true\); lpSelClear\(\);/);
  const save = src.match(/const projText = ref => [^\n]*/)[0], songOut = fnBody('songOut'); assert.doesNotMatch(save + songOut, /loopSel|loopArm|lsLock/);
});
test('LP.SEL and the lit LOOP key: lit while stopped; on the phone LOOP turns LOOP SEL off', () => {
  assert.match(src, /lb\.classList\.toggle\('on', loopSel\)/);
  assert.match(src, /lp\.classList\.toggle\('on', loopPat \|\| \(isMobile\(\) && loopSel\)\)/);
  assert.match(src, /if \(b === 'loop'\)\{ if \(isMobile\(\) && loopSel\) toggleLoop\(\); else toggleLoopPat\(\);/);
});
test('lpSelPlay: pressed again while stopped it turns LOOP SEL off and plays nothing', () => {
  const f = fnBody('lpSelPlay'), c = { tp: { on: false }, loopSel: true, loopArm: { v: 'song', y0: 4, y1: 7 }, lsLock: true, tv: 'song', log: [], draw: () => c.log.push('draw'), toast: m => c.log.push('toast:' + m),
    playCtx: () => c.log.push('playCtx'), playPatLoop: () => c.log.push('pat'), tStopUser: () => c.log.push('stop'), sxRect: () => null };
  vm.createContext(c); vm.runInContext('var lsLock = this.lsLock;\n' + fnBody('lpSelClear') + f + '\nthis.go = lpSelPlay;', c); c.go();
  assert.equal(c.loopSel, false); assert.equal(c.loopArm, null); assert.ok(!c.log.includes('playCtx') && !c.log.includes('pat') && !c.log.includes('stop')); assert.match(c.log.join(), /LOOP SEL off/);
});

// LP.SEL / LOOP SEL pressed WHILE PLAYING (owner, 5 Dec, Fold: "Pressing LOOP SEL on mobile doesn't work if playback is already happening"): off -> ON for the selection or the cursor's row,
// live and without a stop; on -> off and the song plays on. The sequencer takes the loop through setLoop (inside the rows: it wraps at the last; outside: the tracks go to the first row when their block ends).
function playRig({ sel = null, cursor = 9, loopSel = false, arm = null, lock = false, mode = 'song', loopV = '' } = {}) {
  const f = fnBody('lpSelPlay'), log = [];
  const c = { tp: { on: true, mode, loopV, seq: { setLoop: L => log.push('setLoop:' + (L ? L.v + ':' + L.y0 + '-' + L.y1 : 'none')) } }, tv: 'song', loopSel, loopArm: arm, lsLock: lock, cs: { song: { y: cursor } }, log,
    hx: n => n.toString(16).padStart(2, '0'), sxRect: () => sel, draw: () => log.push('draw'), toast: m => log.push('toast:' + m), tpLog() {}, tStopUser: () => log.push('STOP'), tStart: () => log.push('RESTART'), playCtx: () => log.push('RESTART'), playPatLoop: () => log.push('RESTART') };
  vm.createContext(c); vm.runInContext('var lsLock = this.lsLock;\n' + fnBody('lpSelClear') + f + '\nthis.go = lpSelPlay; this.lock = () => lsLock;', c); return c;
}
test('on, mid-play, playhead inside the rows (or not): selected rows are taken live; no stop, no restart', () => {
  const c = playRig({ sel: { y0: 4, y1: 7 } }); c.go();
  assert.equal(c.loopSel, true); assert.equal(c.lock(), true); assert.equal(c.tp.loopV, 'song'); assert.equal(JSON.stringify(c.loopArm), JSON.stringify({ v: 'song', y0: 4, y1: 7 }));
  assert.ok(c.log.includes('setLoop:song:4-7'), 'the running sequencer (and, on the native engine, the stand-in: NC.loop) is given the range'); assert.ok(!c.log.includes('STOP') && !c.log.includes('RESTART'), 'playback is not restarted');
  assert.ok(c.tp.on);
});
test('on, mid-play, nothing selected: the cursor\'s song row; one row selected: the cursor row too', () => {
  for (const sel of [null, { y0: 9, y1: 9 }]) { const c = playRig({ sel, cursor: 12 }); c.go(); assert.equal(JSON.stringify(c.loopArm), JSON.stringify({ v: 'song', y0: c.loopArm.y0, y1: c.loopArm.y0 })); assert.equal(c.loopArm.y0, 12, 'the cursor row'); assert.ok(!c.log.includes('STOP')); }
});
test('on, mid-play on a loop play (LOOP, loopV pat) switches to the song loop; a phrase / bus play does not take it', () => {
  const c = playRig({ sel: { y0: 4, y1: 7 }, loopV: 'pat' }); c.go(); assert.equal(c.tp.loopV, 'song');
  for (const o of [{ mode: 'phrase' }, { loopV: 'bus' }]) { const d = playRig(Object.assign({ sel: { y0: 4, y1: 7 } }, o)); d.go(); assert.equal(d.loopSel, false); assert.ok(d.log.some(x => x.startsWith('toast:LOOP SEL loops the song'))); assert.ok(!d.log.includes('STOP')); }
});
test('off, mid-play: LOOP SEL goes off, the running loop is released, the song keeps playing (no stop)', () => {
  const c = playRig({ loopSel: true, arm: { v: 'song', y0: 4, y1: 7 }, lock: true, loopV: 'song' }); c.go();
  assert.equal(c.loopSel, false); assert.equal(c.loopArm, null); assert.equal(c.lock(), false); assert.equal(c.tp.loopV, ''); assert.ok(c.log.includes('setLoop:none')); assert.ok(c.tp.on); assert.ok(!c.log.includes('STOP'));
});
test('on and playing, with other rows selected: the lock moves there (unchanged)', () => {
  const c = playRig({ sel: { y0: 16, y1: 19 }, loopSel: true, arm: { v: 'song', y0: 4, y1: 7 }, lock: true, loopV: 'song' }); c.go();
  assert.equal(c.loopArm.y0, 16); assert.ok(c.log.includes('setLoop:song:16-19')); assert.equal(c.loopSel, true);
});
test('a one-row held loop is valid for a PLAY; the phone reaches LP.SEL through the thin command bar and Edit, which are not hidden under 700 px', () => {
  assert.equal(rig({ arm: { v: 'song', y0: 4, y1: 4 }, song: (() => { const r = Array.from({ length: 256 }, () => Array(33).fill(-1)); r[4][0] = 1; return r; })() }).start('song', { row: 9 }).loop.y0, 4);
  assert.match(src, /@media \(max-width:699px\)\{ \.tcmd:not\(\.cmini\) button\[data-c=lpsel\]\{display:none\} \}/, 'only the big bar loses it');
  assert.match(src, /const CMD_MINI_ORDER = \[[^\]]*'lpsel'/); assert.match(src, /it\('lpsel', 'LOOP SEL: loop the selected rows/);
  assert.match(src, /if \(c === 'lpsel'\) return lpSelPlay\(\);/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs', require('path').join(H.ROOT || require('path').resolve(__dirname, '..'), 'node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
test('in a real page: LP.SEL on, STOP, the pad PLAY loops the same rows; off, it plays normally; a new song clears it; the native stub gets the loop range', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const ELECTRO = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 1600, height: 1000, storage: { 'thunderplus-platform-v1': 'desktop' } });
  const J = async e => JSON.parse(await app(B.page, `JSON.stringify(${e})`));
  // wait for the real state (20 Dec: fixed sleeps after PLAY / STOP failed once on a slow runner): playing / stopped, up to 15 s; the asserts after it still check the state
  const playing = on => B.page.waitForFunction(on => window.__seqTest.ev('!!tp.on') === on, on, { timeout: 15000 }).catch(() => {});
  // the state at the moment playback is looping from the first held row (row0 moves on as the loop runs, so a read after a sleep can see row 1 on a slow runner); '' if it never gets there in 15 s
  const looping = async y0 => { try { const h = await B.page.waitForFunction(y => { const s = window.__seqTest.ev('JSON.stringify({on: tp.on, loopV: tp.loopV, row0: tp.row0, arm: loopArm})'); const o = JSON.parse(s); return o.on && o.loopV === 'song' && o.row0 === y ? s : false; }, y0, { timeout: 15000 }); return JSON.parse(await h.jsonValue()); } catch (e) { return J(`({on: tp.on, loopV: tp.loopV, row0: tp.row0, arm: loopArm})`); } };
  try {
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), ELECTRO); await B.page.waitForTimeout(500);
    await app(B.page, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, 1)`);
    // rows to loop: two rows that have blocks
    const rows = await J(`(() => { const r = []; for (let y = 0; y < 256 && r.length < 3; y++) if (S.song[y].some(v => v >= 0)) r.push(y); return r; })()`);
    const y0 = rows[0], y1 = rows[1]; assert.ok(rows.length >= 2, 'the demo song has two rows with blocks');
    await app(B.page, `tStop(true), go('song'), selA = {x:0, y:${y0}, v:'song'}, cs.song.x = 0, cs.song.y = ${y1}, draw()`);
    await app(B.page, `lpSelPlay(), 1`); await playing(true); await B.page.waitForTimeout(300);
    let r = await J(`({on: tp.on, loopV: tp.loopV, sel: loopSel, lock: lsLock, arm: loopArm, row0: tp.row0})`);
    assert.ok(r.on && r.sel && r.lock, 'LP.SEL plays and holds'); assert.equal(r.arm.y0, y0); assert.equal(r.arm.y1, y1);
    await app(B.page, `tStopUser(), 1`); await playing(false);
    r = await J(`({on: tp.on, sel: loopSel, lock: lsLock, arm: loopArm, lit: $('tLoopSel').classList.contains('on'), lp: document.querySelector('[data-c=lpsel]').classList.contains('on')})`);
    assert.ok(!r.on && r.sel && r.lock && r.arm.y0 === y0 && r.arm.y1 === y1, 'STOP leaves LOOP SEL on, locked, with its rows'); assert.ok(r.lit && r.lp, 'its buttons stay lit while stopped');
    // the pad's PLAY on another screen (the folded phone with the FX screen up): loops the same rows
    for (const scr of ['fx', 'mixer', 'song']) {
      await app(B.page, `go('${scr}'), 1`);
      await app(B.page, `press('play'), 1`); r = await looping(y0);
      assert.ok(r.on && r.loopV === 'song' && r.row0 === y0, scr + ': the pad PLAY loops the held rows from the first ' + JSON.stringify({r, y0, y1})); assert.equal(r.arm.y1, y1);
      await app(B.page, `tStopUser(), 1`); await playing(false);
    }
    // the control bar's Play (playPatLoop) and the header Play loop the same rows
    await app(B.page, `playPatLoop(), 1`); r = await looping(y0); assert.ok(r.on && r.loopV === 'song' && r.row0 === y0, 'control bar Play'); await app(B.page, `tStopUser(), 1`); await playing(false);
    await app(B.page, `$('tSong').click(), 1`); r = await looping(y0); assert.ok(r.on && r.loopV === 'song' && r.row0 === y0, 'header Play'); await app(B.page, `tStopUser(), 1`); await playing(false);
    // the native engine is sent the same loop range (a stub client that takes the PLAY)
    await app(B.page, `(window.__nat = [], window.__thunderClient = {on:true, can:() => true, start:(m, o) => { window.__nat.push({m, loop:o.loop && {y0:o.loop.y0, y1:o.loop.y1}, row:o.row}); return true; }, hush(){}, stop(){}, why:() => ''}, 1)`);
    await app(B.page, `go('fx'), press('play'), 1`);
    let n = await J(`window.__nat`); assert.deepEqual(n, [{ m: 'song', loop: { y0, y1 }, row: y0 }], 'a pad PLAY sends the loop range LP.SEL sends');
    await app(B.page, `go('song'), playCtx(), 1`); n = await J(`window.__nat`); assert.deepEqual(n[1], n[0], 'LP.SEL / PLAY on Arrange sends the same');
    await app(B.page, `delete window.__thunderClient, 1`);
    // LP.SEL again turns it off: the pad PLAY is plain
    await app(B.page, `go('song'), lpSelPlay(), draw(), 1`);
    r = await J(`({sel: loopSel, lock: lsLock, arm: loopArm, lit: $('tLoopSel').classList.contains('on')})`); assert.ok(!r.sel && !r.lock && !r.arm && !r.lit, 'off, and unlit');
    await app(B.page, `go('fx'), cs.song.y = ${y1}, press('play'), 1`); await B.page.waitForTimeout(1000); r = await J(`({on: tp.on, loopV: tp.loopV})`); assert.ok(r.on && !r.loopV, 'plain play'); await app(B.page, `tStopUser(), 1`);
    // LP.SEL pressed while playing: off -> on for the cursor's row without a stop; on -> off and it plays on
    await app(B.page, `tStop(true), loopSel = false, loopArm = null, lsLock = false, go('song'), selA = {x:0, y:${y0}, v:'song'}, cs.song.y = ${y1}, tStart('song', {row:0}), 1`); await B.page.waitForTimeout(1200);
    await app(B.page, `tp.seq.__same = 1, 1`); r = await J(`({on: tp.on, loopV: tp.loopV})`); assert.ok(r.on && !r.loopV, 'plain play going');
    await app(B.page, `lpSelPlay(), 1`); await B.page.waitForTimeout(500);
    r = await J(`({on: tp.on, loopV: tp.loopV, sel: loopSel, lock: lsLock, arm: loopArm, same: tp.seq.__same})`); assert.ok(r.on && r.loopV === 'song' && r.sel && r.lock, 'on, mid-play, still playing'); assert.equal(r.arm.y0, y0); assert.equal(r.arm.y1, y1); assert.equal(r.same, 1, 'not restarted');
    await B.page.waitForTimeout(2500); r = await J(`tp.pos.filter(Boolean).map(p => p.row)`); assert.ok(r.every(x => x >= y0 && x <= y1), 'the tracks stay inside the rows: ' + r);
    await app(B.page, `lpSelPlay(), 1`); await B.page.waitForTimeout(300);
    r = await J(`({on: tp.on, loopV: tp.loopV, sel: loopSel, same: tp.seq.__same})`); assert.ok(r.on && !r.loopV && !r.sel && r.same === 1, 'off, mid-play: plays on'); await app(B.page, `tStopUser(), 1`); await playing(false);
    // a new song clears it
    await app(B.page, `tStop(true), go('song'), selA = {x:0, y:${y0}, v:'song'}, cs.song.y = ${y1}, lpSelPlay(), 1`); await B.page.waitForTimeout(800); await app(B.page, `tStopUser(), 1`);
    assert.equal(await J(`loopSel`), true); await app(B.page, `setSong(freshSong(), 'x'), 1`); await B.page.waitForTimeout(300);
    r = await J(`({sel: loopSel, lock: lsLock, arm: loopArm})`); assert.deepEqual(r, { sel: false, lock: false, arm: null }, 'new song: cleared');
    // the phone: no LOOP SEL button, the lit LOOP key shows it and turns it off
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), ELECTRO); await B.page.waitForTimeout(500);
    await app(B.page, `platform = 'mobile', 1`);
    await app(B.page, `go('song'), selA = {x:0, y:${y0}, v:'song'}, cs.song.y = ${y1}, lpSelPlay(), 1`); await B.page.waitForTimeout(800); await app(B.page, `tStopUser(), draw(), 1`);
        r = await J(`({lit: $('kLoop').classList.contains('on'), sel: loopSel})`); assert.ok(r.lit && r.sel, 'LOOP key lit with LOOP SEL on, stopped');
      } finally { await B.close(); }
});
