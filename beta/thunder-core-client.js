/* thunder-core-client.js: the page's client of window.thunderCore (docs/port/N2-PAGE-CLIENT.md, docs/port/CORE-BRIDGE.md).
   PC1 = the loader's target and the `hello` handshake. PC2 = pads (put / buf.use / buf.free / pads.commit / pad.chop, kit.load, the pad memory budget). PC3 = the song and the transport: publish the whole song (song.load, debounced),
   PLAY / STOP / HOLD / bpm / loop / perf, can() and the fallback to the old engine, engine down / up, device stopped. PC4 = live edits: while a native PLAY runs, one small message per changed thing (mixer, effects, master, PDC, chains parameter), the whole song still follows. PC5 (playhead): the `rows` events become the page's tp.q items, due on the page's clock (host.row). Events for the meters are PC5 too. PC7 = the desktop shell's audio devices, the input / takes and MIDI (hello.caps.devices / inputs / midi; docs/plans/PC7-NOTES.md).
   With `on` false (no shell, switch off) nothing here runs; with `on` true the page reacts only where index.html has an NCON() / tp.nc branch.
   Loaded by index.html's loadClient() only when window.thunderCore exists or Settings > Audio > Sequencer is "Native core (test)".
   A classic script: no import, one global (window.__thunderClient). It reads the page only through the object attach() is given. */
(function () {
  'use strict';
  if (window.__thunderClient) return;
  var BRIDGE_V = 1;          // CORE-BRIDGE hello: v
  var HELLO_MS = 5000;       // CORE-BRIDGE section 2: ask() times out after 5 s
  var host = null;           // HOST_API from index.html
  var tc = null;             // window.thunderCore
  var offs = [];             // listeners to remove in detach()
  var ASK_MS = 5000;         // CORE-BRIDGE section 2 / 7 G14: no song.load verdict within 5 s = NOT ok (reason 'no-verdict')
  var PUBLISH_MS = 250;      // N2-PAGE-CLIENT 4.4: the whole song, 250 ms after the last edit
  var SLOW_SEND_MS = 4, SLOW_PUBLISH_MS = 1000;   // 4.4's fallback for a big song: when handing it to the bridge held the page 4 ms or more, the next publish waits for a second of quiet
  var PLAY_PUBLISH_MS = 120, PLAY_SLOW_PUBLISH_MS = 300;   // build 762: while a PLAY runs an edit is a THROTTLE, not a debounce: one timer at a time, the edits in between ride along in its send (a debounce reset by every edit sent nothing during a burst, so a change was heard a loop or two late)
  var PLAY_FIRST_MS = 20, lastPubAt = -1e9;   // build 816: the FIRST edit after a quiet spell goes out within about one frame (20 ms: just behind the 16 ms small-message flush, which must go first; the edits of that frame ride in it); the 120 / 300 ms gap above is only the least time between two sends
  var sendCost = 0;          // how long the last song.load took to hand over (the bridge stringifies it: the main-thread cost the design watches)
  var BEAT_PLAY_MS = 2000;   // can(): a `clock` event within 2 s (4.6)
  var TICK_LATE_MS = 1500;   // a watchdog tick this late skips its round
  var BEAT_LOST_MS = 2500;   // while playing: no `clock` for this long = the engine is gone (the design says 1 s; 2.5 s is the page's own audioInterrupted precedent)
  var revN = 0;              // song.load revision counter
  var verdict = null;        // {rev, ver, sref, ok, pending, reasons[], warn[]}: the answer for the song as last published
  var waiters = [];          // resolvers waiting for a verdict (pending / in flight)
  var inflight = null;       // the song.load ask now out
  var publishT = 0, watchT = 0, kitFastT = 0, leadT = 0;
  var sentVer = -1, sentRef = null;   // what the last publish was made of
  var lxpSent = 0;
  var engineUp = true, lastClock = 0, songHeard = 0, quietUntil = 0;
  var lost = false;          // the watchdog or a fatal err declared the engine gone: the next `clock` event clears it (engineUp=false from an `engine {up:false}` event stays until {up:true})
  var lastTick = 0;          // when the watchdog interval last ran (a tick that comes late = the page was busy, not the engine dead)
  function down() { return !engineUp || lost; }
  var playTok = 0, playSent = false, active = false;  // playTok: a new PLAY or a STOP cancels the one still waiting for its verdict; active: a native PLAY is waiting or playing
  var failed = null;         // {ref}: the engine died while playing this song; the next PLAY of it uses the old engine (until the engine is rebuilt)
  var toasted = null, warned = null, resumeNote = false, errN = 0, lastRun = null;   // lastRun: what the last PLAY sent (mode, loop, only): the shell can play again by itself only a plain song run (the `device` event `resumed`)   // once per song (the S object): the fallback message, the fit warnings

  // DIAG-1: what the playback report's `native:` line and Settings > Audio > Sequencer say (page start = host.now() 0)
  var D = { attachAt: -1, helloAt: -1, replyAt: -1, bridgeAt: -1, tries: 0, asking: false, retryT: 0, lastPlay: '', lastRefusal: '' };
  function plog(s) { try { if (host && host.pbLog) host.pbLog('native engine: ' + s); } catch (e) { /* ignore */ } try { if (host && host.nativeChanged) host.nativeChanged(); } catch (e) { /* ignore */ } }
  function ms(t) { return t < 0 ? 'never' : Math.round(t) + ' ms'; }

  function log() {
    try { if (host && host.tpLog) host.tpLog.apply(null, arguments); } catch (e) { /* the log must never throw */ }
  }

  var NC = {
    on: false,               // true only after a good hello (v 1, caps.nativeAudio, a usable sample rate)
    sr: 0,                   // the engine's sample rate (N2-PAGE-CLIENT G1): padSR() returns it while `on`
    outLat: 0,               // output latency in frames, 0 if the shell does not say (G1)
    hostName: '',            // 'android', 'web', ... (G1)
    maxPadBytes: 0,
    maxSongBytes: 0,
    caps: null,              // the hello reply's caps (nativeAudio, midi, link, plugins, inputs, render, engines[], fx[])
    core: '',                // the core's revision string from hello
    reason: '',              // why `on` is false, for the Settings reason line and the log (empty when on)
    ready: null,             // Promise: resolves with `on` once the handshake has settled; never rejects

    attach: function (hostApi) {
      host = hostApi || {};
      tc = window.thunderCore || null;
      D.attachAt = nowMs();
      if (!tc || typeof tc.ask !== 'function') return settle(off('no window.thunderCore'));
      // the shim posts {t:'bridge', up:true} when the shell hands over its port; a hello that timed out before that is asked again then (it was queued behind the port)
      try { var onBridge = function (m) { if (m && m.up === false) return; D.bridgeAt = nowMs(); if (!NC.on && !D.asking) { plog('bridge up at ' + ms(D.bridgeAt) + ' while off (' + NC.reason + '): asking hello again'); askHello(); } }; tc.on('bridge', onBridge); offs.push(function () { if (typeof tc.off === 'function') tc.off('bridge', onBridge); }); } catch (e) { /* ignore */ }
      NC.ready = askHello().then(settle);
      return NC.ready;
    },
    /** DIAG-1: one line for the playback report header and Settings. */
    diag: function () {
      var w = window.thunderCore, v = verdict;
      return 'native: thunderCore ' + (w ? 'yes host=' + w.host : 'no') + ' · client loaded yes · on ' + (NC.on ? 'yes' : 'no') + (NC.on ? '' : ' · reason ' + (NC.reason || (D.asking ? 'hello not answered yet' : 'none yet')))
        + ' · hostName ' + (NC.hostName || '-') + ' · sr ' + (NC.sr || '-') + ' · core ' + (NC.core || '-')
        + ' · hello sent ' + ms(D.helloAt) + ' (' + D.tries + 'x), reply ' + (D.replyAt < 0 ? 'no reply' : 'at ' + ms(D.replyAt)) + ', bridge up ' + (D.bridgeAt < 0 ? 'not seen' : 'at ' + ms(D.bridgeAt))
        + ' · last clock ' + (lastClock ? Math.round(nowMs() - lastClock) + ' ms ago' : 'never')
        + ' · last verdict ' + (!v ? 'none' : v.pending ? 'pending' : v.ok ? 'ok' : v.reasons.join(' / ')) + (D.lastRefusal ? ' · last refusal ' + D.lastRefusal : '') + (D.lastPlay ? ' · last PLAY ' + D.lastPlay : '');
    },
    /** DIAG-1: why this PLAY is not native (client off): the text for the PLAY line. */
    why: function () { return NC.on ? '' : (NC.reason || (D.asking ? 'the hello to the shell is not answered yet' : 'no hello yet')); },

    detach: function () {
      for (var i = 0; i < offs.length; i++) { try { offs[i](); } catch (e) { /* ignore */ } }
      offs = []; NC.on = false; NC.sr = 0; clearTimeout(D.retryT); D.asking = false;
      clearTimeout(FL.T); clearTimeout(publishT); clearInterval(watchT); clearInterval(kitFastT); clearTimeout(leadT); publishT = 0; watchT = 0; kitFastT = 0; leadT = 0; playTok++; playSent = false; active = false; liveReset(); fxForget(); mtrReset(); MTR.views = {}; MTR.wanted.fx = []; MTR.wanted.dyn = []; rcvStop(); h7Reset();
    },

    // ---- PC3: the song -------------------------------------------------------------------------------------------------------------------
    /** For the playback report only (build 919): why the page's engine plays this PLAY. */
    pageWhy: function (o) {
      if (!NC.on || !tc) return NC.why();
      if (o && o._nf) return D.lastRefusal;   // the native engine could not: the fallback itself
      if (o && o.page) return 'handed over to the page engine';
      if (o && o.rz) return 'resuming on the page engine';
      return wanted() ? D.lastRefusal : 'Classic picked (the Sequencer setting)';
    },

    /** Called from saveSong(): the whole song goes 250 ms after the last edit (never song.patch: the live host takes whole text only). */
    edit: function () {
      if (!NC.on) return;
      liveSoon();   // PC4: the small messages first (one task per 16 ms), then the whole song follows
      schedPublish();
    },

    // ---- PC3: the transport --------------------------------------------------------------------------------------------------------------
    /** Decided once per PLAY, before anything sounds (4.6). true = the native engine takes this PLAY (start() follows); false = the old engine plays it. */
    can: function (mode, o) {
      if (!NC.on || !tc) { D.lastPlay = 'page (client off: ' + NC.why() + ')'; return false; }
      if (o && (o.page || o._nf || o.rz || o._warm)) { lfPage(); return false; }   // the page asked for its own engine (hand-over, the fallback itself): not ours, no message (build 809: but Link follow goes off first)
      if (!wanted()) { D.lastPlay = 'page (Sequencer setting is Page / not wanted)'; plog('PLAY ' + mode + ': page engine, the Sequencer setting does not ask for native'); return false; }
      NC.fontsAgain();
      var why = refusal(mode, o);
      if (why) { D.lastRefusal = why; D.lastPlay = 'page (' + why + ')'; fallbackNote(why); lfPage(); return false; }
      LF.page = false; LF.pageOn = false;
      D.lastPlay = 'native'; plog('PLAY ' + mode + ': the native engine takes it');
      return true;
    },

    /** PLAY. The page side (host.begin) has set tp (tp.on, tp.nc, the stand-in sequencer) and returns the row / loop to play; the rest is asynchronous:
     *  kit and pads first (PC2's hooks, if present), the song with its verdict, then `play`. A verdict that is not ok hands the PLAY back to the old engine. */
    start: function (mode, o) {
      var o0 = o;
      LF.keep = !!(LF.sent && playSent);   // build 805: PLAY while a native run plays under Link follow: no `stop` before the new `play` (the core would stop the peers)
      try { o = host.begin(mode, o, standIn()); } catch (e) { LF.keep = false; throw e; }   // (it stops the run before, which cancels its token: ours is taken after)
      var tok = ++playTok; playSent = false; active = true; NC.pendBpm = null;
      NC.hush(); LF.keep = false;   // live.h drops a running Seq WITHOUT cutting its voices: whatever the shell may still be playing (a run the page was told had stopped) ends before this PLAY, even when playSent is false
      if (!resumeNote && o && o._resumed) { resumeNote = true; host.toast('Resume restarts the current row.', 3000); }
      watch(true);
      var tasks = [];
      // PC2's pad side (when it is there): every pad and the kit go first, the chop data after an instrument edit, then PLAY waits (at most 1.5 s) for the pads to be audible
      try { if (typeof NC.kit === 'function') NC.kit(host.padApi ? host.padApi() : undefined); } catch (e) { log('native core client: kit hook failed', e); }
      try { if (typeof NC.chopAll === 'function') NC.chopAll(host.padApi ? host.padApi() : undefined); } catch (e) { log('native core client: chop hook failed', e); }
      try { if (typeof NC.whenPads === 'function') tasks.push(NC.whenPads(1500)); } catch (e) { log('native core client: pads hook failed', e); }
      try { host.prep && host.prep(); } catch (e) { log('native core client: prep failed', e); }
      tasks.push(ftBusy() && ftCap() ? NC.whenFonts(FONT_WAIT_MS).then(function () { return tok === playTok ? verdictNow() : null; }) : verdictNow());
      Promise.all(tasks).then(function (r) {
        if (tok !== playTok) return;   // stopped, or another PLAY, meanwhile
        var v = r[r.length - 1];
        if (!v || !v.ok) { fallbackNote(reasonText(v)); return handBack(mode, o0, tok); }
        if (v.warn && v.warn.length) warnNote(v.warn);
        sendPlay(mode, o);
      }, function (e) { if (tok === playTok) { log('native core client: PLAY failed', e); fallbackNote('the native engine did not start'); handBack(mode, o0, tok); } });
      return true;
    },

    /** STOP (tStop's branch): only the sound part; the page keeps the resume point, the cursor and the buttons. */
    stop: function () {
      playTok++; var was = playSent; playSent = false; active = false; watch(false); clearTimeout(leadT); leadT = 0;
      if (was && tc && !LF.keep) send({ t: 'stop' });
    },
    /** Stops whatever the native engine may be playing, whether or not this page thinks it plays (a shell that resumed by itself after a focus loss): connected and the engine up only. tStart calls it before the page's own engine starts. */
    hush: function () { if (tc && NC.on && engineUp && !lost && !LF.keep) send({ t: 'stop' }); },
    /** The shell resumed a run by itself after a transient focus loss (`device` {resumed, row}): the page takes it over as if PLAY had been pressed at that row, without sending `play`. Not possible (another song, a loop, a page state that must not play): `stop`, so the sound and the buttons agree. */
    adopt: function (m) {
      var r = lastRun, row = m && m.row != null ? m.row | 0 : -1;
      // the shell plays a plain song run from the row. After a focus loss the run it resumes was the page's last one: a loop / section / phrase / pad subset is not what it plays, so no. A Play from the notification (reason media) is a new plain run
      var ok = !!(tc && NC.on && engineUp && !lost && !playSent && !active && (!r || m.reason === 'media' || m.reason === 'clock' || (r.mode === 'song' && !r.loop && !r.only)) && row >= 0 && ((verdict && verdict.ok) || (m.reason === 'clock' && CK.fit && CK.fit.ok)) && host.begin);
      if (ok) { try { var S0 = host.S && host.S(), rw = S0 && S0.song && S0.song[row]; ok = !!(rw && rw.some(function (v) { return v >= 0; })) && !(host.playing && host.playing()) && !(host.blocked && host.blocked()); } catch (e) { ok = false; } }   // an empty row, a page already playing, or a state that must not play (a pattern take, Link, MIDI clock follow): no
      if (ok) {
        try { host.begin('song', { row: row, _adopt: true }, standIn()); }
        catch (e) { log('native core client: adopt failed', e); ok = false; }
      }
      if (!ok) { if (tc && NC.on) send({ t: 'stop' }); return false; }
      playTok++; playSent = true; active = false; NC.pendBpm = null; lastRun = { mode: 'song', loop: false, only: false };
      PH.mode = 'song'; PH.sect = -1; lastClock = nowMs();
      watch(true); mtrNote(false);
      try { if (host.played) host.played(); } catch (e) { /* ignore */ }
      try { var pf = host.perf && host.perf(); if (pf) NC.perf(pf); } catch (e) { /* ignore */ }
      lead(true);
      if (m.reason !== 'clock') try { host.toast('The audio is back: playing from row ' + row + '.', 2500); } catch (e) { /* ignore */ }
      return true;
    },
    /** EXACT STOP at the next pattern edge (the page's HOLD). */
    hold: function () { if (playSent) send({ t: 'hold' }); },
    bpm: function (v) { v = +v; if (playSent && isFinite(v) && v > 0) send({ t: 'bpm', v: v }); else NC.pendBpm = v; },
    loop: function (l) { if (playSent) send(l ? { t: 'loop', has: true, y0: l.y0 | 0, y1: l.y1 | 0 } : { t: 'loop', has: false, y0: 0, y1: 0 }); },
    perf: function (p) {
      if (!playSent || !p) return;
      if (p.xf != null) send({ t: 'perf', what: 0, i: 0, v: +p.xf });
      if (p.mac) for (var i = 0; i < p.mac.length; i++) if (p.mac[i] != null) send({ t: 'perf', what: 1, i: i, v: +p.mac[i] });
      if (p.fill != null) send({ t: 'perf', what: 2, i: 0, v: p.fill ? 1 : 0 });
    },
    pendBpm: null,
    /** The page's corePost() while a native PLAY runs (branch 16): the JS core's ops mapped to bridge messages; everything else (load, patch, kit, buf, ...) is not the page's to send here. */
    legacy: function (m) {
      if (!m || !NC.on) return;
      switch (m.op) {
        case 'loop': return NC.loop(m.l);
        case 'bpm': return NC.bpm(m.v);
        case 'perf': return NC.perf(m);
        case 'hold': return NC.hold();
        case 'lead': return send({ t: 'lead', s: +m.s });
        case 'lxp': return sendLxp(m.st | 0);
        case 'stop': return;   // the page's stop goes through tStop -> NC.stop()
        default: return;
      }
    },
    /** Settings > Audio > Reset audio engine (branch 17): the shell stops, rebuilds and says {t:'engine', up:true}; the page then sends the song again. */
    reset: function () { if (NC.on && tc) { send({ t: 'engine.reset' }); } },
    /** 5 Dec (build 761): read-only clock figures for the playback report's "native clock" block (null when no engine is attached). Nothing here changes behaviour. */
    clockInfo: function () {
      if (!NC.on) return null;
      var sr = PH.sr || NC.sr || 0, ms = function (fr) { return sr > 0 ? fr / sr * 1000 : null; }, now = nowMs();
      return { host: NC.hostName || '', build: NC.shellBuild || '', sr: sr, have: PH.have, w0: PH.have ? PH.w0 : null, f0: PH.have ? PH.f0 : null, off: PH.off,
        outLat: PH.have ? PH.lat : NC.outLat | 0, outLatMs: ms(PH.have ? PH.lat : NC.outLat | 0), fxLat: PH.fx, fxLatMs: ms(PH.fx),
        hasNowNs: PH.have ? PH.dNow != null : null, nowMinusWallMs: PH.dNow, ageMs: PH.age,
        aheadMs: PH.lastT == null ? null : PH.lastT * 1000 - now, aheadAtSendMs: PH.aheadSend };
    },
    /** Test and report hooks. */
    state: function () { return { engineUp: engineUp && !lost, playing: playSent, verdict: verdict, rev: revN, heard: songHeard, failed: !!failed, sendCost: sendCost }; }
  };

  // ---- helpers ----------------------------------------------------------------------------------------------------------------------------
  function send(m) { if (m && (m.t === 'play' || m.t === 'stop')) CK.ownT = nowMs(); try { tc.send(m); } catch (e) { log('native core client: send ' + (m && m.t) + ' failed', e); } }
  function sendLxp(st) { if (st === lxpSent) return; lxpSent = st; send({ t: 'lxp', st: st }); }
  // PC5 PLAYHEAD. The engine renders a few ms AHEAD of what is heard: a `rows` event at host frame f is due when f reaches the speaker, so it is not shown at arrival.
  // The clock map: a `clock` event pairs host frame f with wallNs (CLOCK_MONOTONIC ns on Android; the bridge gives no offset to the page's performance.now(), so it is DERIVED here as the MIDI-in stamps are:
  // offset = now - wallNs on every clock event, kept as a lower envelope (the arrival delay only ever adds; let up 100 ppm for drift). Due time (page ms) = wall(f) + offset + (output latency + the core's fxLat) / sr (frames from the clock event).
  // A pair with wallNs 0 (no audio callback yet) is ignored; rows that arrive before the first good pair wait (at most 64). The item is the page's own tp.q entry {t (s, page clock), pos[33], bpm, tks, line}.
  var PH = { dNow: null, age: null, lastT: null, aheadSend: null, have: false, f0: 0, w0: 0, sr: 0, lat: 0, fx: 0, off: null, offT: 0, bpm: 0, pend: [], npend: [], seen: [], mode: 'song', sect: -1 };
  function phReset() { PH.pend.length = 0; PH.npend.length = 0; PH.seen.length = 0; }
  function phClock(m) {
    var w = m ? +m.wallNs : 0, f = m ? +m.f : NaN, sr = m && m.sr > 0 ? +m.sr : NC.sr;
    if (!(w > 0) || !isFinite(f) || !(sr > 0)) return;
    var now = nowMs(), ref = m.nowNs > 0 ? +m.nowNs : w, cand = now - ref / 1e6;   // 3 Dec: `nowNs` (the shell's clock at the event; Android's wallNs is when the frame is READ from the render-ahead ring, ahead of now) keeps the offset from landing early by the ring depth; an older shell has none: wallNs as before
    if (PH.off == null || cand < PH.off) PH.off = cand; else PH.off = Math.min(cand, PH.off + (now - PH.offT) * 1e-4);
    PH.offT = now; PH.dNow = m.nowNs > 0 ? (+m.nowNs - w) / 1e6 : null; PH.age = now - (w / 1e6 + PH.off); PH.f0 = f; PH.w0 = w / 1e6; PH.sr = sr; PH.lat = m.outLat > 0 ? +m.outLat : NC.outLat > 0 ? NC.outLat : 0; PH.fx = m.fxLat > 0 ? +m.fxLat : 0; PH.have = true;   // fxLat: the core's master-chain look-ahead + PDC delay in frames (0 from an older shell)
    if (PH.pend.length) { var p = PH.pend.splice(0); for (var i = 0; i < p.length; i++) phSend(p[i].f, p[i].it); }
    if (PH.npend.length) { var q = PH.npend.splice(0); for (var j = 0; j < q.length; j++) phNoteSend(q[j]); }   // N3: notes that came before the first good pair
  }
  // The heard moment of host frame f in seconds on the page's clock (performance.now()): the rows' map, and the pad flashes' (N3).
  function hostT(f) { return (PH.w0 + (f - PH.f0) / PH.sr * 1000 + PH.off + (PH.lat + PH.fx) / PH.sr * 1000) / 1000; }
  function phSend(f, it) {
    it.t = hostT(f); PH.lastT = it.t; PH.aheadSend = (it.t * 1000 - nowMs());
    try { host.row(it); } catch (e) { /* ignore */ }
  }
  function phRows(m) {
    if (!playSent || !host.row || !m || !m.evs) return;
    var f = +m.f; if (!isFinite(f) || PH.seen.indexOf(f) >= 0) return;   // a repeat of a step already handed over
    PH.seen.push(f); if (PH.seen.length > 16) PH.seen.shift();
    var S = host.S() || {}, pos = new Array(33).fill(null), i, e, bpm = PH.bpm > 0 ? PH.bpm : S.bpm > 0 ? +S.bpm : 120;
    for (i = 0; i < m.evs.length; i++) {
      e = m.evs[i]; var tr = e ? e.tr | 0 : -1; if (tr < 0 || tr > 32) continue;
      var row = e.row | 0, rw = PH.mode === 'song' ? S.song && S.song[row] : null;
      pos[tr] = { row: row, cr: e.cr | 0, step: e.step | 0, sect: PH.mode === 'song' ? (rw && rw[tr] >= 0 ? rw[tr] : -1) : PH.sect, phrase: e.phrase == null ? -1 : e.phrase | 0 };
    }
    var it = { t: 0, pos: pos, bpm: bpm, tks: S.ticks > 0 ? +S.ticks : 6, line: 60 / bpm / (S.lpb > 0 ? +S.lpb : 4) };
    if (PH.have) return phSend(f, it);
    PH.pend.push({ f: f, it: it }); if (PH.pend.length > 64) PH.pend.shift();
  }
  /* N3 (PADFLASH-DESIGN 3.3): the `notes` records (hello.caps.notes; asked for with meters.want {notes:true} while a native PLAY runs and the page shows pads or the INST LIST). Each entry is one note of a step:
     its frame (m.f + df) goes to the page's clock with the SAME map as the rows (hostT), then host.note(e) with e as the page's own note event {track, pad, ii, rate, ofs / ofsSec / durSec, rev, midi, t}. A note already more than
     30 ms past is dropped (as the page's core-row loop does). Waits for the first good clock pair like the rows (at most 64 records). A shell without caps.notes is never asked and nothing is listened to. */
  function notesCap() { return !!(NC.on && NC.caps && NC.caps.notes === true); }
  function notesWish() { try { return !!(host && typeof host.note === 'function' && (typeof host.notesWant !== 'function' || host.notesWant())); } catch (e) { return false; } }
  /* 2 Dec (owner, Fold beta 1113: no pad flashes until the app went to the background and back; Mac fine): per-run counts for the playback report, so one Fold PLAY says which link is broken (no records / held for the clock / dropped as late). */
  var NT = { recs: 0, held: 0, sent: 0, late: 0, lateMax: 0, coreDropped: 0, wants: 0, wantNotes: 0, wantFx: 0, fxLvl: 0, fxDyn: 0 };
  function ntReport() {
    if (NT.recs || NT.late) try { if (host && host.pbLog) host.pbLog('native engine: pad notes this run: ' + NT.recs + ' records, ' + NT.held + ' held for the clock, ' + NT.sent + ' flashed, ' + NT.late + ' dropped late (worst ' + Math.round(NT.lateMax * 1000) + ' ms), core dropped ' + NT.coreDropped); } catch (e) { /* ignore */ }
    if (NT.wants || NT.fxLvl || NT.fxDyn) try { if (host && host.pbLog) host.pbLog('native engine: meter wishes this run: ' + NT.wants + ' sent (' + NT.wantNotes + ' with notes, ' + NT.wantFx + ' with effects); effect records ' + NT.fxLvl + ' lvl, ' + NT.fxDyn + ' dyn'); } catch (e) { /* ignore */ }
    NT.recs = NT.held = NT.sent = NT.late = NT.lateMax = NT.coreDropped = NT.wants = NT.wantNotes = NT.wantFx = NT.fxLvl = NT.fxDyn = 0;
  }
  function phNotes(m) {
    if (m && m.ev) { NT.recs++; if (+m.dropped > NT.coreDropped) NT.coreDropped = +m.dropped; }
    if (!playSent || !host || typeof host.note !== 'function' || !m || !m.ev || typeof m.ev.length !== 'number') return;
    var f = +m.f; if (!isFinite(f)) return;
    if (PH.have) return phNoteSend({ f: f, ev: m.ev });
    NT.held++; PH.npend.push({ f: f, ev: m.ev }); if (PH.npend.length > 64) PH.npend.shift();
  }
  function phNoteSend(r) {
    var now = nowMs() / 1000;
    for (var i = 0; i < r.ev.length && i < 12; i++) {
      var n = r.ev[i]; if (!n) continue;
      var df = +n.df; if (!isFinite(df)) df = 0;
      var t = hostT(r.f + df); if (!isFinite(t) || t < now - 0.03) { NT.late++; if (isFinite(t) && now - t > NT.lateMax) NT.lateMax = now - t; continue; }
      NT.sent++;
      var fl = n.fl | 0, chop = (fl & 16) !== 0, e = { type: 'note', track: n.tr | 0, pad: n.pad == null ? -1 : n.pad | 0, ii: n.ii >= 0 ? n.ii | 0 : null, t: t, rate: +n.rate > 0 ? +n.rate : 1, rev: (fl & 1) !== 0, poly: (fl & 2) !== 0, acc: (fl & 4) !== 0, midi: (fl & 8) !== 0, vel: n.v | 0 };
      if (chop) { e.ofsSec = +n.ofs || 0; e.durSec = +n.dur || 0; } else e.ofs = +n.ofs || 0;
      try { host.note(e); } catch (x) { /* ignore */ }
    }
  }
  var nowMs = function () { return host && host.now ? host.now() : Date.now(); };
  function schedPublish() {
    var slow = sendCost >= SLOW_SEND_MS;
    var fire = function () { publishT = 0; if (stale()) publish(); };   // publish() waits for a send still out and then sends the newest: an edit made meanwhile is not lost
    if (playSent) { if (publishT) return; publishT = setTimeout(fire, Math.max(PLAY_FIRST_MS, lastPubAt + (slow ? PLAY_SLOW_PUBLISH_MS : PLAY_PUBLISH_MS) - nowMs())); return; }   // PLAY: a timer already pending carries this edit too. Build 816: the wait is what is left of the gap since the last send (a quiet spell: none, 20 ms), so a note typed ahead of the playhead reaches the engine before its look-ahead passes it (was 120 / 300 ms on top of the look-ahead)
    clearTimeout(publishT); publishT = setTimeout(fire, slow ? SLOW_PUBLISH_MS : PUBLISH_MS);   // stopped: N2-PAGE-CLIENT 4.4, a debounce
  }

  // Native PLAY is wanted: Android's shell is the choice (the old engine only when the owner picked "Page (old)"); any other host only on the owner's pick.
  function wanted() {
    if (typeof host.nativeWanted === 'function') return !!host.nativeWanted();   // build 757: the page decides (inside a shell: Native at every launch unless the owner picked the old engine this run)
    var c = host.aset && host.aset.core;
    return c === 'native' || (c !== 'page' && NC.hostName === 'android');
  }

  // The reasons this PLAY cannot be native, in the order of N2-PAGE-CLIENT 4.6. '' = none known (an unknown verdict is not a reason: start() asks).
  function refusal(mode, o) {
    if (down()) return 'the native engine is not running';
    if (!lastClock || nowMs() - lastClock > BEAT_PLAY_MS) return 'the native engine is not running';
    if (failed && failed.ref === host.S()) return 'the native engine stopped on this song earlier';
    if (NC.padProblem) return NC.padProblem;   // PC2: a pad could not go to the engine (memory limit, ...)
    var why = host.blocked ? host.blocked() : '';
    if (why) return why;
    if (current() && !verdict.ok && !fontWait(verdict.reasons[0])) return reasonText(verdict);   // (an own font on its way: start() waits for it)
    return '';
  }

  function noVerdict(v) { return !!(v && v.reasons && v.reasons[0] === 'no-verdict'); }   // a timeout, not an answer: never "current"
  function current() { return verdict && !verdict.pending && !noVerdict(verdict) && verdict.sref === host.S() && verdict.ver === host.songVer() && !stale(); }
  function stale() { return sentRef !== host.S() || sentVer !== host.songVer() || (host.lxp ? host.lxp() | 0 : 0) !== lxpSent; }

  var TEXT = { 'no-verdict': 'the native engine did not answer', 'no-kit': 'the kit has not reached the native engine yet', 'notes-from': 'a pump effect takes its notes from a track' };
  function reasonText(v) { var r = v && v.reasons && v.reasons[0]; return r ? (TEXT[r] || fontWhy(r) || String(r)) : 'the native engine cannot play this song'; }

  // The reason as the toasts word it (B2 #12-#17): the playback report keeps the technical text above.
  function userWhy(w) {
    w = String(w);
    var M = { 'the native engine is not running': 'it isn’t running', 'the native engine stopped on this song earlier': 'it stopped on this song earlier',
      'the native engine did not answer': 'it didn’t respond', 'the kit has not reached the native engine yet': 'the kit is still loading',
      'the native engine cannot play this song': 'it can’t play this song', 'the native engine did not start': 'it didn’t start',
      'the native engine restarted': 'it restarted', 'the engine stopped answering': 'it stopped responding' };
    return M[w] || w.replace(/ needs the old engine$/, ' needs Classic or Tight timing');
  }

  // The message, once per song (the S object: a new song is a new object), always in the playback report.
  function fallbackNote(why) {
    D.lastRefusal = why;
    try { if (host.pbLog) host.pbLog('native engine: old engine plays this song: ' + why); } catch (e) { /* ignore */ }
    var ref = host.S(); if (toasted === ref) return; toasted = ref;
    host.toast('Not using Native (beta) for this song: ' + userWhy(why) + '.', 4000);
  }
  function warnNote(w) {
    try { if (host.pbLog) host.pbLog('native engine: ' + w.join(' · ')); } catch (e) { /* ignore */ }
    var ref = host.S(); if (warned === ref) return; warned = ref;
    host.toast('Heads up: ' + w.join('; ') + '.', 4000);
  }

  /* OWN FONTS (N5, build 914; hello caps.fonts; docs/port/OWN-FONTS.md on `native`). A SoundFont pad of the user's own font plays in the native engine once the engine has the preset: the page cuts it out of the font (index.html sfCut) and
     sends it, one at a time: `font.open {key, name, n, pcm}`, then `font.data {key, o, n}` + the bytes in pieces of 1 MB (two on their way at most), each answered by a `font` event; the engine decodes it on a thread of its own and says
     `font {key, rc, st:2}`; `fit {}` then asks for the verdict again. Every pad on the preset shares it. The page frees it (`font.close`): FONT_KEEP_MS after no pad of the kit plays it, or at once when the font was removed or replaced.
     Until it is there the pad is silent in the song and the verdict says no: a PLAY waits for it (NC.start, FONT_WAIT_MS), then the page plays that PLAY. An engine reset: all of them again. No cap: nothing is sent. */
  var FT = { m: {}, n: 0, cur: null, api: null, w: [], t: 0, sent: 0, bad: {}, freed: -1e9 }, FONT_KEEP_MS = 5000, FONT_WAIT_MS = 2500, FONT_PIECE = 1048576, FONT_LATE_MS = 60000;
  function ftCap() { return !!(NC.on && NC.caps && NC.caps.fonts === true && tc && typeof tc.bin === 'function'); }
  function ftReset() { clearTimeout(FT.t); if (FT.cur) clearTimeout(FT.cur.t); FT.m = {}; FT.cur = null; FT.t = 0; FT.bad = {}; ftWake(); }
  function ftBusy() { for (var k in FT.m) { var e = FT.m[k]; if (e.st === 1 || (e.st === 0 && (e.font || (e.w && e.w.loading)))) return true; } return false; }   // st: 0 waiting for its turn (or for the page to load the font), 1 on its way, 2 there, -1 refused
  function ftWake() { if (ftBusy()) return; var w = FT.w; FT.w = []; for (var i = 0; i < w.length; i++) w[i](); }
  function ftClose(e) { if (e.key >= 0 && (e.st === 1 || e.st === 2)) { send({ t: 'font.close', key: e.key }); FT.freed = nowMs(); } if (FT.cur === e) { clearTimeout(e.t); FT.cur = null; } e.st = -2; }
  /** The kit's own fonts against what the engine has: what is missing goes, what nothing plays any more is freed. Called with every look at the kit and when the page has loaded or dropped a font. */
  NC.fonts = function (api) {
    if (api) FT.api = api; if (!ftCap() || !FT.api || !FT.api.sfWanted || down()) return;
    var W = FT.api.sfWanted(), want = {}, i, k, e, t = nowMs(), next = Infinity, refit = false;
    for (i = 0; i < W.length; i++) {
      var w = W[i]; want[w.name] = 1; e = FT.m[w.name];
      if (e && e.font && e.font !== w.font) { if (e.st === 2) refit = true; ftClose(e); e = null; delete FT.m[w.name]; }   // removed from the device, or loaded again with other contents
      if (!e) e = FT.m[w.name] = { name: w.name, st: 0, key: -1, tries: 0 };
      e.font = w.font; e.w = w; e.idle = 0;
    }
    for (k in FT.m) { e = FT.m[k]; if (want[k]) continue; if (e.st < 1) { delete FT.m[k]; continue; } if (!e.idle) e.idle = t; if (t - e.idle >= FONT_KEEP_MS) { ftClose(e); delete FT.m[k]; ftRetry(); } else next = Math.min(next, e.idle + FONT_KEEP_MS - t); }
    if (refit) { send({ t: 'fit' }); ftRetry(); }   // (a pad has lost its font: the verdict says so)
    if (next < Infinity && !FT.t) FT.t = setTimeout(function () { FT.t = 0; NC.fonts(); }, next + 20);
    ftPump(); ftWake();
  };
  NC.fontsAgain = function () { if (!ftCap()) return; ftRetry(); ftPump(); };   // PLAY, a changed kit: there may be room now (big samples taken out)
  function ftRetry() { for (var k in FT.m) if (FT.m[k].st === -1 && FT.m[k].room) { FT.m[k].st = 0; FT.m[k].tries = 0; } }   // room was made: what did not fit is asked for again
  function ftPump() {
    if (FT.cur || !ftCap() || down()) return;
    for (var k in FT.m) {
      var e = FT.m[k]; if (e.st !== 0 || !e.font) continue;
      if (e.at > nowMs()) continue;
      var c = null; try { c = e.w.cut(); } catch (x) { log('native core client: SoundFont', x); }
      if (!c) { ftFail(e, 'it has no sound for that preset'); continue; }
      e.st = 1; e.c = c; e.key = ++FT.n; e.o = 0; e.fly = 0; FT.cur = e; FT.sent++; ftLate(e);
      send({ t: 'font.open', key: e.key, name: e.name, n: c.n, pcm: c.pcm }); return;
    }
  }
  function ftLate(e) { clearTimeout(e.t); e.t = setTimeout(function () { if (FT.cur === e) { ftClose(e); ftFail(e, 'the engine did not answer'); ftPump(); } }, FONT_LATE_MS); }
  function mb(b) { return b < 1e6 ? 'under 1 MB' : Math.round(b / 1048576) + ' MB'; }
  function ftFail(e, why, room) {
    e.st = -1; e.why = 'the SoundFont \u201c' + (e.w && e.w.label || 'SoundFont') + '\u201d ' + why; e.room = !!room; e.c = null; log('native core client: ' + e.name + ': ' + why);
    if (playSent && !FT.bad[e.name]) { FT.bad[e.name] = 1; try { host.toast('A pad can\u2019t play live: ' + e.why + '.', 4500); } catch (x) { /* ignore */ } }
    ftWake();
  }
  function onFont(m) {
    var e = FT.cur; if (!e || m.key !== e.key) return;   // (one given up meanwhile)
    if (m.rc) {
      clearTimeout(e.t); FT.cur = null; if (m.o != null || m.st === 2) send({ t: 'font.close', key: e.key });
      if (m.rc === -8 && ++e.tries < 40) { FT.freed = nowMs(); e.st = 0; e.at = nowMs() + 250; setTimeout(ftPump, 270); return; }   // busy: again
      if (m.rc === -2) { e.st = 0; return; }                                                                   // the engine is down: all of it again when it is back
      if (m.rc === -4 && nowMs() - FT.freed < 10000 && ++e.tries < 20) { e.st = 0; e.at = nowMs() + 500; setTimeout(ftPump, 520); return; }   // a font was freed a moment ago: its samples go when its last note has ended
      if (m.rc === -4) ftFail(e, 'needs ' + (e.c && e.c.pcm ? mb(e.c.pcm) : 'more memory') + (e.c && e.c.pcm ? ' and the engine has about ' + mb(+m.room || 0) + ' left for it' : ' than the engine has'), true);
      else ftFail(e, m.rc === -5 ? 'found no memory' : m.rc === -7 ? 'could not be read' : 'was refused (rc ' + m.rc + ')', m.rc === -5);
      ftPump(); return;
    }
    if (m.st === 2) { clearTimeout(e.t); FT.cur = null; e.st = 2; e.c = null; e.held = +m.held || 0; delete FT.bad[e.name]; send({ t: 'fit' }); ftPump(); if (!ftBusy()) setTimeout(ftWake, 400); return; }   // (the waiters go on with the `fit` event; without one, a moment later)
    if (m.o != null) e.fly--;
    ftLate(e); ftData(e);
  }
  function ftData(e) {
    while (e.fly < 2 && e.o < e.c.n) {
      var o = e.o, b = e.c.read(o, FONT_PIECE); e.o += b.length; e.fly++;
      try { tc.bin({ t: 'font.data', key: e.key, o: o, n: b.length }, b.buffer); } catch (x) { ftClose(e); ftFail(e, 'could not be sent'); ftPump(); return; }
    }
  }
  /** Resolves when no own font is on its way any more, or after `ms`. */
  NC.whenFonts = function (ms) { if (!ftCap() || !ftBusy()) return Promise.resolve(); return new Promise(function (res) { var d = false, f = function () { if (!d) { d = true; clearTimeout(t); res(); } }, t = setTimeout(f, ms); FT.w.push(f); }); };
  NC.fontStats = function () { var o = { sent: FT.sent, ready: 0, busy: 0, bad: [], held: 0 }; for (var k in FT.m) { var e = FT.m[k]; if (e.st === 2) { o.ready++; o.held += e.held; } else if (e.st === -1) o.bad.push(e.why); else o.busy++; } return o; };
  var FONT_RE = /SoundFont file of your own/;
  function fontWait(r) { return FONT_RE.test(String(r)) && ftCap() && ftBusy(); }
  function fontWhy(r) { if (!FONT_RE.test(String(r)) || !ftCap()) return ''; var late = ''; for (var k in FT.m) { var e = FT.m[k]; if (e.st === -1) return e.why; if (e.st === 1 || e.st === 0) late = e.font ? 'the SoundFont \u201c' + e.w.label + '\u201d is still on its way to it' : 'the SoundFont \u201c' + e.w.label + '\u201d is not on this device'; } return late; }

  // A verdict that is not ok: the old engine plays this PLAY. The page's own code runs from the top of tStart (host.fallback stops the stand-in first).
  function handBack(mode, o, tok) { if (tok === playTok) { playTok++; playSent = false; active = false; watch(false); lfPage(); host.fallback(mode, o); } }   // (build 809: Link follow off before the page's engine starts)

  // The song as the shell is to hold it. `ask`, so the reply is the verdict (G14). Keys in this order: the shell reads `t` and `title` from the head, `rev` and `id` from the tail.
  function publish() {
    if (inflight) return inflight.then(function () { return stale() ? publish() : verdict; });
    if (down()) return Promise.resolve(verdict);
    var rev = ++revN, ver = host.songVer(), sref = host.S(), mine = { rev: rev, ver: ver, sref: sref, ok: false, pending: true, reasons: [], warn: [], fxt: fxTracks(sref) };
    sentRef = sref; sentVer = ver; verdict = mine; lastPubAt = nowMs();
    try { mine.snap = liveSnap(L.sent); } catch (e) { mine.snap = null; log('native core client: live snapshot failed', e); }   // PC4: what the core holds once this song is accepted
    try { sendLxp(host.lxp ? host.lxp() | 0 : 0); } catch (e) { /* ignore */ }
    var msg;
    try { msg = { t: 'song.load', title: host.title ? host.title() : '', S: sref, vars: host.vars(), rev: rev }; }
    catch (e) { log('native core client: song.load not made', e); return Promise.resolve(settleV(mine, false, ['no-verdict'], [])); }
    var p = askWithin(msg, ASK_MS).then(function (r) { return onReply(mine, r); }, function (e) {
      log('native core client: song.load got no answer', e); return settleV(mine, false, ['no-verdict'], []); });
    inflight = p; p.then(function () { if (inflight === p) inflight = null; });
    return p;
  }
  // ask() has its own 5 s timeout in the bridge (CORE-BRIDGE 2); this one is for a shell that does not: no answer, no verdict.
  function askWithin(msg, ms) {
    return new Promise(function (res, rej) {
      var t = setTimeout(function () { rej(new Error('no verdict within ' + ms + ' ms')); }, ms + 250);
      Promise.resolve().then(function () { var t0 = nowMs(), p = tc.ask(msg, ms); sendCost = nowMs() - t0; return p; }).then(function (r) { clearTimeout(t); res(r); }, function (e) { clearTimeout(t); rej(e); });
    });
  }
  // PLAY: the song as it is now. Already published and answered for this version: that answer; else publish now (the debounce timer is cancelled).
  function verdictNow() {
    clearTimeout(publishT); publishT = 0;
    if (current()) return Promise.resolve(verdict);
    if (stale() || !verdict || (!verdict.pending && noVerdict(verdict))) return publish();
    return awaitVerdict(verdict);
  }
  function awaitVerdict(v) {
    if (!v.pending) return Promise.resolve(v);
    return new Promise(function (res) { waiters.push({ v: v, res: res }); });
  }
  function onReply(mine, r) {
    if (mine !== verdict) return settleV(mine, false, ['the native engine restarted'], []);   // the engine went down and came back meanwhile: this answer is for nothing
    if (r && r.pending) {   // no kit yet: not a verdict. The shell sends a `fit` event after kit.load; wait for it (5 s), else no verdict.
      var p = awaitVerdict(mine);
      setTimeout(function () { if (mine.pending) settleV(mine, false, ['no-verdict'], []); }, ASK_MS);
      return p;
    }
    var ok = !!(r && r.ok && !r.err), reasons = r && r.reasons && r.reasons.length ? r.reasons.slice() : (r && r.err ? [String(r.err)] : []);
    if (!ok && !reasons.length) reasons = ['the native engine cannot play this song'];
    return settleV(mine, ok, ok ? [] : reasons, r && r.warn ? r.warn.slice() : []);
  }
  function settleV(v, ok, reasons, warn) {
    v.ok = ok; v.pending = false; v.reasons = reasons; v.warn = warn;
    if (v === verdict && !(reasons[0] === 'no-verdict' || reasons[0] === 'no-kit')) { CK.fit = { sref: v.sref, ok: !!ok }; try { ckNote(); } catch (e) { /* ignore */ } }   // MIDI CLOCK FOLLOW: the song's latest settled fit (a timeout or a missing kit is no answer; a superseded ask's late answer is none either)
    if (ok && v === verdict) fxHeld(v.fxt || []);   // a song accepted while playing swaps its effects in (or the shell's own Play will)
    if (ok && v === verdict) liveAccepted(v);   // PC4: the core now holds exactly this song: the diff baseline
    var rest = []; for (var i = 0; i < waiters.length; i++) { if (waiters[i].v === v) waiters[i].res(v); else rest.push(waiters[i]); } waiters = rest;
    // an edit that the shell refused while the old version plays on
    if (!ok && playSent && v === verdict && !fontWait(reasons[0]) && !(fontWhy(reasons[0]) && Object.keys(FT.bad).length)) { try { host.toast('That change can’t play live: ' + userWhy(reasonText(v)) + '. The song keeps playing as before.', 4000); } catch (e) { /* ignore */ } }
    return v;
  }

  function sendPlay(mode, o) {
    var m = { t: 'play', mode: mode === 'sect' || mode === 'phrase' ? mode : 'song', row: mode === 'song' ? (o.row | 0) : 0, seed: (Date.now() % 2147483647) | 0 };
    if (o.track != null) m.track = o.track | 0;
    if (o.sect != null) m.sect = o.sect | 0;
    if (o.phrase != null) m.phrase = o.phrase | 0;
    if (o.loop && o.loop.y0 != null) m.loop = { y0: o.loop.y0 | 0, y1: (o.loop.y1 != null ? o.loop.y1 : o.loop.y0) | 0 };
    if (o.only && o.only.length != null) m.only = Array.prototype.slice.call(o.only);
    try { if (host.pdc) { var pm = host.pdc(); if (pm === 0 || pm === 1 || pm === 2) { m.pdc = pm; L.pdc = pm; } } } catch (e) { /* ignore */ }   // PC4: the latency compensation mode goes with PLAY
    try { var ci = host.countIn ? host.countIn() | 0 : 0; if (ci > 0 && NC.countInOk()) m.ci = Math.min(8, ci); } catch (e) { /* ignore */ }   // REC-NATIVE: the COUNT-IN in beats; the engine clicks it and starts the song after it (only with caps.countIn)
    try { lfNote(); } catch (e) { /* ignore */ }   // build 805: Link follow goes BEFORE `play` (a no-op when nothing changed)
    lastRun = { mode: m.mode, loop: !!m.loop, only: !!m.only };
    fxHeld(fxTracks(host.S()));   // the PLAY plans the song's effects in the core
    PH.mode = m.mode; PH.sect = m.sect != null ? m.sect : -1;   // PC5: where a row's `sect` comes from (song: the song grid; a section: the one playing)
    metNote(false); llNote(false); playSent = true; active = false; send(m); liveSoon(); mtrNote(false);   // NC: the click's setting goes BEFORE `play`
    try { if (host.played) host.played(); } catch (e) { /* ignore */ }   // the page's header countdown anchors here (display only)
    // the live state the JS core got at PLAY: PERFORM, the look-ahead, the tempo set while waiting
    try { var pf = host.perf && host.perf(); if (pf) NC.perf(pf); } catch (e) { /* ignore */ }
    if (NC.pendBpm != null) { var b = NC.pendBpm; NC.pendBpm = null; NC.bpm(b); }
    lead(true);
  }
  // The look-ahead as coreLead does it: 0.25 s for the first 1.5 s, then 0.10 (build 835: was 0.6 / 0.25; the screen off: growing to 1.2 s). The shell may ignore it.
  // A port's Output delay sends its notes that much early, so the steady value covers the largest one (+ 50 ms HUMAN TIME + 50 ms), at most 0.30.
  var gearMs = 0;
  function steadyLead() { return gearMs > 0 ? Math.min(0.30, (gearMs + 100) / 1000) : 0.10; }
  function lead(first) {
    clearTimeout(leadT); leadT = 0; if (!playSent) return;
    if (first) { send({ t: 'lead', s: Math.max(0.25, steadyLead()) }); leadT = setTimeout(function () { lead(false); }, 1500); return; }
    var hidden = typeof document !== 'undefined' && document.hidden;
    if (!hidden) { send({ t: 'lead', s: steadyLead() }); return; }
    var s = 0.25; (function up() { if (!playSent || !document.hidden) return; s = Math.min(1.2, s + 0.2); send({ t: 'lead', s: s }); if (s < 1.2) leadT = setTimeout(up, 200); })();
  }
  function onVisible() { quietUntil = nowMs() + 3000; if (playSent) lead(false); }

  // While a native PLAY runs the engine's `clock` must keep coming; a fatal `err` or a silent engine stops the transport and says so (4.6, U37 D14: stop and tell).
  function watch(on) {
    clearInterval(watchT); watchT = 0; clearInterval(kitFastT); kitFastT = 0; ntReport(); phReset();   // PC5: a stop, fall-back, engine change or new PLAY: rows waiting for the clock and the repeat list go
    lastTick = on ? nowMs() : 0;
    mtrNote(false);   // M5: every stop, fall-back, engine change and PLAY start passes here: the meter wish is looked at again (off when nothing plays natively)
    if (on && padSetCap()) kitFastT = setInterval(NC.kitWatch, PADSET_LOOK_MS);   // per-pad live update: a preset pick is looked for every ~80 ms, not every 500 ms
    if (on) watchT = setInterval(function () {
      NC.kitWatch();   // build 767: a live pad's preset / knob edited while the engine plays
      mtrNote(false);   // M5: the page's meterHold() can change under a running PLAY (Settings > METERS)
      var n = nowMs(), late = lastTick && n - lastTick > TICK_LATE_MS; lastTick = n;
      if (late) { quietUntil = n + 600; return; }   // the page's main thread was busy: the `clock` events are still queued, not missing. Skip this round, wait one more period
      if (typeof document !== 'undefined' && document.hidden) quietUntil = n + 3000;   // the screen off: the page's timers and events run late, not the engine
      if (n < quietUntil) return;
      if (lastClock && n - lastClock > BEAT_LOST_MS) died('the engine stopped answering');
    }, 500);
  }
  function died(why) {
    lost = true;   // not engineUp=false: a `clock` event proves the engine alive after all
    var was = active || playSent, sent = playSent;   // (a PLAY waiting for its verdict counts too)
    if (was) failed = { ref: host.S() };
    playTok++; playSent = false; active = false; watch(false); clearTimeout(leadT); leadT = 0;
    if (sent && tc) send({ t: 'stop' });   // best effort: the engine may only have been late
    if (was) { host.stopped(); host.toast('Audio engine stopped (' + userWhy(why) + '). Press PLAY to continue.', 5000); }
  }

  // ---- events from the shell ----------------------------------------------------------------------------------------------------------
  function subscribe() {
    if (!tc || typeof tc.on !== 'function') return;
    var on = function (t, fn) { tc.on(t, fn); offs.push(function () { if (typeof tc.off === 'function') tc.off(t, fn); }); };
    on('clock', function (m) { lastClock = nowMs(); lost = false; if (FXH.owed && lastClock - FXH.at >= FXH_SEEN_MS) FXH.owed = 0; if (m && m.sr && m.sr !== NC.sr && m.sr > 0) { /* a rate change arrives with engine / device events: handled there */ } phClock(m); if (m && typeof m.load === 'number') { try { if (host && host.cpuIn) host.cpuIn(m.load, m.loadAvg); } catch (e) { /* ignore */ } } });
    if (notesCap()) on('notes', phNotes);   // N3: only with caps.notes
    on('rows', phRows); on('pos', function (m) { if (m && m.bpm > 0) PH.bpm = +m.bpm; });   // PC5: the playhead (rows = where each track is, pos = the tempo)
    if (dryCap()) on('dry.lvl', onDryLvl);   // N2: the dry notes' level (the Synth page's meter)
    on('meters', onMeters);   // build 722: the 70-float track / master record (the shell asks the core for 30 Hz at each PLAY); not behind caps.meters2
    if (meters2()) { on('fx.lvl', function (m) { NT.fxLvl++; onFxLvl(m); }); on('fx.dyn', function (m) { NT.fxDyn++; onFxDyn(m); }); on('ch.lvl', onChLvl); on('master.lvl', onMstLvl); }   // M5: only with caps.meters2
    if (fxHoldCap()) on('fx.tel', onFxTel);   // ML: only with caps.fxHold
    on('chains.resample.chunk', onRsChunk); on('chains.resample', onResample);   // build 798: only the native engine sends these
    if (fxStateCap()) on('fx.state', onFxState);   // build 770: only with caps.fxState
    h7Subscribe(on);   // PC7: dev / rec / rec.done / midi.ports / midi.in, only for the caps the shell says
    filesSubscribe(on);   // build 800: file.opened (a .thunder tapped in the Android shell's file manager), then file.ready
    on('recovery', onRecovery); rcvStart();   // PC6: the shell holds a copy of unsaved work from last time; the puts of this time
    on('song', function (m) { if (m && m.rev != null) songHeard = m.rev; });
    if (renderCap()) on('render', onRender);   // build 808: the native render's progress and end (only with caps.nativeRender)
    on('fit', function (m) {   // the shell's verdict again (after kit.load, after lxp): for the song last sent
      if (!m || !verdict || m.rev !== verdict.rev) return;
      if (m.pending) return;
      var reasons = m.reasonTexts && m.reasonTexts.length ? m.reasonTexts.slice() : [];
      settleV(verdict, !!m.ok, m.ok ? [] : (reasons.length ? reasons : ['the native engine cannot play this song']), m.warn ? m.warn.slice() : []);
      FT.refused = {}; if (m.reasons) for (var fi = 0; fi < m.reasons.length; fi++) { var fr = m.reasons[fi], fp = fr && fr.code === 'font' && /^pad (\d+)/.exec(fr.text || ''); if (fp) FT.refused[fp[1]] = 1; }
      ftWake();   // N5: the verdict with the font that just arrived
    });
    on('font', onFont);   // N5: only a shell with caps.fonts sends it
    on('err', function (m) {
      if (!m) return;
      if (m.where === 'note.on' || m.where === 'note.off') { onNoteErr(m); return; }
      if (m.where === 'live.ready') return;   // build 807: an older shell does not know it (it has no caps.livePad either, so it is never asked)
      if (m.where === 'waves.edit') { onWavesEditErr(m); return; }   // build 803: a refused waves.edit is that edit only
      if (m.where === 'chains.tel') { onChTelErr(m); return; }   // build 803: and chains.tel the read-outs only
      if (m.where === 'scope.want') { onScopeErr(m); return; }   // build 802: a refused scope.want is the scope only   // build 801: a refused hand-played note is that note only
      if (m.fatal) return died('' + (m.where || 'error'));
      if (errN++ < 30) try { if (host.pbLog) host.pbLog('native engine: ' + (m.where || '?') + ': ' + (m.msg || '')); } catch (e) { /* ignore */ }   // non-fatal: the playback report only
    });
    on('scope', onScope);
    if (clipCap()) { on('player.clip', onClip); on('player.pos', onClipPos); }   // N4: the buffer player
    if (dryCap()) on('dry.live', onDryLive);   // N3: which pads play their live engine on dry notes
    on('live.ready', onLiveReady);   // build 807: which live-engine pads a note.on plays, per track (caps.livePad)
    on('chains.tel', onChTel);   // build 803: the chains screen's read-outs from the native engine   // build 802: the master's samples for the scope / spectrum screens
    on('engine', function (m) {
      if (!m) return;
      if (m.up === false) {   // being rebuilt: a song playing stops (the shell has stopped it), nothing is sent until it is up
        var was = active || playSent; engineUp = false; PH.have = false; verdict = null; sentRef = null; inflight = null; playTok++; playSent = false; active = false; watch(false); liveReset(); fxForget(); CK.sent = false; LF.sent = false; noteReset(); scopeDown(); chTelDown();   // (the shell's follow is off again with the engine)
        if (was) { host.stopped(); host.toast('Audio engine restarting. Press PLAY in a moment.', 3000); }
        return; }
      if (m.up === true) {   // rebuilt (engine.reset, a device change): the song goes again (PC2 re-sends the kit and pads itself on this event)
        var wasPl = active || playSent; if (wasPl) { playTok++; playSent = false; active = false; watch(false); try { host.stopped(); } catch (e) { /* ignore */ } }   // a rebuilt engine plays nothing (it went down without a `device` / `engine up:false` the page saw): the transport shows stopped
        lastRun = null;
        engineUp = true; lost = false; lastClock = nowMs(); lxpSent = 0; verdict = null; sentRef = null; inflight = null; failed = null; liveReset(); fxForget(); noteReset(); scopeUp(); chTelDown(); lpAsk();   // PC4: a rebuilt core holds nothing: the baseline is unknown until its song is accepted
        h7EngineUp();   // PC7: the shell's MIDI manager is rebuilt with the engine: the ports config goes again
        MET.sent = null; LL.sent = null; IFD.sent = null; CK.sent = false; LF.sent = false; MTR.sent = null; mtrNote(true);   // M5: nor does it hold the meter wish: the whole state again (all off, no PLAY runs)
        telResend();   // ML: nor the pump windows' watchings
        var rate = m.sr && m.sr > 0 && m.sr !== NC.sr; if (rate) NC.sr = m.sr;
        if (rate) { try { host.prerender && host.prerender(); } catch (e) { /* ignore */ } }
        publish();
      }
    });
    on('device', function (m) {   // headphones pulled, audio focus lost, the output rebuilt: the shell has stopped; the page shows its transport stopped
      if (m && m.resumed && !m.stopped) { NC.adopt(m); return; }   // the shell played the run again by itself (a transient focus loss ended)
      if (!m || !m.stopped) return;
      if (m.sr && m.sr > 0 && m.sr !== NC.sr){ NC.sr = m.sr; try { host.prerender && host.prerender(); } catch (e) { /* ignore */ } }
      var was = active || playSent; playTok++; playSent = false; active = false; watch(false);
      if (was){ host.stopped(); var T = { media: 'Stop was pressed on the notification', noisy: 'headphones were unplugged', focus: 'another app took the audio', stream: 'audio output changed' }; host.toast('Stopped: ' + (T[m.reason] || 'audio output changed') + '.', 3000); }
    });
    on('pos', onCorePos);   // MIDI CLOCK FOLLOW: a play the core started on its own is adopted at the first row
    on('pos', function (m) { if (playSent && host.pos) { try { host.pos(m); } catch (e) { /* ignore */ } } });   // the engine's playhead {row, step}: the page's header countdown reads it (display only)
    on('state', function (m) { onCoreState(m); if (m && m.state === 'stopped' && m.arg === 1 && playSent) { playTok++; playSent = false; active = false; watch(false); host.stopped(); } });   // the song ran out (live.h STOPPED arg 1)
    if (typeof document !== 'undefined' && document.addEventListener) { document.addEventListener('visibilitychange', onVisible); offs.push(function () { document.removeEventListener('visibilitychange', onVisible); }); }
  }

  // The stand-in for the page's sequencer while the engine plays (coreStart makes the same): the page reads its tempo and clock and sets the tempo and the loop through it.
  function standIn() {
    var P = { time: 0, tks: 6, base: null, btT: null, _bpm: 120, _alive: true, alive: function () { return this._alive; }, step: function () { return { t: this.time, evs: [], pos: null }; },
      setLoop: function (l) { NC.loop(l); } };
    Object.defineProperty(P, 'bpm', { get: function () { return this._bpm; }, set: function (v) { this._bpm = v; NC.bpm(v); } });
    return P;
  }

  function off(why) {
    NC.on = false; NC.sr = 0; NC.reason = why;
    log('native core client: off (' + why + ')'); plog('off (' + why + ') at ' + ms(nowMs()));
    return false;
  }

  function settle(v) { if (!NC.ready) NC.ready = Promise.resolve(v); return v; }

  function num(x, lo, hi, dflt) { x = +x; return isFinite(x) && x >= lo && x <= hi ? x : dflt; }

  // The reply is {t:'reply', id, v, core, caps, sr?, outLat?, host?, maxPadBytes?, maxSongBytes?} (G1 fields are additive).
  // The hello ask, with its bookkeeping. One in flight at a time; after a failure one timed retry (the bridge event retries too).
  function askHello() {
    if (D.asking) return NC.ready || Promise.resolve(false);
    D.asking = true; D.tries++; D.helloAt = nowMs();
    return tc.ask({ t: 'hello', v: BRIDGE_V, live: true, app: typeof host.build === 'function' ? host.build() : 0 }, HELLO_MS)
      .then(function (r) { D.asking = false; D.replyAt = nowMs(); return onHello(r); }, function (e) {
        D.asking = false; var ok = off('hello failed: ' + (e && e.message ? e.message : e));
        if (D.tries < 3) { clearTimeout(D.retryT); D.retryT = setTimeout(function () { if (!NC.on && !D.asking && tc) askHello(); }, 3000); }
        return ok; });
  }

  function onHello(r) {
    if (!r || typeof r !== 'object') return off('empty hello reply');
    if (r.err) return off('the shell refused the hello: ' + r.err);
    if (r.v !== BRIDGE_V) return off('bridge version ' + r.v + ' (this page speaks ' + BRIDGE_V + ')');
    var caps = r.caps || (tc && tc.caps) || null;
    if (!caps || !caps.nativeAudio) return off('shell has no native audio');
    var sr = num(r.sr, 8000, 384000, 0);
    if (!sr) return off('hello reply has no sample rate');   // an N0 shell (no G1 yet): stay on the page's own engine
    NC.caps = caps; NC.core = String(r.core || '');
    NC.sr = sr; NC.outLat = num(r.outLat, 0, 1e7, 0);
    NC.hostName = String(r.host || (tc && tc.host) || '');
    NC.shellBuild = r.build != null ? String(r.build) : r.appBuild != null ? String(r.appBuild) : r.ver != null ? String(r.ver) : '';   // 5 Dec: for the playback report's native clock block only
    NC.maxPadBytes = num(r.maxPadBytes, 0, 1e12, 0); NC.maxSongBytes = num(r.maxSongBytes, 0, 1e12, 0);
    NC.reason = ''; NC.on = true; engineUp = true; lost = false; lastClock = 0;
    DR.refused = false; NO.refused = false; NO.errN = 0;   // build 801: a fresh hello: note.on is tried again
    WE.refused = false; WE.errN = 0; CT.refused = false; CT.errN = 0; chTelDown();   // build 803: a fresh hello: waves.edit and chains.tel are tried again
    TS.refused = false; TS.errN = 0;   // build 805: and the per-track taps
    SC.refused = false; SC.errN = 0; scopeUp();   // build 802: and scope.want (a shell that has the tap holds none after a hello: the wish goes again)
    LF.sent = false; ckTimer(clockFollowCap() || linkFollowCap());   // MIDI CLOCK FOLLOW: a look every 500 ms (the Sequencer setting has no hook)
    h7Hello(r);   // PC7: the audio / input bodies of the hello reply (an Android shell has none: nothing happens)
    log('native core client: on (' + NC.hostName + ', ' + sr + ' Hz, core ' + NC.core + ')'); plog('on (' + NC.hostName + ', ' + sr + ' Hz, core ' + NC.core + ') at ' + ms(nowMs()) + ', hello answered after ' + ms(D.replyAt - D.helloAt));
    // Pads rendered before the handshake used the page's guess: render them again at the engine's rate, once (design 4.2 step 4).
    try { if (typeof host.prerender === 'function') host.prerender(); } catch (e) { log('native core client: prerender after hello failed', e); }
    try { subscribe(); } catch (e) { log('native core client: subscribe failed', e); }
    lpReset(); lpAsk();   // build 807: the shell's live.ready report (a new page knows none)
    try { if (typeof host.h7Ready === 'function') host.h7Ready(); } catch (e) { log('native core client: h7Ready failed', e); }   // PC7: Settings > Audio / MIDI may now show the shell's devices
    // the kit first (the shell answers a song with `pending` until it has a kit), then the song
    try { var pa = typeof host.padApi === 'function' ? host.padApi() : null; if (pa && typeof NC.kit === 'function') NC.kit(pa); } catch (e) { log('native core client: kit after hello failed', e); }
    try { if (host.songVer) NC.edit(); } catch (e) { /* ignore */ }   // the song goes once, so the first PLAY already has its verdict
    return true;
  }

  /* ---- PC2: pads (N2-PAGE-CLIENT 4.5). The page renders pads (its Worker); the client sends each render to the core:
     put (a COPY: the page keeps cache[i] for its wave display and previews, and a shell may transfer what it is given),
     then buf.use, then buf.free (the shell's put store keeps a buffer until it is freed), then ONE pads.commit 40 ms after the last
     one. Everything goes through one queue, one put in flight at a time, so the order on the port is the order here. ---- */
  var MAX_PAD = 256;          // live.h: pads 0 .. 255
  var COMMIT_MS = 40;         // design 4.5: pads.commit this long after the last buf.use
  var COMMIT_WAIT_MS = 1500;  // how long whenPads() waits for the `pads` event after a commit before it stops waiting
  var BUDGET_FRAC = 0.9;      // design 4.5: over 90 % of maxPadBytes the client stops sending new pads
  var VAR_KEEP = 48e6;        // bytes of variations the client keeps a reference to, to send them again after their pad is replaced (the page's VAR cap)
  var P = {
    api: null, wired: false, gen: 0,
    q: [], running: false, nextId: 1, ver: 0,
    sent: new Map(),          // pad -> {data, data2, sr, bytes, vbytes, ver, kr}: what the core holds
    bytes: 0,                 // bytes held by the core for pads and variations (the budget counts these)
    vars: new Map(),          // 'ii:vk:pad' -> {ii, vk, pad, data, sr, ver (the pad version it went with; 0 = not sent), bytes, sent}
    varKeep: 0, chopSig: new Map(),
    batchN: 0, commitT: 0, commitWait: 0, committed: 0, waiters: [],
    kitSig: '', kitKv: '', kitPend: '', kitT: 0, kitRev: 0, kitRest: '', kitVs: null, psAt: {}, toasted: false,
    idFloor: 1                // put ids below this belong to an engine that has been rebuilt since: the shell's put store was cleared with it
  };
  NC.padProblem = '';         // '' or why a pad could not go to the core ('pad memory ...'): PC3's can() turns it into a fallback reason

  var PADMEM = /limit|memory|too much|budget|\brc -[45]\b/i;   // the shell's text for a refused native call: 'rc -4' E_LIMIT, 'rc -5' E_MEMORY
  function toastOnce(msg) { if (P.toasted) return; P.toasted = true; try { if (P.api && P.api.toast) P.api.toast(msg, 4500); else if (host && host.toast) host.toast(msg, 4500); } catch (e) { /* ignore */ } }
  function problem(why, pad) {
    if (!NC.padProblem) NC.padProblem = why + (pad != null ? ' (pad ' + pad + ')' : '');
    log('native core client: pads: ' + NC.padProblem);
    toastOnce('This song’s pads need more memory than Native (beta) has. Not using it for this song.');
  }
  function listen(t, fn) {
    if (!tc || typeof tc.on !== 'function') return;
    tc.on(t, fn);
    if (typeof tc.off === 'function') offs.push(function () { try { tc.off(t, fn); } catch (e) { /* ignore */ } });
  }
  function wire(api) {
    if (api) P.api = api;
    if (P.wired || !tc) return;
    P.wired = true;
    offs.push(function () { padReset(); P.wired = false; P.api = null; });
    listen('pads', function () { if (!NC.on) return; P.committed++; clearTimeout(P.commitWait); P.commitWait = 0; notify(); });
    listen('err', function (m) {
      if (!NC.on || !m) return;
      var w = String(m.where || ''), msg = String(m.msg || '');
      // A rebuild (dev.open, engine.reset, a lost device) clears the shell's put store. A buf.use we sent for a put that finished just before it reaches the NEW engine, which has no such put: this
      // error is for an id of the earlier engine, and the pads go again on `engine up` anyway. Not a fault (Windows menus sweep: "no put with id N" after an Audio & MIDI change).
      var np = w === 'buf.use' && /no put with id (\d+)/.exec(msg);
      if (np && (+np[1]) < P.idFloor) return;
      // pad.set the shell refused (it holds no kit, or another one than the page believes: an engine reset it missed, a slot it does not have): forget what was sent, so the next look sends the whole kit.load
      if (w === 'pad.set') { log('native core client: pad.set refused: ' + msg + '; the whole kit goes next'); P.kitSig = ''; P.kitKv = ''; P.kitPend = ''; P.kitRest = ''; P.kitVs = null; if (P.api) { try { NC.kit(P.api); } catch (e) { /* the next look */ } } return; }
      if (/^(buf\.use|put|pad\.chop|pads\.commit|buf\.free)$/.test(w)) { log('native core client: pads: err from ' + w + ': ' + msg); if (PADMEM.test(msg)) problem('pad memory'); }
    });
    listen('engine', function (m) {
      if (!NC.on || !m) return;
      if (m.up === false) { padReset(); return; }   // being rebuilt: the core forgets every put and pad; nothing in flight may reach it
      if (m.up === true && P.api) { padReset(); NC.kit(P.api); }
    });   // the shell rebuilt the core (G13): send everything again
  }
  function forget(i) {
    var e = P.sent.get(i); if (!e) return;
    P.bytes -= e.bytes + e.vbytes; P.sent.delete(i); P.chopSig.delete(i);
    P.vars.forEach(function (v, k) { if (v.pad === i) { P.vars.delete(k); P.varKeep -= v.bytes; } });
  }
  function padReset(keepKit) {
    P.gen++; P.q.length = 0; P.running = false; P.idFloor = P.nextId;
    clearTimeout(P.commitT); clearTimeout(P.commitWait); P.commitT = P.commitWait = 0;
    P.sent.clear(); P.vars.clear(); P.chopSig.clear(); P.bytes = 0; P.varKeep = 0; P.batchN = 0; dryFail();
    if (!keepKit) { P.kitSig = ''; P.kitKv = ''; P.kitPend = ''; P.kitRest = ''; P.kitVs = null; P.psAt = {}; } P.toasted = false; NC.padProblem = '';
    var w = P.waiters; P.waiters = []; for (var i = 0; i < w.length; i++) { clearTimeout(w[i].t); w[i].res(false); }
  }
  function limitBytes() { return NC.maxPadBytes > 0 ? NC.maxPadBytes * BUDGET_FRAC : 0; }
  function idle() { return !P.running && !P.q.length && !P.commitT && !P.commitWait; }
  function notify() {
    if (!idle() || !P.waiters.length) return;
    var w = P.waiters; P.waiters = []; for (var i = 0; i < w.length; i++) { clearTimeout(w[i].t); w[i].res(true); }
  }
  function enqueue(op) {
    if (op.k === 'pad') { for (var i = 0; i < P.q.length; i++) { var o = P.q[i]; if (o.k === 'pad' && o.pad === op.pad && o.data === op.data && o.data2 === op.data2) return; } }
    if (op.k === 'var' || op.k === 'chop') { for (var j = 0; j < P.q.length; j++) { var p = P.q[j]; if (p.k === op.k && p.key === op.key) return; } }
    op.gen = P.gen; P.q.push(op); pump();
  }
  function pump() {
    if (P.running) return;
    if (DW.length) dryPump();   // N2: dry notes waiting for a pad: nothing is in flight here, so its commit can go now
    if (!P.q.length) {
      if (P.batchN > 0 && !P.commitT) P.commitT = setTimeout(commit, COMMIT_MS);
      notify(); return;
    }
    clearTimeout(P.commitT); P.commitT = 0;
    P.running = true;
    var op = P.q.shift(), gen = P.gen, pr;
    try { pr = runOp(op); } catch (e) { pr = Promise.reject(e); }
    Promise.resolve(pr).then(null, function (e) { opFailed(op, e); }).then(function () { if (gen !== P.gen) return; P.running = false; pump(); });
  }
  function commit() {
    P.commitT = 0; if (!NC.on || !tc || P.batchN <= 0) { notify(); return; }
    var n = P.batchN; P.batchN = 0;
    tc.send({ t: 'pads.commit', n: n }); P.sent.forEach(function (e) { e.cm = 1; });
    clearTimeout(P.commitWait); P.commitWait = setTimeout(function () { P.commitWait = 0; notify(); }, COMMIT_WAIT_MS);   // the `pads` event ends the wait sooner
  }
  function opFailed(op, e) {
    var msg = e && e.message ? e.message : String(e);
    log('native core client: pads: ' + op.k + (op.pad != null ? ' ' + op.pad : '') + ' failed: ' + msg);
    if (PADMEM.test(msg)) problem('pad memory', op.pad);
  }
  // put the audio (copies), one in flight; the N0 shim's form (one mono Float32Array) only for host 'android-n0' (G2)
  function putCopy(id, sr, chans, frames) {
    if (typeof tc.put !== 'function') return Promise.reject(new Error('this shell has no put'));
    if (NC.hostName === 'android-n0') {
      var mono = chans[0];
      if (chans.length > 1) { for (var k = 0; k < frames; k++) mono[k] = (chans[0][k] + chans[1][k]) * 0.5; }
      return tc.put(id, mono, 1 << 20);
    }
    return tc.put(id, { sr: sr, ch: chans.length, frames: frames }, chans);
  }
  function runOp(op) {
    if (!NC.on || !tc) return;
    if (op.k === 'pad') return runPad(op);
    if (op.k === 'var') return runVar(op);
    if (op.k === 'chop') return runChop(op);
    if (op.k === 'rm') { if (op.raw || P.sent.has(op.pad)) { forget(op.pad); tc.send({ t: 'buf.use', id: -1, pad: op.pad, layer: 0, kind: 'pad', frames: 0 }); P.batchN++; } }
  }
  function runPad(op) {
    var c = P.api && P.api.cache ? P.api.cache(op.pad) : null;
    if (!c || c.data !== op.data) return;                       // a newer render (its own op follows) or a removal (its own op follows)
    var ch = c.data2 && c.data2.length === c.data.length ? 2 : 1, frames = c.data.length, bytes = frames * 4 * ch, old = P.sent.get(op.pad);
    if (old && old.data === op.data && old.data2 === (op.data2 || null) && old.sr === c.sr) return;   // asked for twice while the first was on its way (N2: a dry note asks too): it is there
    if (NC.padProblem) return;                                  // over budget once: no new pads (the song falls back at its next PLAY)
    var lim = limitBytes();
    if (lim && P.bytes - (old ? old.bytes + old.vbytes : 0) + bytes > lim) { problem('pad memory', op.pad); return; }   // stop sending new pads (design 4.5)
    var chans = [c.data.slice()]; if (ch === 2) chans.push(c.data2.slice());   // COPIES: the page keeps cache[i]; a shell may transfer what put gets
    var id = P.nextId++, gen = op.gen;
    return putCopy(id, c.sr, chans, frames).then(function () {
      if (gen !== P.gen || !NC.on) { tc.send({ t: 'buf.free', id: id }); return; }
      tc.send({ t: 'buf.use', id: id, pad: op.pad, layer: 0, kind: 'pad' });
      tc.send({ t: 'buf.free', id: id });
      var prev = P.sent.get(op.pad);                             // the core drops a pad's variations and chop data when its audio changes: ours go again below
      if (prev) P.bytes -= prev.bytes + prev.vbytes;
      P.chopSig.delete(op.pad);
      P.sent.set(op.pad, { data: op.data, data2: op.data2, sr: c.sr, bytes: bytes, vbytes: 0, ver: ++P.ver, kr: P.kitRev }); P.bytes += bytes; P.batchN++;
      P.vars.forEach(function (v, key) { if (v.pad === op.pad) { v.sent = 0; enqueue({ k: 'var', key: key }); } });
      enqueue({ k: 'chop', pad: op.pad, key: 'c' + op.pad });
    });
  }
  function runVar(op) {
    var v = P.vars.get(op.key), e = v && P.sent.get(v.pad);
    if (!v || !e || v.sent === e.ver) return;
    if (NC.padProblem) return;
    var bytes = v.data.length * 4, lim = limitBytes();
    if (lim && P.bytes + bytes > lim) { problem('pad memory', v.pad); return; }
    var id = P.nextId++, gen = op.gen;
    return putCopy(id, v.sr, [v.data.slice()], v.data.length).then(function () {
      if (gen !== P.gen || !NC.on) { tc.send({ t: 'buf.free', id: id }); return; }
      var e2 = P.sent.get(v.pad); if (!e2 || P.vars.get(op.key) !== v) { tc.send({ t: 'buf.free', id: id }); return; }
      tc.send({ t: 'buf.use', id: id, pad: v.pad, layer: 0, kind: 'var', ii: v.ii, vk: v.vk });
      tc.send({ t: 'buf.free', id: id });
      v.sent = e2.ver; e2.vbytes += bytes; P.bytes += bytes; P.batchN++;
    });
  }
  function chopMsg(api, i) {
    var c = api.cache(i); if (!c || !c.data) return null;
    var insts = api.insts() || [], I = null, J = null;
    for (var k = 0; k < insts.length; k++) { var x = insts[k]; if (!x || x.pad !== i) continue; if ((x.slc | 0) >= 2 && x.smode) { I = x; break; } if (!J && ((x.slc | 0) >= 2 || (x.sync | 0))) J = x; }
    I = I || J; if (!I) return null;
    var n = Math.max(2, Math.min(64, I.slc | 0)), pts = [];
    if (I.smode && (I.slc | 0) >= 2) pts = api.slicePoints(i, I, c.data, c.sr).slice(0, n).map(function (s) { return Math.round(s * NC.sr); });   // FRAMES at the engine's rate (CORE-BRIDGE 7 G4): the shell divides by its rate (nativePadChop)
    return { t: 'pad.chop', pad: i, loopSecs: api.loopSecs(i, c.data, c.sr), n: n, slices: pts };
  }
  function runChop(op) {
    var i = op.pad, e = P.sent.get(i); if (!e || !P.api) return;
    var m; try { m = chopMsg(P.api, i); } catch (er) { log('native core client: chop failed', er); return; }
    var prev = P.chopSig.get(i);
    if (!m) { if (prev) { P.chopSig.delete(i); tc.send({ t: 'pad.chop', pad: i, loopSecs: 0, n: 2, slices: [] }); P.batchN++; } return; }
    var sig = JSON.stringify(m); if (sig === prev) return;
    P.chopSig.set(i, sig); tc.send(m); P.batchN++;
  }

  // ---- what index.html calls (branches 7 to 10: coreBuf, coreKit, coreKitCheck, coreVar, setSong, setKit). `api` comes from ncPadApi() in the page ----
  // A pad's render landed (or was cleared): send it, or take it out of the core.
  NC.pad = function (i, api) {
    wire(api); i = i | 0; if (!NC.on || i < 0 || i >= MAX_PAD) return;
    var c = P.api && P.api.cache ? P.api.cache(i) : null;
    if (!c || !c.data || !c.data.length) {
      for (var k = P.q.length - 1; k >= 0; k--) if (P.q[k].k === 'pad' && P.q[k].pad === i) P.q.splice(k, 1);
      if (P.sent.has(i)) enqueue({ k: 'rm', pad: i });
      return;
    }
    var e = P.sent.get(i);
    if (e && e.data === c.data && e.data2 === (c.data2 || null) && e.sr === c.sr) return;   // what the core holds already (the page's own test, W:25427)
    enqueue({ k: 'pad', pad: i, data: c.data, data2: c.data2 || null, sr: c.sr });
  };
  // A MUT / GEN variation render (ev = {ii, vk, pad}, rec = {sr, data}): sent after its pad, and again whenever its pad is replaced.
  NC.variation = function (ev, rec) {
    if (!NC.on || !ev || !rec || !rec.data || ev.ii == null || ev.pad == null) return;
    var key = ev.ii + ':' + ev.vk + ':' + ev.pad, old = P.vars.get(key);
    if (old && old.data === rec.data) return;
    if (old) { P.varKeep -= old.bytes; if (old.sent) { var oe = P.sent.get(old.pad); if (oe) { oe.vbytes -= old.bytes; P.bytes -= old.bytes; } } }
    var v = { ii: ev.ii | 0, vk: ev.vk, pad: ev.pad | 0, data: rec.data, sr: rec.sr, bytes: rec.data.length * 4, sent: 0 };
    P.vars.set(key, v); P.varKeep += v.bytes;
    P.vars.forEach(function (x, k) { if (P.varKeep > VAR_KEEP && P.vars.size > 1 && x !== v && !x.sent) { P.vars.delete(k); P.varKeep -= x.bytes; } });
    if (P.sent.has(v.pad)) enqueue({ k: 'var', key: key });   // otherwise it goes when its pad does
  };
  // Every slot of the kit that has a render and that the core does not hold yet (PLAY, a new song, the core rebuilt).
  NC.padsAll = function (api) {
    wire(api); if (!NC.on || !P.api) return;
    for (var i = 0, n = Math.min(MAX_PAD, P.api.nslots ? P.api.nslots() : 0); i < n; i++) NC.pad(i, P.api);
    NC.chopAll(P.api);
  };
  // Chop data of every pad the core holds, again if an instrument's slices or sync changed (cheap: sent only when its text changed).
  NC.chopAll = function (api) { wire(api); if (!NC.on) return; P.sent.forEach(function (e, i) { enqueue({ k: 'chop', pad: i, key: 'c' + i }); }); };
  // PER-PAD LIVE UPDATE (hello caps.padSet; native live.h THUNDER_LIVE_CAP_PADSET): a preset or a knob changes ONE pad's voice and nothing else (the voice list kv, the kit's other members and the number of voices are as they were):
  // the page sends `pad.set {slot, voice, rev}` for the changed slots only, and the shell renders just those pads (the kit.load re-renders every pad: about a second on a big kit). A shell without the cap is never sent it.
  var PADSET_MS = 250;      // a slot that was set less than this ago waits for its text to settle (two looks the same) or for this time: a knob drag sends the first step at once, then about four a second, then the last
  var PADSET_LOOK_MS = 80;  // the look's pace with caps.padSet (the watch's own is 500 ms): a preset pick reaches the shell within about one look
  function padSetCap() { return !!(NC.on && NC.caps && NC.caps.padSet === true); }
  // What the page has now: the voice list (kv), the kit's members other than the voices, each voice's text, and the one signature of it all (the old kit.load rule: any difference).
  function kitLook(api) {
    var kv = api.kitV(), kit = api.kitJSON(), kvS = '', restS = '', vs = null, sig;
    try { kvS = JSON.stringify(kv); } catch (e) { /* below */ }
    try {
      var rest = {}; for (var k in kit) if (k !== 'voices' && Object.prototype.hasOwnProperty.call(kit, k)) rest[k] = kit[k];
      restS = JSON.stringify(rest); vs = Array.isArray(kit.voices) ? kit.voices.map(function (v) { return JSON.stringify(v); }) : null;
      sig = kvS + '|' + restS + '|' + (vs ? vs.join('\u0001') : JSON.stringify(kit.voices));
    } catch (e) { sig = String(nowMs()); vs = null; }   // unserialisable: send it (never keep a stale kit)
    return { kv: kv, kit: kit, kvS: kvS, restS: restS, vs: vs, sig: sig };
  }
  // The slots whose voice text changed while EVERYTHING else is as last sent; null when the shell needs the whole kit (no kit sent yet, a member or the voice list changed, a different number of voices, a voice that is not an object).
  function padSetSlots(L) {
    if (!padSetCap() || !P.kitVs || !L.vs || P.kitRest !== L.restS || P.kitKv !== L.kvS || P.kitVs.length !== L.vs.length) return null;
    var out = [];
    for (var i = 0; i < L.vs.length; i++) {
      if (L.vs[i] === P.kitVs[i]) continue;
      if (i >= MAX_PAD || typeof L.vs[i] !== 'string' || L.vs[i].charAt(0) !== '{' || typeof P.kitVs[i] !== 'string' || P.kitVs[i].charAt(0) !== '{') return null;
      out.push(i);
    }
    return out;
  }
  // The kit's voice list {choke, syn, rel, live, lk, sf} per slot, then the pads. Sent only when it changed (or after a reset).
  NC.kit = function (api, look) {
    wire(api); if (!NC.on || !P.api) return;
    try { NC.fonts(P.api); } catch (e) { log('native core client: SoundFonts', e); }   // N5: before the kit, so the shell knows them soonest
    var L = look; if (!L) { try { L = kitLook(P.api); } catch (e) { log('native core client: kit list failed', e); return; } }
    var kit = L.kit, sig = L.sig;
    // The signature is the slot list AND the voice definitions (30 Nov, the owner: "pad 8 (pmono) cannot be rendered" on a song whose pad 8 is acid: the slot list alone stayed the same when a pad's
    // engine or values changed, or another song with the same slot shape was opened, so the shell kept judging and rendering the OLD kit).
    P.kitT = nowMs();
    if (sig !== P.kitSig) {
      setTimeout(NC.fontsAgain, 0);   // (after this kit has gone)
      var ds = padSetSlots(L);
      if (ds && ds.length) {
        // pad.set per changed slot (the kit's other pads stay as they are in the shell); then forget only THOSE slots' sends, so the page's render of each goes again and wins over the shell's
        P.kitSig = sig; P.kitPend = ''; P.kitVs = L.vs;
        for (var d = 0; d < ds.length; d++) {
          var i = ds[d]; P.kitRev++; P.psAt[i] = P.kitT;
          tc.send({ t: 'pad.set', slot: i, voice: kit.voices[i], rev: P.kitRev });
          var e = P.sent.get(i); if (e) { P.bytes -= e.bytes + e.vbytes; P.sent.delete(i); }
          P.chopSig.delete(i); P.vars.forEach(function (v) { if (v.pad === i) v.sent = 0; });
          for (var q = P.q.length - 1; q >= 0; q--) if (P.q[q].pad === i && (P.q[q].k === 'pad' || P.q[q].k === 'chop')) P.q.splice(q, 1);   // an older render of that pad still waiting: the shell's new one must not be overtaken by it (NC.pad queues the page's current one below)
        }
      } else {
        // kit.load {kit, rev}: the page's kit (voice definitions, no sample data) is what the shell renders pads from (pad_filler renderPads); it answers `kit {empty:[slots]}`. Sent only when the voice list (kv) changed.
        P.kitSig = sig; P.kitKv = L.kvS; P.kitRest = L.restS; P.kitVs = L.vs; P.kitPend = ''; P.kitRev++; tc.send({ t: 'kit.load', kit: kit, rev: P.kitRev });
        // the shell now renders every pad it can, replacing the page's: forget what the core holds (bookkeeping only, no rm), so padsAll puts every pad again and the page's render wins
        P.sent.clear(); P.bytes = 0; P.chopSig.clear(); P.vars.forEach(function (v) { v.sent = 0; });
      }
    }
    NC.padsAll(P.api);
  };
  // The page's look at whether the kit changed while the core plays (coreKitCheck; the client's own watch while a native PLAY runs).
  // A change of the voice list (kv) goes at once. A change of the kit text alone (a live pad's preset or knob: Machine, Bass, Acid, Voice) goes when two looks, one tick apart, see the same text: a knob drag does not re-render every pad in
  // the shell on each step (kit.load = renderPads + applyLivePads: a param update of the running nodes when the pad's kind and tracks are unchanged).
  // With caps.padSet a change of ONE pad's voice goes as pad.set at the FIRST look (no settle) when that slot was not set in the last PADSET_MS; during a drag the next steps wait for the text to settle or PADSET_MS.
  NC.kitCheck = function (api) {
    wire(api); if (!NC.on || !P.api) return;
    var t = nowMs(), fast = padSetCap(); if (t - P.kitT < (fast ? PADSET_LOOK_MS : 200)) return; P.kitT = t;
    try {
      var L = kitLook(P.api);
      if (L.kvS !== P.kitKv) { P.kitPend = ''; return NC.kit(P.api, L); }
      if (L.sig === P.kitSig) { P.kitPend = ''; return; }
      var ds = fast ? padSetSlots(L) : null;
      if (ds && ds.length) {
        var ready = ds.every(function (i) { return t - (P.psAt[i] || 0) >= PADSET_MS; });
        if (ready || P.kitPend === L.sig) { P.kitPend = ''; return NC.kit(P.api, L); }
        P.kitPend = L.sig; return;
      }
      if (P.kitPend !== L.sig) { P.kitPend = L.sig; return; }
      P.kitPend = ''; NC.kit(P.api, L);
    } catch (e) { log('native core client: kit check failed', e); }
  };
  // While a native PLAY runs (the 500 ms watch): the page's coreKitCheck lives in the WASM core's `rows` handler, which a native run never reaches (build 767).
  NC.kitWatch = function () { if (playSent && P.api && P.wired) NC.kitCheck(P.api); };
  // setKit: a new kit. Every pad the core holds goes; the new renders follow through NC.pad.
  NC.newKit = function (api) {
    wire(api); if (!NC.on) return;
    var had = Array.from(P.sent.keys()); padReset();
    for (var k = 0; k < had.length; k++) P.q.push({ k: 'rm', pad: had[k], raw: true, gen: P.gen });
    pump();
  };
  /* WHICH TRACKS (0..31; 32 = the master, S.mfx) the core may hold effects for: it keeps a plan (settings and tails) until the next PLAY, and a stopped song.load only stores the song,
     so a new song must clear them itself (fx.plan [] = the slots are retired). FXH.on is a superset: from songs played / accepted and from live fx.plan sends.
     FXH.owed = plans sent since the engine was last seen running. With no audio callback the core cannot hand a committed plan back, and its PLAY needs room for 33 of the 64
     (live_host.cpp play()), so a new song never takes `owed` past 31. A `clock` (only an audio callback makes one) FXH_SEEN_MS after the last send empties it. */
  var FXH = { on: {}, owed: 0, at: 0 }, FXH_MAX = 31, FXH_SEEN_MS = 500;
  function fxUsed(A) { return !!(A && A.some && A.some(Boolean)); }
  function fxTracks(S) { var z = []; if (S) for (var t = 0; t <= 32; t++) if (fxUsed(t < 32 ? S.tfx && S.tfx[t] : S.mfx)) z.push(t); return z; }
  function fxHeld(tracks) { for (var i = 0; i < tracks.length; i++) FXH.on[tracks[i]] = true; }
  function fxForget() { FXH.on = {}; FXH.owed = 0; }
  function fxPlanSend(t, A, bpm) { L.pn[t] = (L.pn[t] || 0) + 1; FXH.owed++; FXH.at = nowMs(); if (fxUsed(A)) FXH.on[t] = true; send({ t: 'fx.plan', tr: t, slots: A || [], bpm: bpm }); }
  // New song with nothing playing: one plan per track that may hold effects or has them in the new song. The master first; a track left out for room stays on record.
  function fxNewSong() {
    var S = host.S(); if (!S || playSent || down()) return;
    var bpm = +S.bpm > 0 ? +S.bpm : 120;
    for (var i = 0; i <= 32 && FXH.owed < FXH_MAX; i++) {
      var t = i ? i - 1 : 32, A = t < 32 ? S.tfx && S.tfx[t] : S.mfx, has = fxUsed(A);
      if (!has && !FXH.on[t]) continue;
      fxPlanSend(t, has ? A : [], bpm);
      if (!has) delete FXH.on[t];
    }
  }
  // setSong: a new song. Variations and chop data belonged to the old one: every pad is sent again (a pad that is gone is removed).
  NC.newSong = function (api) {
    wire(api); liveReset(); lastRun = null; if (!NC.on) return;
    try { fxNewSong(); } catch (e) { log('native core client: effects of the old song not cleared', e); }
    var had = Array.from(P.sent.keys()); padReset(true);
    if (P.api && P.api.cache) for (var k = 0; k < had.length; k++) { var c = P.api.cache(had[k]); if (!c || !c.data) P.q.push({ k: 'rm', pad: had[k], raw: true, gen: P.gen }); }
    NC.padsAll(P.api); pump();
  };
  // Resolves true when every queued pad is in the core and committed (the `pads` event came), false after `ms`. PLAY waits on this up to 1.5 s.
  NC.whenPads = function (ms) {
    if (idle()) return Promise.resolve(true);
    return new Promise(function (res) { var w = { res: res, t: setTimeout(function () { var j = P.waiters.indexOf(w); if (j >= 0) P.waiters.splice(j, 1); res(false); }, ms == null ? COMMIT_WAIT_MS : ms) }; P.waiters.push(w); });
  };
  NC.padStats = function () { return { sent: P.sent.size, queued: P.q.length, bytes: P.bytes, vars: P.vars.size, committed: P.committed, idle: idle() }; };

  /* ---- PC4: live edits (N2-PAGE-CLIENT 4.4 step 1; CORE-BRIDGE 7: mix.set, fx.plan, fx.set, master.config, pdc.set, chain.edit).
     While a native PLAY runs, saveSong() -> NC.edit() sends ONE small message per thing that changed, so a fader moves the sound at once. The whole song still goes 250 ms after the last edit
     (the song text must carry every change: the Seq reads S.mix, the shell classifies a chains change itself), so a small message is a shortcut and never the only copy.
     `L.sent` is the signature of what the core holds: the song as last ACCEPTED (its snapshot is taken in publish(), the moment the text is made) plus what the small messages have said since.
     A STALE `L.sent` IS A SILENT FADER (a change equal to the stale value is never sent), so it is dropped (null: no small message until the next accepted song) on engine up / down, on a new song
     (NC.newSong, and a different S object), on detach, and replaced by every accepted publish. Never patched up from anywhere else. ---- */
  var LIVE_MS = 16;           // one diff task per 16 ms: a drag's last value wins (N2-PAGE-CLIENT 4.4)
  var MUTE_RAMP_S = 0.012;    // the page's mute glide (applyMix: setTargetAtTime 12 ms), as frames for mix.set's ramp
  var MIX_KEYS = ['vol', 'trim', 'pan', 'mute', 'solo'];   // the order of a track's signature row; the shell's MIX_KEYS also has 'out' (the master's); 'send' is refused: it rides in the song text
  var CHAIN_ROUTED = { trackIn: 1, chainOut: 1, scin: 1, scout: 1 };   // chain_edit answers E_ARG for these modules (their params move the bus plan): they go with the song
  // PC8: a Send / Receive module's `lab` rewrites the graph's cables: the live runner's Params diff drops it (it would recompile on the audio thread; MIRROR-684-NOTES 4), so it is STRUCTURAL: no chain.edit, the song (a swap) carries it.
  // (A module's text, `{op:'text'}`, never was a chain.edit op: it is made by the editor's TW.mod, whose saveSong publishes the song.)
  function CHAIN_STRUCT(ty, name) { return (ty === 'send' || ty === 'recv') && name === 'lab'; }
  var CHAIN_NAMES = { track: 1, src: 1, pre: 1 };                       // the same, by parameter name (the page re-routes tracks and taps for these)
  var L = { sent: null, pdc: null, t: 0, ops: new Map(), poke: false, gen: 0, refused: {}, retry: {}, pn: {}, moveRev: 0 };   // PC6: gen / refused / retry belong to fx.values (see fxvSend); pn: the plan number per track (a reply for an older plan is ignored)
  function liveReset() { L.sent = null; L.pdc = null; L.ops.clear(); L.poke = false; clearTimeout(L.t); L.t = 0; L.gen++; L.refused = {}; L.retry = {}; rsPend = {}; rsOrder = []; }
  function liveSoon() { if (L.t || !playSent || !L.sent) return; L.t = setTimeout(liveFlush, LIVE_MS); }
  function fin(x) { return typeof x === 'number' && isFinite(x); }
  function lvl(x) { x = +x; return isFinite(x) ? Math.max(0, Math.min(255, x)) : null; }

  // PC6: fx.values (PP: thunder_live_fx_values). `hello.caps.fxValues` is the shell's switch (the PP / PICKUP notes define no name for it: this is the one the page looks for).
  function fxvOn() { return !!(NC.on && NC.caps && NC.caps.fxValues); }
  var FXV_MS = 2000;          // how long a reply to fx.values is waited for; none = the shell does not take it
  function sameVals(a, b) { if (a === b) return true; if (!a || !b || a.length !== b.length) return false; for (var i = 0; i < a.length; i++) if (a[i] !== b[i]) return false; return true; }
  /** One slot's whole value list to the core, as an ask: the reply {ok:true}, or {ok:false, error} when the core refuses (an EQ's phase / lin_quality, a linear-phase EQ, n not the planned count: PP "rides in the song").
   *  A refusal is silent: the slot is marked and its knobs go with the whole song (which carries every change anyway) until the baseline changes (next accepted song, a new plan for the track).
   *  {ok:false, busy:true} (or error 'busy': the core's ring of 16 was full) is not a refusal: the same list is sent again at the next tick. A timeout or a rejected ask counts as a refusal. */
  function fxvSend(t, k, kind, v) {
    var key = t + ':' + k; if (L.refused[key]) return;
    var m = { t: 'fx.values', tr: t, slot: k, kind: kind, v: v }, g = L.gen, pn = L.pn[t];
    if (!tc || typeof tc.ask !== 'function') { send(m); return; }
    var p; try { p = tc.ask(m, FXV_MS); } catch (e) { L.refused[key] = 1; return; }
    Promise.resolve(p).then(function (r) {
      if (g !== L.gen || pn !== L.pn[t] || !r || r.ok !== false) return;
      if (r.busy || r.error === 'busy') { L.retry[key] = 1; liveSoon(); return; }
      L.refused[key] = 1; delete L.retry[key];
    }, function () { if (g === L.gen && pn === L.pn[t]) L.refused[key] = 1; });
  }

  // One track's (or the master's) effect list: `raw` is what fx.plan would carry (plus the tempo the tempo-locked effects are mapped for), `str` the structure (which slots, which effect, on / off),
  // `p` the 12 mapped values of each ordinary slot. A pump or modular slot has no fx.set (live.h): its parameters ride in the song, its on / type / position in fx.plan.
  function fxEntry(A, bpm, prev) {
    var raw = bpm + '|' + JSON.stringify(A || null);
    if (prev && prev.raw === raw) return prev;
    var e = { raw: raw, str: '', p: [], v: [], kd: [], pump: false }, sr = NC.sr, wantV = fxvOn();
    if (A && A.length) for (var k = 0; k < A.length; k++) {
      var f = A[k], info = f && host.fxSlot ? host.fxSlot(f, sr, bpm) : null;
      if (!f) { e.str += '-,'; e.p.push(null); e.v.push(null); e.kd.push(''); continue; }
      if (!info) { e.str += k + ':?' + f.type + ',';  e.p.push(null); e.v.push(null); e.kd.push(''); continue; }   // an effect the page does not know either: only its type is a structure
      e.str += k + ':' + f.type + ':' + (f.on ? 1 : 0) + ':' + info.kind + ',';
      if (info.kind === 'pump') e.pump = true;
      var p = null; if (info.kind === 'fx' && info.p && info.p.length === 12) { p = info.p.slice(); for (var q = 0; q < 12; q++) if (!fin(p[q])) { p = null; break; } }   // a value the shell would refuse: the song carries it
      e.p.push(p);
      // PC6: a pump or modular slot's whole value list (fx.values); only with caps.fxValues. A list the core would refuse (a non-finite value, none at all) is left to the song.
      var v = null;
      if (wantV && (info.kind === 'pump' || info.kind === 'mod') && info.v && info.v.length) {
        v = []; for (var j = 0; j < info.v.length; j++) { var x = +info.v[j]; if (!isFinite(x)) { v = null; break; } v.push(info.kind === 'pump' ? Math.fround(x) : x); }   // pump values are float32 on the control side (PP), a modular value is a double
      }
      e.v.push(v); e.kd.push(info.kind);
    }
    return e;
  }
  // The signature of the live-editable state. `prev` (a snapshot) lets an unchanged effect list keep its entry: the maps run only for a list that changed.
  function liveSnap(prev) {
    var S = host.S(); if (!S) return null;
    var bpm = +S.bpm > 0 ? +S.bpm : 120, z = { ref: S, tid: String(S.tid || ''), mix: [], master: lvl(S.master), mout: S.mout == null ? 255 : lvl(S.mout), fx: [], mst: '', safety: S.limiter !== false, mods: {} };
    var mx = S.mix || [];
    for (var i = 0; i < mx.length && i < 32; i++) { var m = mx[i] || {}; z.mix.push([lvl(m.vol), lvl(m.trim), lvl(m.pan), m.mute ? 1 : 0, m.solo ? 1 : 0]); }
    for (var t = 0; t <= 32; t++) z.fx.push(host.fxSlot ? fxEntry(t < 32 ? S.tfx && S.tfx[t] : S.mfx, bpm, prev && prev.fx && prev.fx[t]) : null);
    z.mst = S.mst ? JSON.stringify(S.mst) : '';
    try { z.mods = host.chainMods ? host.chainMods() || {} : {}; } catch (e) { z.mods = {}; }
    return z;
  }
  // The shell accepted this song (ok verdict): it is what the core holds. Edits made since the snapshot go out at once.
  function liveAccepted(v) {
    if (v.live || !v.snap || v.snap.ref !== host.S() || v.rev <= L.moveRev) return;   // once per song: a later `fit` event for the same song must not put an older baseline back
    v.live = true; L.sent = v.snap; L.ops.clear(); L.refused = {}; L.retry = {};   // PC6: a new song is a new plan: the core may take what it refused (an EQ made minimum-phase)
    if (playSent && NC.on && hasMods(v.snap)) L.poke = true;   // live.h pdc_set: "the page calls it after a song_publish that changes the chains patch" (sent whenever a song with chains is accepted mid-play)
    liveSoon();
  }
  function hasMods(z) { for (var k in z.mods) return true; return false; }

  function liveFlush() {
    L.t = 0;
    if (!playSent || down() || !L.sent || !NC.on) { L.ops.clear(); return; }
    var S = host.S();
    if (!S || S !== L.sent.ref) { L.sent = null; L.ops.clear(); return; }   // another song: nothing to compare with (the next accepted song brings the baseline)
    var cur, o = L.sent, sr = NC.sr || 48000;
    try { cur = liveSnap(o); } catch (e) { log('native core client: live diff failed', e); return; }
    if (!cur) return;
    // TRACKS MOVED (build 884): no per-track messages, the core still has the old numbers. The song goes now; the engine moves the sequencer, voices, mixer and effects as it takes it.
    // (An engine without caps.trackMove does not move them: it keeps getting the per-track messages, as before.)
    if (cur.tid !== o.tid && NC.caps && NC.caps.trackMove) {
      // (a song already on its way that has this move, sent by an earlier edit's publish, stays good: its accept is the new baseline)
      var has = verdict && verdict.pending && verdict.snap && verdict.snap.ref === S && verdict.snap.tid === cur.tid ? verdict.rev : 0;
      L.sent = null; L.ops.clear(); L.moveRev = has ? has - 1 : revN; clearTimeout(publishT); publishT = 0; publish(); return;
    }
    // A song that is out and not yet answered will become the baseline: it must also hear what is sent now, or a value changed back to its old one in that gap would never be sent.
    var n = verdict && verdict.pending && verdict.snap && verdict.snap.ref === S && verdict.snap !== o ? verdict.snap : null;
    // the mixer: one mix.set per track and key (the page's 12 ms law; the mute glide as frames)
    for (var i = 0; i < cur.mix.length && i < o.mix.length; i++) for (var j = 0; j < 5; j++) {
      var a = cur.mix[i][j], b = o.mix[i][j];
      if (a === b || a === null) continue;
      send({ t: 'mix.set', tr: i, k: MIX_KEYS[j], v: a, ramp: j >= 3 ? Math.round(sr * MUTE_RAMP_S) : -1 });
      o.mix[i][j] = a; if (n && n.mix[i]) n.mix[i][j] = a;
    }
    if (cur.master !== null && cur.master !== o.master) { send({ t: 'mix.set', tr: 32, k: 'vol', v: cur.master, ramp: -1 }); o.master = cur.master; if (n) n.master = cur.master; }
    if (cur.mout !== null && cur.mout !== o.mout) { send({ t: 'mix.set', tr: 32, k: 'out', v: cur.mout, ramp: -1 }); o.mout = cur.mout; if (n) n.mout = cur.mout; }
    // the effects: a changed structure is a new plan (the whole track's slots), a moved parameter one fx.set per slot
    for (var t = 0; t <= 32; t++) {
      var c = cur.fx[t], w = o.fx[t]; if (!c || !w || c === w) continue;
      var A = t < 32 ? S.tfx && S.tfx[t] : S.mfx, bpm = +S.bpm > 0 ? +S.bpm : 120;
      if (c.str !== w.str) { fxPlanSend(t, A, bpm); if (c.pump || w.pump) L.poke = true; for (var rk in L.refused) if (rk.indexOf(t + ':') === 0) delete L.refused[rk]; }
      else for (var k = 0; k < c.p.length; k++) {   // (a slot whose values could not be sent, now or before, is left to the song)
        var np = c.p[k], op = w.p[k]; if (!np || !op) continue;
        for (var q = 0; q < 12; q++) if (np[q] !== op[q]) { send({ t: 'fx.set', tr: t, slot: k, p: np }); break; }
      }
      if (c.str === w.str) for (var k2 = 0; k2 < c.v.length; k2++) {   // PC6: a pump / modular slot's knobs, the whole list of that slot
        var nv = c.v[k2], ov = w.v[k2]; if (!nv || !ov || c.kd[k2] !== w.kd[k2] || sameVals(nv, ov)) continue;
        fxvSend(t, k2, c.kd[k2], nv);
      }
      o.fx[t] = c; if (n) n.fx[t] = c;
    }
    // PC6: lists the core answered 'busy' for are sent again (the current list of that slot, from the baseline just brought up to date)
    for (var rk2 in L.retry) { delete L.retry[rk2]; var ix = rk2.indexOf(':'), rt = +rk2.slice(0, ix), rs = +rk2.slice(ix + 1), re = o.fx[rt]; if (re && re.v[rs]) fxvSend(rt, rs, re.kd[rs], re.v[rs]); }
    // the master chain (mastering and the safety limiter)
    if (cur.mst !== o.mst || cur.safety !== o.safety) {
      if (cur.mst) send({ t: 'master.config', mst: S.mst, safety: cur.safety });
      o.mst = cur.mst; o.safety = cur.safety; if (n) { n.mst = cur.mst; n.safety = cur.safety; }
    }
    // latency compensation: the mode (an aset value, not in the song), and live.h's "recompute after a pump slot's plan / a chains publish"
    var pm = null; try { pm = host.pdc ? host.pdc() : null; } catch (e) { /* ignore */ }
    if ((pm === 0 || pm === 1 || pm === 2) && L.pdc !== null && (pm !== L.pdc || L.poke)) { send({ t: 'pdc.set', mode: pm }); L.pdc = pm; }
    L.poke = false;
    // chains parameters (see chainParam): one chain.edit with every parameter that moved
    if (L.ops.size) { var ops = []; L.ops.forEach(function (v) { ops.push(v); }); L.ops.clear(); send({ t: 'chain.edit', ops: ops }); }
  }

  /** thunderChains.param (branch 13): a slider on a chains module. The page's own copy of the patch is already changed (and it does not saveSong, the editor's autosave comes about a second later):
   *  the whole song is made stale so it carries the value, and while a PLAY runs a plain number on a module the shell knows goes ahead as chain.edit. */
  NC.chainParam = function (id, name, value) {
    if (!NC.on) return;
    sentVer = -1; schedPublish();   // the song text must carry it (the shell finds the same value there: harmless); the page's param() does not bump songVer
    id = String(id); name = String(name);
    var ty = L.sent && L.sent.mods ? L.sent.mods[id] : undefined;
    if (!playSent || !L.sent || ty === undefined || CHAIN_ROUTED[ty] || CHAIN_NAMES[name] || CHAIN_STRUCT(ty, name) || !fin(value) || id.length > 47 || name.length > 31) return;   // chain_edit is all or nothing: nothing it could refuse goes in
    L.ops.set(id + '\u0000' + name, { op: 'param', id: id, name: name, value: value });
    liveSoon();
  };

  /* ---- M5 (first half): the effect meters (docs/port/METERS-DESIGN.md 4.4, 4.5, 5a; CORE-BRIDGE 7.1). Only when hello's caps say `meters2`; otherwise nothing is asked and nothing here runs.
     The page's FX bar / FX screen ask through a node-like view per track (fxNode): its port takes the page's own {lvl:bool} / {tel:bool} messages, so the page's one-node-at-a-time code is unchanged.
     `wanted` is the page's wish; what goes out is the wish only while a native PLAY runs and the page's meterHold() is false (else everything off). ONE meters.want, whole state, 100 ms after the last change. ---- */
  var METER_MS = 100;         // METERS-DESIGN 4.5: meters.want goes 100 ms after the last change
  var METER_RATE = 30;        // the 70-float METERS rate (Hz; the core maximum), as the shells ask at each PLAY (live_jni.cpp, desktop LiveHost::play); every meters.want {rate} re-states it (Android LiveBridge.kt MetersWant -> thunder_live_meters_want, MetersSet -> spec.rate_hz; desktop bridge_session.cpp:192-196), so a panel never drops it back
  var MTR = { wanted: { rate: METER_RATE, fx: [], dyn: [] }, views: {}, t: 0, sig: null, sent: null, force: false };
  function meters2() { return !!(NC.on && NC.caps && NC.caps.meters2); }
  function mtrAny() { return meters2() || notesCap(); }   // N3: meters.want also carries notes:true (only with caps.notes)
  function mtrHold() { try { return !!(host && host.meterHold && host.meterHold()); } catch (e) { return false; } }
  /** What goes out now: the wish, or everything off (METERS OFF while playing, nothing playing natively). */
  function mtrState() {
    var w = MTR.wanted, on = meters2() && playSent && !mtrHold();
    var m = { t: 'meters.want', rate: w.rate, fx: on ? w.fx.slice() : [], dyn: on ? w.dyn.slice() : [], chains: on ? chainsWish() : [], master: on && mstWish() };
    if (notesCap()) m.notes = playSent && notesWish();   // N3: a shell without caps.notes never gets the key (whole state: false switches the records off)
    return m;
  }
  /* M5 (second half): the tracks whose …chains in / out level the page shows right now (host.chWant(): the chains screen open and visible), as the shell's `chains:[tracks]` (0..31, each once, ascending); none otherwise. The page is asked at each look (100 ms timer and the 500 ms tick). */
  function chainsWish() {
    var l; try { l = host && typeof host.chWant === 'function' ? host.chWant() : null; } catch (e) { l = null; }
    var o = [], seen = {}; if (l && typeof l.length === 'number') for (var i = 0; i < l.length; i++) { var t = l[i]; if (typeof t === 'number' && t >= 0 && t <= 31 && t === Math.floor(t) && !seen[t]) { seen[t] = 1; o.push(t); } }
    return o.sort(function (a, b) { return a - b; });
  }
  /* M5 (master meters): true while the page shows the master panel (host.mstWant()); a missing hook or a throw means no. Only while a native PLAY runs and METERS is on, as the rest of the state. */
  function mstWish() { try { return !!(host && typeof host.mstWant === 'function' && host.mstWant()); } catch (e) { return false; } }
  function mtrSig(m) { return m.rate + '|' + m.fx.join() + '|' + m.dyn.join() + '|c' + m.chains.join() + '|' + (m.master ? 1 : 0) + (m.notes ? '|n' : ''); }
  /** Something may have changed: when the state that would go out differs from the last one scheduled, (re)start the 100 ms timer. */
  /* NC (PADFLASH-DESIGN 4, docs/port/CLICK-NOTES.md): the metronome click is rendered by the engine (hello.caps.metro). The page's wish is host.metro() = {on: metOn(), lvl: CLICK LEVEL / 100}; ONE `metro` message, the whole state, goes at once
     (a setting does not change often) when it differs from the last one sent: before `play` (so the first beat is not missed), when METRONOME / CLICK LEVEL / REC change (host.metro is asked at every watch tick and by NC.metroSync()), and again after the engine is rebuilt.
     A shell without caps.metro is never sent it (the click stays silent on a native run, as before); the page's own WebAudio click never runs on a native run (no AudioContext). */
  var MET = { sent: null };
  function metroCap() { return !!(NC.on && NC.caps && NC.caps.metro === true); }
  function metNote(force) {
    if (!metroCap() || !tc || down()) return;
    var w; try { w = host && typeof host.metro === 'function' ? host.metro() : null; } catch (e) { w = null; }
    if (!w) return;
    var lvl = +w.lvl; if (!isFinite(lvl)) return; lvl = Math.max(0, Math.min(1, lvl));
    var sg = (w.on ? 1 : 0) + '|' + lvl; if (!force && MET.sent === sg) return;
    if (MET.sent === null && !w.on && !force) { MET.sent = sg; return; }   // never asked and not wanted: the core's own default (off) stands
    MET.sent = sg; send({ t: 'metro', on: !!w.on, lvl: lvl, every: 4 });
  }
  /* LOW LATENCY (live) (hello caps.lowLat; native live.h thunder_live_low_latency): the page's wish host.lowLat() goes as ONE `lowlat.set {on}` when it differs from the last one sent: before `play`
     (the engine takes it at the play), at every watch tick (a change in Settings is also sent at once by NC.lowLatSync()), and again after the engine is rebuilt (the shell's default is on).
     A shell without caps.lowLat is never sent it. */
  var LL = { sent: null };
  function lowLatCap() { return !!(NC.on && NC.caps && NC.caps.lowLat === true); }
  function llNote(force) {
    if (!lowLatCap() || !tc || down()) return;
    var w; try { w = host && typeof host.lowLat === 'function' ? host.lowLat() : null; } catch (e) { w = null; }
    if (w === null || w === undefined) return;
    var v = w ? 1 : 0; if (!force && LL.sent === v) return;
    LL.sent = v; send({ t: 'lowlat.set', on: v });
  }
  /* FADE OUT WHEN IDLE (hello caps.idleFade; native live.h thunder_live_idle_fade): the page's wish host.idleFade() (seconds: 0 Off, 30, 60, 300; 0 too while the page is recording or monitoring) goes as ONE
     `idlefade.set {s}` when it differs from the last one sent (at every watch tick, at once from Settings by NC.idleFadeSync(), and again after the engine is rebuilt). The same message sent again is
     the engine's "the user did something" ping: NC.idleTouch(), from the page's key / pointer / touch / MIDI listeners, at most once a second (the engine also sees its own notes, plays and MIDI).
     With the song stopped and no input for s seconds the engine fades its output out over 2 s and puts its effects to sleep; any input brings it back at once. A shell without caps.idleFade is never sent it. */
  var IFD = { sent: null, t: 0 };
  function idleFadeCap() { return !!(NC.on && NC.caps && NC.caps.idleFade === true); }
  function ifNote(touch) {
    if (!idleFadeCap() || !tc || down()) return;
    var w; try { w = host && typeof host.idleFade === 'function' ? host.idleFade() : null; } catch (e) { w = null; }
    if (w === null || w === undefined) return;
    var v = Math.max(0, Math.round(+w) || 0), now = Date.now();
    if (IFD.sent === v && !(touch && now - IFD.t >= 1000)) return;
    IFD.sent = v; IFD.t = now; send({ t: 'idlefade.set', s: v });
  }
  /* MIDI CLOCK FOLLOW (hello caps.clockFollow; native live.h section 10, docs/port/CLOCK-FOLLOW-NOTES.md "`clock.follow {on}`" on `native`): `clock.follow {on:true}` is sent while ALL hold: the shell says caps.clockFollow, the page's
     MIDI clock in setting is on (host.clkIn()), native is the wanted engine (wanted()), nothing else forces the old engine (host.blocked()), and the song's latest settled fit is ok (it would play natively). It does NOT wait for a play:
     the external Start must reach the core itself (the shell stops sending clock bytes to the page while follow is on), so the core starts the play as the clock's slave. `{on:false}` as soon as any of them stops holding (the setting off, a
     fit with a fall-back reason, another song without a verdict yet, the engine down, Sequencer switched to web). A shell without caps.clockFollow is never sent it (and the page keeps handing a PLAY with MIDI clock in on to the old engine).
     Looked at from settleV (a new fit), mtrNote / watch(), the Settings hooks (NC.clockFollowSync) and a 500 ms timer (the Sequencer setting has no hook).
     A play or stop that the CORE starts (the clock's Start / Continue / Stop) reaches the page as `state` {playing | stopped} events: see onCoreState (the page's transport follows through host.begin / host.stopped, as adopt does).
     TODO (CLOCK-FOLLOW-NOTES "Not built" / "What the page side will need" item 2): `clock.plan` (the play options of playCtx() and the block's {row, beat} list) is NOT sent: no shell carries it yet. Until then a clock Start
     plays the last PLAY's options and a Continue with a position plays from that row of the core's own table. Tempo display: the core has no `clock.state` event yet (status only), so the page's tempo display is not changed here. */
  var CK = { sent: false, fit: null, t: 0, adoptT: 0, ownT: 0, pendAdopt: false };
  var CK_MS = 500, CK_OWN_MS = 600;
  function clockFollowCap() { return !!(NC.on && NC.caps && NC.caps.clockFollow === true); }
  function ckWish() {
    if (!clockFollowCap() || !tc || down() || NC.padProblem) return false;
    try {
      if (!(host && typeof host.clkIn === 'function' && host.clkIn())) return false;
      if (!wanted()) return false;
      if (host.blocked && host.blocked()) return false;
      return !!(CK.fit && CK.fit.sref === host.S() && CK.fit.ok);
    } catch (e) { return false; }
  }
  function ckNote() {
    try { lfNote(); } catch (e) { /* ignore */ }   // build 805: Ableton Link follow is looked at from the same places
    if (!tc || !NC.on) return;
    var w = ckWish(); if (w === CK.sent) return;
    if (!w && !clockFollowCap()) { CK.sent = false; return; }
    CK.sent = w; if (!w) CK.pendAdopt = false; send({ t: 'clock.follow', on: w });   // (off to an engine that is down is best effort: the shell sets it off again at the next hello)
  }
  function ckTimer(on) { clearInterval(CK.t); CK.t = 0; if (on) CK.t = setInterval(ckNote, CK_MS); }
  /* A play / stop the core made on its own (the clock's Start / Continue / Stop; only while follow is on). `state playing` with no PLAY of ours waiting: the page takes the run over at the row of the next `pos`
     (NC.adopt, as for a shell that resumed by itself); `state stopped` (arg 0: a stop; arg 1 is the song running out, handled below) while our PLAY runs: the page's transport stops. Events within CK_OWN_MS of
     our own `play` / `stop` message are ours (the shell's answer to what we just sent) and are ignored. */
  function onCoreState(m) {
    if (!(CK.sent || LF.sent) || !m || nowMs() - CK.ownT < CK_OWN_MS) return;   // (build 805: also while Link follow is on: a peer's start / stop)
    if (m.state === 'playing' && !playSent && !active) { CK.pendAdopt = true; return; }
    if (m.state === 'stopped' && !m.arg && playSent) { var was = true; playTok++; playSent = false; active = false; watch(false); clearTimeout(leadT); leadT = 0; CK.pendAdopt = false; if (was) { try { host.stopped(); } catch (e) { /* ignore */ } } }
  }
  function onCorePos(m) {
    if (!CK.pendAdopt || !m || playSent || active) return;
    var r = +m.row; if (!isFinite(r) || r < 0) return;
    CK.pendAdopt = false; NC.adopt({ row: r, reason: 'clock' });
  }
  /* ABLETON LINK ON THE NATIVE ENGINE (build 805; hello caps.linkFollow; native #778, docs/port/LINK-FOLLOW-NOTES.md on n1/link-engine): the shell's session is read by the engine's own audio callback, so the engine plays on Link's bars, takes
     a peer's tempo and start / stop and nudges its own drift. `link.follow {on:true}` is sent while ALL hold: the shell says caps.linkFollow, the page's Link switch is on (host.linkOn()), native is the wanted engine (wanted()), nothing else
     forces the old engine (host.blocked(); the Link reason itself is lifted by NC.linkFollowOk), the song's latest settled fit is ok (CK.fit, the same one MIDI clock follow looks at), no pad problem. Like clock follow it does NOT wait for a
     play (a peer's Start must reach the core by itself), and `{on:false}` goes as soon as one fails. Looked at from settleV, sendPlay (so it goes BEFORE `play`), the hello, mtrNote / the 500 ms timer and the Link switch (NC.linkFollowSync).
     While it is on (NC.linkFollowOn) the page stands its own Link start / drift / stop work down (index.html lkNat / lkFollows). A restart (PLAY while a native run plays) must not reach the core as a `stop` (the core would tell the peers
     to stop): start() sets LF.keep around host.begin and the hush, and stop() / hush() send nothing while it is set. A play or stop a PEER made reaches the page as `state` events: onCoreState / onCorePos (as for a MIDI Start). */
  /* build 809 (Fable review 14 Dec, F3): LF.page: the PAGE's own engine has the PLAY (can() said no, or the play was handed back). link.follow goes off before that engine starts and stays off until its run has ended:
     with start / stop sync the page's own Link start would otherwise reach the core as a PEER's start (the core is idle, the session starts playing) and the native engine would play the song as well. pageOn: the
     page was seen playing since; pageT: when the hold began (a PLAY that never started lets go after PAGE_HOLD_MS). */
  var LF = { sent: false, keep: false, page: false, pageOn: false, pageT: 0 }, PAGE_HOLD_MS = 3000;
  function lfPage() { LF.page = true; LF.pageOn = false; LF.pageT = nowMs(); try { lfNote(); } catch (e) { /* ignore */ } }
  function linkFollowCap() { return !!(NC.on && NC.caps && NC.caps.linkFollow === true); }
  function lfWish() {
    if (!linkFollowCap() || !tc || down() || NC.padProblem) return false;
    try {
      if (LF.page) {   // build 809: while the page's own engine plays (and until it is seen to have stopped)
        var pp = !!(host && typeof host.pagePlaying === 'function' && host.pagePlaying());
        if (pp) LF.pageOn = true; else if (LF.pageOn || nowMs() - LF.pageT > PAGE_HOLD_MS) { LF.page = false; LF.pageOn = false; }
        if (LF.page) return false;
      }
      if (!(host && typeof host.linkOn === 'function' && host.linkOn())) return false;
      if (!wanted()) return false;
      if (host.blocked && host.blocked()) return false;
      return !!(CK.fit && CK.fit.sref === host.S() && CK.fit.ok);
    } catch (e) { return false; }
  }
  function lfNote() {
    if (!tc || !NC.on) return;
    var w = lfWish(); if (w === LF.sent) return;
    if (!w && !linkFollowCap()) { LF.sent = false; return; }
    LF.sent = w; if (!w && !CK.sent) CK.pendAdopt = false; send({ t: 'link.follow', on: w });   // (off to an engine that is down is best effort: the shell keeps the value and gives it again at the next hello)
  }
  /* HAND-PLAYED NOTES (build 801; hello caps.noteOn; native live.h "HAND-PLAYED NOTES", docs/port/NOTE-ON-BRIDGE.md on `native`): a pad or key the player holds by hand sounds through the CORE (the track's strip, effects, chains, meters, master)
     instead of the page's own AudioContext. NC.noteOn(o) sends `note.on {track, pad, note, vel, pan, col, flags}` and returns a handle (or null: the page plays it as before); NC.noteOff(handle) sends `note.off {track, cols}` for a held key.
     Only while ALL hold: the shell says caps.noteOn (and has not refused a note.on this attach), the engine is up and not lost, native is the wanted engine (wanted()), nothing forces the old engine (host.blocked()), no pad problem,
     the song's latest settled verdict (for the song now open, a verdict that survives a stop: the core holds the song loaded) is ok (a song that fell back plays on the page, so its keys do too), and the pad itself is in the core
     (P.sent: the page's render was put; a pad the core does not hold would be silent there). A held key takes one of 8 columns (`col`) of its track so its note.off releases only it; none free = the page plays that key.
     Not sent here, so the caller keeps them on the page: previews with no track (the dry preview), MIDI-only instruments, live engines (bass / voice / x engines), sliced or SYNC instruments (the core's note.on has no chop / offset),
     an instrument with a start OFFSET, and a short (not held) synth-slot note (its gate is the page's). The pad flash, the Synth page's meter and MIDI thru stay on the page (D16).
     `err` events (where 'note.on' / 'note.off') are non-fatal: E_BUSY and the like drop that note (never queued, never retried); "not in the live API" (an older shell) stops all further note.on this attach.
     Build 806 (hello caps.noteChop; native live.h thunder_live_note_on_x, NOTE-ON-BRIDGE.md "The shape"): o.x = the note's SHAPE, which the page worked out ({ofsSec, durSec, st?} from its applyChop for a
     SLICES / SYNC key, {ofs} for a start OFFSET, {rel} for a short synth-slot note): sent as the note.on's `ofsSec`, `durSec`, `st`, `ofs`, `rel`. NC.noteChopOk() says the shell takes them; without it a note
     with o.x is null (the page plays it, as in build 801).
     Build 807: o.live (a live-engine pad, the page's isLivePad) goes only where NC.livePadOk(pad, track) (the shell's live.ready report, caps.livePad), instead of the P.sent test. */
  var NO = { cols: {}, errN: 0, refused: false, epoch: 0 };
  function noteOnCap() { return !!(NC.on && NC.caps && NC.caps.noteOn === true && !NO.refused); }
  function noteReady(pad) {
    if (!noteOnCap() || !tc || !host || down() || NC.padProblem) return false;
    try {
      if (!wanted()) return false;
      if (host.blocked && host.blocked()) return false;
      if (!(verdict && verdict.ok && !verdict.pending && !noVerdict(verdict) && verdict.sref === host.S())) return false;
      return pad == null || P.sent.has(pad | 0);
    } catch (e) { return false; }
  }
  NC.noteOnOk = function (pad) { return noteReady(pad); };
  function noteChopCap() { return noteOnCap() && NC.caps.noteChop === true; }   // build 806: caps2 bit 0 (NOTE_CHOP) as its hello boolean
  NC.noteChopOk = function () { return noteChopCap(); };
  function numIn(v, lo, hi, d) { v = +v; return isFinite(v) ? Math.max(lo, Math.min(hi, v)) : d; }
  // A hand-played note's shape as the message's fields; null: something the shell would refuse
  function noteShape(x) {
    var xm = {};
    if (x.ofsSec != null || x.durSec != null) { if (!(+x.ofsSec >= 0 && +x.ofsSec <= 1e6 && +x.durSec > 0 && +x.durSec <= 1e6)) return null; xm.ofsSec = +x.ofsSec; xm.durSec = +x.durSec; }
    else if (x.ofs != null) { if (!(+x.ofs >= 0 && +x.ofs <= 255)) return null; xm.ofs = +x.ofs; }
    if (x.rel != null) { if (!(+x.rel > 0 && +x.rel <= 1e6)) return null; xm.rel = +x.rel; }
    if (x.st) {
      var st = x.st; if (xm.ofsSec == null || (st.mode !== 2 && st.mode !== 3) || !(+st.bpm > 0 && +st.bpm <= 1e4) || !(+st.beats > 0 && +st.beats <= 1e6)) return null;
      xm.st = { mode: st.mode, bpm: +st.bpm, beats: +st.beats, grain: st.grain == null ? 1 : st.grain | 0 };
      if (st.sx === 1) { xm.st.sx = 1; xm.st.gs = +st.gs || 0; xm.st.rp = st.rp | 0; xm.st.x = st.x | 0; xm.st.pt = st.pt | 0; }
      var q = xm.st; if (q.grain < 0 || q.grain > 255 || (q.sx === 1 && (!(q.gs >= 0 && q.gs <= 1e3) || q.rp < 0 || q.rp > 255 || q.x < 0 || q.x > 255 || q.pt < -128 || q.pt > 127))) return null;
    }
    return xm;
  }
  NC.noteOn = function (o) {
    if (!o) return null;
    var track = o.track | 0, pad = o.pad | 0;
    if (!(o.track >= 0 && track <= 31) || !(o.pad >= 0 && pad <= 255)) return null;
    if (o.live) { if (!NC.livePadOk(pad, track)) return null; }   // build 807: a live-engine pad: the shell's live.ready report, not P.sent (the engine, not a put buffer, plays it)
    else if (!noteReady(o.pad)) return null;
    var x = o.x || null, xm = null;
    if (x) {   // build 806: the shape (only to a shell with caps.noteChop; anything the shell would refuse: the page plays the key)
      if (!noteChopCap()) return null;
      xm = noteShape(x); if (!xm) return null;
    }
    var col = -1;
    if (o.hold) {
      var used = NO.cols[track] | 0; for (var k = 0; k < 8; k++) if (!(used & (1 << k))) { col = k; break; }
      if (col < 0) return null;   // all eight held: the page plays this one
      NO.cols[track] = used | (1 << col);
    }
    var pan = o.pan == null || !isFinite(+o.pan) ? -1 : Math.round(numIn(o.pan, 0, 255, 128));
    var m = { t: 'note.on', track: track, pad: pad, note: numIn(o.note, 0, 127, 48), vel: numIn(o.vel, 0, 1, 1), pan: pan, col: col, flags: (o.poly ? 1 : 0) | (o.rev ? 2 : 0) };
    if (xm) for (var xk in xm) m[xk] = xm[xk];
    send(m);
    return { track: track, col: col, epoch: NO.epoch };
  };
  NC.noteFull = function (track) { return (NO.cols[track] | 0) === 255; };   // (the playback report: all eight held keys of the track are taken)
  NC.noteOff = function (h) {
    if (!h || h.epoch !== NO.epoch) return;   // a handle from before a reset: its voices went with the engine
    if (h.col >= 0) NO.cols[h.track] = (NO.cols[h.track] | 0) & ~(1 << h.col);
    if (!tc || !NC.on || h.col < 0 || down()) return;
    send({ t: 'note.off', track: h.track, cols: 1 << h.col });
  };
  /* DRY NOTES (N2, build 909; hello caps.noteDry; native live.h "DRY NOTES", docs/port/NOTE-ON-BRIDGE.md "Dry notes: track -1" on `native`): a pad played by hand with NO track (the Synth page's Play, pads and keys; the previews
     that name no track) sounds through the engine: note.on with track -1, its own voices and safety limiter, no strip, effects, chains or song master. It needs no song, no PLAY and no verdict (a song that fell back plays on the page,
     its dry notes here); only the engine up and heard from lately, native the wanted engine, and the pad's CURRENT render in the core. NC.dryNote(o, api) returns a handle, or null: the page plays it as before.
     AFTER AN EDIT the render is still on its way (put, buf.use, then 40 ms for the commit): the note waits for it, the pad goes to the front of the queue and its commit goes at once, so the note never plays the old sound. Not there after
     DRY_WAIT_MS: o.fail() (the page plays it).
     o: {pad, note, vel, pan, rev, nolim, from, glide, release, hold, x (as noteOn's), at (host frame, NC.frameIn; or a function that gives it as the note is sent), dur (the render's length in seconds), like (a handle whose voice
     this note takes over), fail, ended (called once when it can no longer sound: cut, its voice taken, its buffer or release over; not after fail)}.
     Handle: off(ms) lets it go over its release (after ms); cut() ends it in 4 ms, booked notes of its voice too; tie(note, glide) moves the sounding note (false: it is not there any more).
     Voices: 32, named by the page. The one free longest, else the oldest that no key holds. */
  var DR = { v: [], n: 0, refused: false, pk: 0, pkT: 0, notes: 0, noPad: 0, at: -1e9, sent: 0, waited: 0, failed: 0 }, DW = [], DRY_WAIT_MS = 600;
  function dryCap() { return !!(NC.on && NC.caps && NC.caps.noteDry === true && !DR.refused); }
  NC.dryOk = function () {
    try { return dryCap() && !!tc && !!host && !down() && wanted() && lastClock > 0 && nowMs() - lastClock <= BEAT_PLAY_MS; } catch (e) { return false; }
  };
  /** The engine's frame `ms` from now (for a note's `at`); null before the first clock. From the last clock event's ARRIVAL: the engine renders ahead of what is heard, and this is where it has rendered to. */
  NC.frameIn = function (ms) { return PH.have ? Math.round(PH.f0 + (nowMs() - PH.offT + ms) * PH.sr / 1000) : null; };
  /** N5 (hello caps.dryFont): SoundFont pads play their font on the dry path. With a pad: only where the engine is known to have the pad's preset (a preview stays on the page otherwise). */
  NC.dryFontOk = function (pad) {
    if (!(dryCap() && NC.caps.dryFont === true && NC.dryOk())) return false; if (pad == null) return true;
    if (!P.kitVs || (FT.refused && FT.refused[pad]) || !FT.api || !FT.api.sfWanted) return false;
    var v = null; try { v = JSON.parse(P.kitVs[pad]); } catch (e) { return false; } if (!v || v.engine !== 'sf') return false; if (!v.sfFont || v.sfFont === 'gm-fluidr3') return true;
    var q = v.sf || {}, nm = v.sfFont + '|' + Math.round(numIn(q.bank, 0, 16383, 0)) + '|' + Math.round(numIn(q.prog, 0, 127, 0)); return !!FT.m[nm] && FT.m[nm].st === 2;
  };
  NC.dryLevel = function () { return DR.pk > 0 && nowMs() - DR.pkT < 150 ? DR.pk : 0; };
  NC.dryStats = function () { return { at: DR.at, sent: DR.sent, waited: DR.waited, failed: DR.failed, waiting: DW.length, notes: DR.notes, noPad: DR.noPad, pk: DR.pk }; };
  function onDryLvl(m) { DR.pk = +m.pk || 0; DR.pkT = nowMs(); DR.notes = m.notes | 0; DR.noPad = m.noPad | 0; }
  function dryHave(pad) { var e = P.sent.get(pad), c = P.api && P.api.cache ? P.api.cache(pad) : null; return e && c && c.data && e.data === c.data && e.data2 === (c.data2 || null) && e.sr === c.sr ? e : null; }
  function dryCommit() { clearTimeout(P.commitT); P.commitT = 0; commit(); }
  function dryVoice(h) {   // which voice plays it
    var l = h.o.like; if (l && l.state === 1 && DR.v[l.voice] === l) return l.voice;
    var t = nowMs(), best = -1, bt = Infinity;
    for (var k = 0; k < 32; k++) { var v = DR.v[k], q = !v ? -1 : v.until < t ? v.until - 1e12 : v.held ? v.t0 + 1e12 : v.t0; if (q < bt) { bt = q; best = k; } }
    return best;
  }
  function drySend(h) {
    var o = h.o, m = h.m, t = nowMs();
    if (typeof o.at === 'function') { var a = o.at(); if (isFinite(a)) m.at = Math.max(0, Math.round(a)); }
    h.voice = dryVoice(h); m.voice = h.voice; var was = DR.v[h.voice]; DR.v[h.voice] = h; if (was && was !== h) was.done(); h.state = 1; h.t0 = t;
    if (h.offT != null) { var g = Math.max(0.01, (h.offT - h.asked) / 1000); if (!(m.rel < g)) m.rel = g; h.held = false; }   // let go while it waited: it sounds for as long as it was held
    h.until = t + (o.live || m.flags & 16 ? (m.rel > 0 ? (m.rel + (m.flags & 16 ? 8 : 2.6 * m.release)) * 1000 + 200 : o.live || h.held ? 36e5 : Math.max(h.span(m.note), ((o.len > 0 ? o.len : 2) + 8) * 1000)) : h.span(Math.min(m.note, m.from >= 0 ? m.from : 127))) + (m.at != null && PH.have ? Math.max(0, (m.at - NC.frameIn(0)) / PH.sr * 1000) : 0);
    DR.sent++; DR.at = t; send(m); h.watch();
  }
  /* LIVE ENGINES ON DRY NOTES (N3, build 911; hello caps.dryLive; docs/port/NOTE-ON-BRIDGE.md "Live engines on the dry path" on `native`): with o.live a dry note plays the pad's ENGINE (bass, voice, acid, machine, pump, waves live), not
     its render. The engine is told the pad's voice first: `dry.live {pad, voice, waves?, bpm}`, again whenever that text changed (the same engine takes new values at once, in a note that sounds), answered by the event
     `dry.live {pad, rc, pads}`. A pad's first note waits for that answer (DRY_WAIT_MS, then o.fail: the page plays it); later ones follow their `dry.live` at once: messages run in order. Four pads at a time: a fifth sends the one
     used longest ago away. Refused: o.fail, and null for the same voice for the next 5 s. No cap: NC.dryLiveOk() is false and nothing is sent.
     NC.dryLiveEdit(pad, get): an edit of the pad: when it is live here, its voice (get()) goes at most every 30 ms (250 ms for a big one: a File sound), the last one always. NC.dryLiveArm(pad, get): made ready ahead of the first note. */
  var DL = { pads: {}, q: {}, n: 0, tm: {} }, DL_MAX = 4, DL_BIG = 100000;
  function dlCap() { return dryCap() && NC.caps.dryLive === true; }
  NC.dryLiveOk = function () { return dlCap() && NC.dryOk(); };
  function dlSend(pad, m) { DL.q[pad] = (DL.q[pad] || 0) + 1; send(Object.assign({ t: 'dry.live', pad: pad }, m)); }   // q: answers a pad still waits for (only the last one says what it is now). `t` goes FIRST: a shell reads the type from the front of the text, and a voice holds keys of its own
  function dlDrop(pad) { delete DL.pads[pad]; dlSend(pad, {}); }
  function dlPut(pad, L) {
    var w = L.waves ? JSON.stringify(L.waves) : '', sig = L.bpm + '|' + JSON.stringify(L.voice) + '|' + w, e = DL.pads[pad], ks = Object.keys(DL.pads), k;
    if (e && e.sig === sig) { if (e.ok === false && nowMs() - e.at < 5000) return null; if (e.ok !== false) { e.used = ++DL.n; return e; } }
    if (!(e && e.ok !== false)) {
      ks = ks.filter(function (p) { return +p !== pad && DL.pads[p].ok !== false; });
      if (ks.length >= DL_MAX) { k = ks.reduce(function (a, b) { return DL.pads[a].used <= DL.pads[b].used ? a : b; }); dlDrop(+k); }
    }
    e = DL.pads[pad] = { sig: sig, ok: e && e.ok === true ? true : null, at: nowMs(), used: ++DL.n, wl: !!w };
    var m = { voice: L.voice, bpm: L.bpm }; if (w) m.waves = L.waves;
    dlSend(pad, m); return e;
  }
  function onDryLive(m) {
    var on = {}, i, p = m.pad | 0, e = DL.pads[p]; if (Array.isArray(m.pads)) for (i = 0; i < m.pads.length; i++) on[m.pads[i]] = 1;
    if (DL.q[p] > 0) DL.q[p]--;
    if (m.rc) log('native core client: dry.live, pad ' + p + ': rc ' + m.rc);
    if (e && !DL.q[p]) { if (m.rc === -8) delete DL.pads[p]; else e.ok = !!on[p]; }   // (-8: busy, nothing changed: the next note sends it again)
    for (var k in DL.pads) if (DL.pads[k].ok === true && !on[k] && !DL.q[k]) delete DL.pads[k];   // (the engine let another one go, for its memory)
    for (i = 0; i < DW.length; i++) { var h = DW[i]; if (!h.o.live) continue; e = DL.pads[h.m.pad]; if (e && e.ok === null) continue; DW.splice(i--, 1); if (e && e.ok) { clearTimeout(h.w); drySend(h); } else dryGive(h, 'its engine is not live there'); }
  }
  NC.dryLiveEdit = function (pad, get) {
    pad = pad | 0; var e = DL.pads[pad]; if (!e || e.ok === false || DL.tm[pad] || !NC.dryLiveOk()) return;
    var gap = (e.sig.length > DL_BIG ? 250 : 30) - (nowMs() - e.at), go = function () { DL.tm[pad] = 0; var c = DL.pads[pad]; if (!c || c.ok === false || !NC.dryLiveOk()) return; var L = get(); if (L) dlPut(pad, L); else dlDrop(pad); };   // (no live engine any more: it goes)
    DL.tm[pad] = setTimeout(go, Math.max(0, gap));   // (never inside the edit itself: a preset sets many values in one go)
  };
  NC.dryLiveArm = function (pad, get) { if (!NC.dryLiveOk()) return; var L = get(); if (L) dlPut(pad | 0, L); };
  function dlWaves() { for (var k in DL.pads) if (DL.pads[k].wl && DL.pads[k].ok !== false) return true; return false; }
  NC.dryLiveWaves = function () { return dlCap() && dlWaves(); };
  NC.dryLivePads = function () { return Object.keys(DL.pads).filter(function (k) { return DL.pads[k].ok === true; }).map(Number); };
  function dryPump() {
    for (var i = 0; i < DW.length; i++) {
      var h = DW[i]; if (h.o.live) continue; var e = dryHave(h.m.pad); if (!e) continue;
      if (!e.cm) dryCommit();
      DW.splice(i--, 1); clearTimeout(h.w); drySend(h);
    }
  }
  function dryGive(h, why) {   // the page plays it
    clearTimeout(h.w); h.state = 2; h.held = false; DR.failed++; log('native core client: dry note, pad ' + h.m.pad + ': ' + why + '; the page plays it');
    try { if (h.o.fail) h.o.fail(why); } catch (e) { log('native core client: dry note', e); }
  }
  function dryFail() { var w = DW; DW = []; for (var i = 0; i < w.length; i++) dryGive(w[i], 'the engine lost its pads'); }
  function dryReset() { var v = DR.v; DR.v = []; DL.pads = {}; DL.q = {}; DR.pk = 0; for (var k = 0; k < v.length; k++) if (v[k]) v[k].done(); dryFail(); }
  function DryH(o, m) { this.dry = true; this.o = o; this.m = m; this.state = 0; this.voice = -1; this.held = !!o.hold; this.asked = nowMs(); this.t0 = 0; this.until = 0; this.offT = null; this.w = 0; this.over = false; }
  DryH.prototype.span = function (note) { return (this.o.dur > 0 ? this.o.dur / Math.pow(2, (note - 48) / 12) * 1000 : 60000) + 200; };   // ms its buffer can last, read no slower than at `note`
  DryH.prototype.done = function () { if (this.over) return; this.over = true; clearTimeout(this.w); try { if (this.o.ended) this.o.ended(); } catch (e) { log('native core client: dry note', e); } };
  DryH.prototype.watch = function () { var h = this; clearTimeout(h.w); if (h.over) return; var ms = h.until - nowMs(); if (ms <= 0) return h.done(); h.w = setTimeout(function () { h.watch(); }, Math.max(20, ms)); };
  DryH.prototype.own = function () { return this.state === 1 && DR.v[this.voice] === this && !!tc && NC.on; };   // (off and cut go also while the engine only looks lost: a late clock may bring it back; a rebuilt one has no handles)
  DryH.prototype.mine = function () { return this.state === 1 && DR.v[this.voice] === this && !!tc && NC.on && !down(); };
  DryH.prototype.off = function (ms) {
    var h = this; if (ms > 0) { setTimeout(function () { h.off(); }, ms); return; }
    if (h.state === 0) { if (h.offT == null) h.offT = nowMs(); return; }
    h.held = false; if (!h.own()) return;
    h.until = Math.min(h.until, nowMs() + (h.m.flags & 16 ? 8000 : (h.m.release || 0) * 2600) + 200);   // (16: the font's own release, 8 s at most)
    send({ t: 'note.off', track: -1, voices: Math.pow(2, h.voice) }); h.watch();
  };
  DryH.prototype.cut = function () {
    if (this.state === 0) { var i = DW.indexOf(this); if (i >= 0) DW.splice(i, 1); clearTimeout(this.w); this.state = 2; this.done(); return; }
    this.held = false; if (!this.own()) return this.done();
    this.until = nowMs(); send({ t: 'note.off', track: -1, voices: Math.pow(2, this.voice), cut: true }); this.done();
  };
  DryH.prototype.tie = function (note, glide) {
    if (!(note >= 0 && note <= 127)) return false;
    if (this.state === 0) { this.m.note = note; return true; }
    if (!this.mine()) return false;
    DR.at = nowMs(); this.until = Math.max(this.until, nowMs() + (glide > 0 ? glide * 1000 : 0) + this.span(Math.min(note, this.lo == null ? this.m.note : this.lo))); this.lo = note; if (!this.over) this.watch(); send({ t: 'note.on', track: -1, voice: this.voice, pad: this.m.pad, note: note, glide: numIn(glide, 0, 60, 0), flags: 8 | (this.m.flags & 4) }); return true;
  };
  NC.dryNote = function (o, api) {
    if (!o || !NC.dryOk()) return null;
    wire(api);
    var pad = o.pad | 0, c = P.api && P.api.cache ? P.api.cache(pad) : null;
    if (!(o.pad >= 0 && pad <= 255) || !(o.note >= 0 && o.note <= 127) || (o.live ? !dlCap() : !c || !c.data || !c.data.length)) return null;
    var m = { t: 'note.on', track: -1, voice: 0, pad: pad, note: +o.note, vel: numIn(o.vel, 0, 1, 1), pan: o.pan == null || !isFinite(+o.pan) ? -1 : Math.round(numIn(o.pan, 0, 255, 128)), flags: (o.live && o.poly ? 1 : 0) | (o.rev ? 2 : 0) | (o.nolim ? 4 : 0) | (o.font && NC.caps.dryFont === true ? 16 : 0), release: numIn(o.release, 0, 600, 0) };
    if (o.glide > 0 && o.from >= 0 && o.from <= 127) { m.from = +o.from; m.glide = numIn(o.glide, 0, 60, 0); }
    if (o.at != null && typeof o.at !== 'function') { if (!isFinite(o.at)) return null; m.at = Math.max(0, Math.round(o.at)); }
    if (o.x) { var x = noteShape(o.x); if (!x) return null; for (var k in x) m[k] = x[k]; }
    if (o.live) {   // N3
      var le = dlPut(pad, o.live), lh = new DryH(o, m); if (!le) return null;
      if (le.ok === true) { drySend(lh); return lh; }
      DR.waited++; DW.push(lh);
      lh.w = setTimeout(function () { var i = DW.indexOf(lh); if (i >= 0) { DW.splice(i, 1); dryGive(lh, 'its engine was not ready in ' + DRY_WAIT_MS + ' ms'); } }, DRY_WAIT_MS);
      return lh;
    }
    if (DL.pads[pad] && DL.pads[pad].ok !== false) dlDrop(pad);   // N3: this pad's render from now on: its engine goes first
    if (m.flags & 16) { var kv = P.api.kitVoice ? P.api.kitVoice(pad) : null; if (!P.kitVs || (kv && P.kitVs[pad] !== kv)) NC.kit(P.api); }   // N5: the font plays by the kit's numbers: an edit goes before the note
    var h = new DryH(o, m), e = dryHave(pad);
    if (e && (e.cm || !P.running)) { if (!e.cm) dryCommit(); drySend(h); return h; }   // (a commit while another pad's transfer is open would drop that transfer: then it waits for it)
    if (!e) {
      if (NC.padProblem) return null;
      NC.pad(pad, P.api);   // (queued already, or now)
      for (var q = P.q.length - 1; q > 0; q--) if (P.q[q].k === 'pad' && P.q[q].pad === pad) { P.q.unshift(P.q.splice(q, 1)[0]); break; }
      if (P.running || P.q.length) { /* it is coming */ } else if (!dryHave(pad)) return null;
    }
    DR.waited++; DW.push(h);
    h.w = setTimeout(function () { var i = DW.indexOf(h); if (i >= 0) { DW.splice(i, 1); dryGive(h, 'its sound did not reach the engine in ' + DRY_WAIT_MS + ' ms'); } }, DRY_WAIT_MS);
    if (!P.running) pump();
    return h;
  };
  /* THE BUFFER PLAYER (N4, build 913; hello caps.player; docs/port/NOTE-ON-BRIDGE.md "The buffer player" on `native`): a plain sound with no pad (preset and sample browsers, the sample editor and a recorded take, the test tone) plays in the
     engine, on the dry notes' bus. NC.clipPlay(o) returns a handle, or null: the page plays it itself, as before.
     o: {L, R?, sr, id? (what the sound is known by; L), from?, to?, pos? (frames), rate?, gain?, nolim?, loop?, voice ('pre' 'smb' 'rcd' 'tone': one voice each, a new play takes it over; anything else: one of twelve), group (clipDrop), ended, fail}.
     The engine has its own copy: opened once (`player.open`), filled in the order it is needed, from the play position on, two messages on their way at most; only what a sounding handle's range asks for is sent, and nothing more once it stops. The play is
     sent right after the first chunk: the engine starts as soon as a tenth of a second is there. A second play of the same sound sends nothing but the play.
     o.fail: the engine refused it or did not start it in CLIP_WAIT_MS: the page plays it. o.ended: it is over (its end, a stop, another play on its voice, a rebuilt engine). h.pos(): the clip frame HEARD now, on the engine's clock. h.stop(fade s). */
  var CB = 16384, CLIP_N = 8, CLIP_MAX = 268435456, CLIP_WAIT_MS = 1000, CLIP_IDLE_MS = 30000, CLIP_VOICE = { pre: 0, smb: 1, rcd: 2, tone: 3 };
  var CP = { clips: [], v: [], tag: 0, key: 0, fly: 0, flyT: 0, idleT: 0, retryT: 0, opened: 0, sent: 0, bytes: 0, failed: 0 };
  function clipCap() { return dryCap() && NC.caps.player === true && !!tc && typeof tc.bin === 'function'; }
  NC.clipOk = function () { return clipCap() && NC.dryOk(); };
  /** Preparing a long sound can block the page for a second; the engine's `clock` events then wait in the queue and it looks gone. A promise that ends at the next clock (half a second at most), or null: nothing to wait for. */
  NC.clipSoon = function () {
    if (!clipCap() || !host || !engineUp || !wanted() || NC.clipOk()) return null; var t = nowMs();
    return new Promise(function (res) { (function look() { if (NC.clipOk() || nowMs() - t > 500) res(); else setTimeout(look, 15); })(); });
  };
  NC.clipStats = function () { return { open: CP.clips.filter(Boolean).length, opened: CP.opened, chunks: CP.sent, bytes: CP.bytes, fly: CP.fly, playing: CP.v.filter(Boolean).length, failed: CP.failed }; };
  function clipClose(i) { var c = CP.clips[i]; if (!c) return; CP.clips[i] = null; for (var k = 0; k < CP.v.length; k++) if (CP.v[k] && CP.v[k].c === c) CP.v[k].done(); if (clipCap()) send({ t: 'player.close', clip: i }); }
  function clipBusy(c) { return CP.v.some(function (h) { return h && h.c === c; }); }
  function clipGet(o) {
    var id = o.id || o.L, i, c, R = o.R || null; for (i = 0; i < CLIP_N; i++) { c = CP.clips[i]; if (c && c.id === id && c.sr === o.sr && c.frames === o.L.length) { c.at = nowMs(); return c; } }
    var n = o.L.length, ch = R ? 2 : 1, bytes = n * 4 * ch; if (bytes > CLIP_MAX) return null;
    if (R && R.length !== n) { var x = new Float32Array(n); x.set(R.subarray(0, n)); R = x; }
    for (;;) {   // room: a free name and the engine's budget; what was used longest ago goes first, a sounding one last
      var free = -1, sum = bytes, old = -1, q = Infinity; for (i = CLIP_N - 1; i >= 0; i--) { c = CP.clips[i]; if (!c) { free = i; continue; } sum += c.bytes; var w = c.at + (clipBusy(c) ? 1e12 : 0); if (w < q) { q = w; old = i; } }
      if (free >= 0 && sum <= CLIP_MAX) break; clipClose(old);
    }
    c = { i: free, key: ++CP.key, id: id, L: o.L, R: R, sr: o.sr, frames: n, ch: ch, bytes: bytes, have: new Uint8Array(Math.ceil(n / CB)), n: 0, busy: 0, at: nowMs(), group: o.group || '' };   // have: 0 not sent, 1 on its way, 2 there
    CP.clips[free] = c; CP.opened++; send({ t: 'player.open', clip: free, key: c.key, ch: ch, frames: n, sr: o.sr }); return c;
  }
  // The next blocks a sounding handle needs: from where it is to the end of its range, then from the range's start. The newest handle first.
  function clipNext() {
    var L = CP.v.filter(Boolean).sort(function (a, b) { return b.tag - a.tag; });
    for (var k = 0; k < L.length; k++) {
      var h = L[k], c = h.c, b0 = Math.floor(h.from / CB), b1 = Math.ceil(h.to / CB), at = Math.max(b0, Math.min(b1 - 1, Math.floor(h.ask() / CB)));
      for (var j = 0; j < b1 - b0; j++) { var b = b0 + (at - b0 + j) % (b1 - b0); if (c.have[b]) continue; var e = b + 1, max = c.n < 2 ? 2 : 8; while (e < b1 && e - b < max && !c.have[e]) e++; return { c: c, b: b, e: e }; }
    }
    return null;
  }
  function clipFeed() {
    if (CP.fly >= 2 && nowMs() - CP.flyT > 3000) { CP.fly = 0; for (var q = 0; q < CLIP_N; q++) if (CP.clips[q]) for (var u = 0; u < CP.clips[q].have.length; u++) if (CP.clips[q].have[u] === 1) CP.clips[q].have[u] = 0; }   // a chunk was never answered (the shell's queue was full): again
    while (CP.fly < 2 && NC.clipOk()) {
      var x = clipNext(); if (!x) return; var c = x.c, o = x.b * CB, n = Math.min(x.e * CB, c.frames) - o, f = new Float32Array(n * c.ch);
      f.set(c.L.subarray(o, o + n)); if (c.ch > 1) f.set(c.R.subarray(o, o + n), n);
      for (var b = x.b; b < x.e; b++) c.have[b] = 1; c.n++; CP.fly++; CP.flyT = nowMs(); CP.sent++; CP.bytes += f.byteLength;
      try { tc.bin({ t: 'player.data', clip: c.i, key: c.key, o: o, n: n }, f.buffer); } catch (e) { CP.fly--; log('native core client: player.data', e); clipBad(c, 'it could not be sent'); }
    }
  }
  function clipBad(c, why) { var L = CP.v.filter(function (h) { return h && h.c === c; }); for (var i = 0; i < L.length; i++) L[i].give(why); if (CP.clips[c.i] === c) clipClose(c.i); }
  function onClip(m) {   // the answer to an open (no `o`) or to a chunk
    if (!m) return; var c = CP.clips[m.clip | 0], data = m.o != null; if (data) CP.fly = Math.max(0, CP.fly - 1);
    if (c && c.key === m.key) {
      if (data) for (var b = Math.floor(m.o / CB), e = Math.ceil((m.o + m.n) / CB); b < e && b < c.have.length; b++) c.have[b] = m.rc ? 0 : 2;
      if (m.rc === -8 && data && !(++c.busy > 100)) { clearTimeout(CP.retryT); CP.retryT = setTimeout(clipFeed, 20); return; }
      if (m.rc) clipBad(c, (data ? 'player.data' : 'player.open') + ': rc ' + m.rc);
    }
    clipFeed();
  }
  function onClipPos(m) {
    var h = m ? CP.v[m.voice | 0] : null; if (!h || h.tag !== m.tag) return;
    if (m.st === -1) return h.give('player.play: rc ' + m.rc);
    if (m.st === 0) return h.done();
    h.st = m.st; h.p0 = +m.pos; h.f0 = +m.f; h.inc = +m.inc; h.seenT = nowMs(); if (m.st === 1 && !h.begun) { h.begun = true; clearTimeout(h.w); } if (h.begun) h.watch();
  }
  function ClipH(o, c, v) { this.clip = true; this.o = o; this.c = c; this.voice = v; this.tag = ++CP.tag; this.from = 0; this.to = 0; this.p = 0; this.st = 2; this.p0 = 0; this.f0 = null; this.inc = 0; this.seenT = 0; this.begun = false; this.over = false; this.w = 0; }
  // The host frame heard now: the playhead's map (hostT) the other way round, without the song master's latency: the dry bus is behind it
  function heardF() { return PH.have ? PH.f0 + (nowMs() - PH.w0 - PH.off) / 1000 * PH.sr - PH.lat : null; }
  ClipH.prototype.at = function (f) {
    if (this.f0 == null) return this.p; if (this.st !== 1) return this.p0; var d = f == null ? (nowMs() - this.seenT) / 1000 * NC.sr : f - this.f0, p = this.p0 + this.inc * Math.max(d, -NC.sr);
    if (p < this.p && !this.o.loop) p = this.p; if (p >= this.to) p = this.o.loop ? this.from + (p - this.from) % (this.to - this.from) : this.to; return Math.max(this.from, p);
  };
  ClipH.prototype.pos = function () { return this.at(heardF()); };
  ClipH.prototype.ask = function () { return Math.min(this.to - 1, this.f0 == null ? this.p : this.st !== 1 ? this.p0 : this.at(NC.frameIn(0))); };   // where the engine reads
  ClipH.prototype.out = function () { clearTimeout(this.w); if (CP.v[this.voice] === this) CP.v[this.voice] = null; this.c.at = nowMs(); this.over = true; clipIdle(); };
  ClipH.prototype.done = function () { if (this.over) return; this.out(); try { if (this.o.ended) this.o.ended(); } catch (e) { log('native core client: buffer player', e); } };
  ClipH.prototype.give = function (why) {   // the page plays it
    if (this.over) return; this.out(); CP.failed++; var s = 'buffer player: ' + why + '; the page plays it'; log('native core client: ' + s); try { if (host && host.pbLog) host.pbLog(s); } catch (e) { /* ignore */ }
    try { if (this.o.fail) this.o.fail(why); else if (this.o.ended) this.o.ended(); } catch (e) { log('native core client: buffer player', e); }
  };
  ClipH.prototype.watch = function () { var h = this; clearTimeout(h.w); if (h.over) return; if (h.st !== 1) { h.w = setTimeout(function () { clipFeed(); h.watch(); }, 1000); return; } h.w = setTimeout(function () { h.done(); }, h.o.loop ? 10000 : (h.to - h.p0) / Math.max(1e-9, h.inc) / NC.sr * 1000 + 3000); };   // its end was never said (the engine speaks ten times a second)
  ClipH.prototype.stop = function (fade) { if (this.over) return; if (NC.on && tc) send({ t: 'player.stop', voices: Math.pow(2, this.voice), fade: numIn(fade, 0, 10, 0.005) }); this.done(); };
  function clipVoice(name) { var v = CLIP_VOICE[name]; if (v != null) return v; var best = 4; for (var k = 4; k < 16; k++) { if (!CP.v[k]) return k; if (CP.v[k].tag < CP.v[best].tag) best = k; } return best; }
  NC.clipPlay = function (o) {
    if (!o || !o.L || !(o.L.length > 0) || !(o.sr >= 1000 && o.sr <= 768000) || !NC.clipOk()) return null;
    var n = o.L.length, from = Math.round(numIn(o.from, 0, n - 1, 0)), to = Math.round(numIn(o.to, 0, n, n)); if (to <= from) return null;
    var v = clipVoice(o.voice), was = CP.v[v], c = clipGet(o); if (!c) return null; if (was && !was.over) was.done();
    var h = new ClipH({ loop: o.loop }, c, v); h.from = from; h.to = to; h.p = Math.round(numIn(o.pos, from, to - 1, from)); CP.v[v] = h; clipFeed();   // (the first chunk before the play)
    if (h.over) return null;   // (nothing could be sent: the caller plays it)
    h.o = o; send({ t: 'player.play', voice: v, clip: c.i, tag: h.tag, from: from, to: to, pos: h.p, rate: numIn(o.rate, 0.001, 256, 1), gain: numIn(o.gain, 0, 4, 1), flags: (o.loop ? 1 : 0) | (o.nolim ? 2 : 0) }); DR.at = nowMs();
    h.w = setTimeout(function () { if (h.over || h.begun) return; if (NC.on && tc) send({ t: 'player.stop', voices: Math.pow(2, v), fade: 0 }); h.give('it did not start in ' + CLIP_WAIT_MS + ' ms'); }, CLIP_WAIT_MS);
    return h;
  };
  // The sounds of a window that closes: the engine frees them. group '': every one
  NC.clipDrop = function (group) { for (var i = 0; i < CLIP_N; i++) if (CP.clips[i] && (!group || CP.clips[i].group === group)) clipClose(i); };
  function clipIdle() {   // half a minute after a clip's last sound its memory goes back
    if (CP.idleT) return; CP.idleT = setTimeout(function () { CP.idleT = 0; var t = nowMs(), more = false; for (var i = 0; i < CLIP_N; i++) { var c = CP.clips[i]; if (!c) continue; if (!clipBusy(c) && t - c.at >= CLIP_IDLE_MS - 50) clipClose(i); else more = true; } if (more) clipIdle(); }, CLIP_IDLE_MS);
  }
  function clipReset() { var v = CP.v; CP.v = []; CP.clips = []; CP.fly = 0; clearTimeout(CP.retryT); clearTimeout(CP.idleT); CP.idleT = 0; for (var k = 0; k < v.length; k++) if (v[k]) v[k].done(); clearTimeout(CP.idleT); CP.idleT = 0; }   // a rebuilt engine has none of them; what sounded is over
  function noteReset() { NO.cols = {}; NO.epoch++; lpReset(); dryReset(); clipReset(); ftReset(); }   // an engine down / rebuilt, a detach: nothing is held any more (nor any live pad ready)
  /* LIVE-ENGINE PADS BY HAND (build 807; hello caps.livePad, native caps2 bit 1 THUNDER_LIVE_CAP2_LIVE_PAD, live.h thunder_live_live_ready): a live-engine pad (bass, voice, x engines: the page's isLivePad) sounds in the
     core only on the tracks its node is on in the pool the engine HOLDS (the song's pad masks), so the shell REPORTS them: the `live.ready` event {gen, pads:[[pad, mask], ...]} (mask: bit t = track t, 0..31),
     sent by itself whenever the report changes and once more on `live.ready {}` (sent after hello and engine up). NC.livePadOk(pad, track) says whether a note.on for that pad on that track plays its engine
     now; NC.liveTracks(pad) the ready tracks (an array, maybe empty). A pad the report does not list (not hosted live: the budget refused it, an engine the shell does not host, a track outside the song's
     masks) stays on the page, as before. Old reports never carry over: engine down / up, a new hello and a detach clear it. */
  var LP = { masks: {}, gen: -1, asked: false };
  function lpReset() { LP.masks = {}; LP.gen = -1; LP.asked = false; }
  function livePadCap() { return noteOnCap() && NC.caps.livePad === true; }
  function lpAsk() { if (!tc || !livePadCap() || down()) return; LP.asked = true; send({ t: 'live.ready' }); }
  function onLiveReady(m) {
    if (!m || !Array.isArray(m.pads)) return;
    var nm = {};
    for (var i = 0; i < m.pads.length; i++) { var e = m.pads[i]; if (!Array.isArray(e) || !(e[0] >= 0 && e[0] <= 255)) continue; var k = e[1] >>> 0; if (k) nm[e[0] | 0] = k; }
    LP.masks = nm; LP.gen = +m.gen || 0;
  }
  NC.livePadOk = function (pad, track) {
    if (!livePadCap() || !(pad >= 0 && pad <= 255) || !(track >= 0 && track <= 31) || !noteReady(null)) return false;
    var k = LP.masks[pad | 0]; return !!(k && ((k >>> (track | 0)) & 1));
  };
  NC.liveTracks = function (pad) { var out = [], k = livePadCap() ? LP.masks[pad | 0] >>> 0 : 0; for (var t = 0; t < 32 && k; t++) if ((k >>> t) & 1) out.push(t); return out; };
  function onNoteErr(m) {
    if (NO.errN++ < 10) log('native core client: ' + m.where + ': ' + (m.msg || ''));
    if (m.where === 'note.on' && /track must be 0/.test(String(m.msg || ''))) DR.refused = true;   // N2: an older shell's answer to track -1 (it has no caps.noteDry either, so it is never sent one)
    if (m.where === 'note.on' && /not in the live API|unknown message|unsupported/i.test(String(m.msg || ''))) NO.refused = true;
  }
  /* SCOPE / SPECTRUM (build 802; hello caps.scope; native live.h section 11, docs/port/SCOPE-TAP.md on `native`): a native run makes no page master, so the page's scope and spectrum screens read nothing. The core ships the master's mono samples
     (`scope` events: base64 float32, the newest `n` samples, oldest first, `hz` windows a second); the page makes the FFT. NC.scopeAn(kind, fftSize, tau) returns an AnalyserNode-like object the existing drawing code calls unchanged
     (fftSize, frequencyBinCount, smoothingTimeConstant, minDecibels / maxDecibels, getFloat / getByte TimeDomain / Frequency Data), or null (no cap, engine down, the page plays it on its own analyser).
     Each call is a LEASE for that kind of screen (SC_LEASE_MS): while any lease is live `scope.want {on:true, hz, frames}` is on with the largest fftSize asked (128 .. 8192); when the last lapses (the screen is hidden, STOP, METERS off) `{on:false}`
     goes: the tap and the FFT cost nothing while no view asks. The wish is re-sent after hello and engine up. The FFT runs only when a window newer than the last one is read, and smoothing advances once per window (Web Audio's rule). */
  var SC_LEASE_MS = 700, SC_HZ = 24;
  var SC = { leases: {}, objs: {}, sent: null, win: null, wid: 0, t: 0, refused: false, errN: 0 };
  function scopeCap() { return !!(NC.on && NC.caps && NC.caps.scope === true && !SC.refused); }
  function scopeNeed() {
    var n = nowMs(), fr = 0, any = false, k;
    for (k in SC.leases) { if (n - SC.leases[k].at <= SC_LEASE_MS) { any = true; if (SC.leases[k].fft > fr) fr = SC.leases[k].fft; } else delete SC.leases[k]; }
    return { on: any, frames: fr };
  }
  function scopeSync() {
    if (!tc || down() || !scopeCap()) return;
    var w = scopeNeed(), sg = w.on ? 'on:' + w.frames : 'off';
    if (SC.sent === sg || (SC.sent === null && !w.on)) return;   // nothing was ever asked and nothing is wanted: the shell's own state stands
    SC.sent = sg;
    if (w.on) send({ t: 'scope.want', on: true, hz: SC_HZ, frames: w.frames }); else { send({ t: 'scope.want', on: false }); SC.win = null; }
  }
  function scopeTick() { SC.t = 0; scopeSync(); if (scopeNeed().on) SC.t = setTimeout(scopeTick, 300); }
  function scopeDown() { SC.sent = null; SC.win = null; clearTimeout(SC.t); SC.t = 0; tscopeDown(); }   // the engine went down: nothing is held there
  function scopeUp() { SC.sent = null; SC.win = null; scopeSync(); if (scopeNeed().on && !SC.t) SC.t = setTimeout(scopeTick, 300); tscopeUp(); }   // rebuilt / hello: the wish goes again
  function scopeReset() { scopeDown(); SC.leases = {}; SC.refused = false; SC.errN = 0; tscopeReset(); }
  function onScopeErr(m) {
    if (SC.errN++ < 10) log('native core client: ' + m.where + ': ' + (m.msg || ''));
    var refuse = /not in the live API|unknown message|unsupported/i.test(String(m.msg || '')), k;
    if (m.tr != null && TS.t[m.tr]) { TS.t[m.tr].sent = null; return; }   // build 805: that track's watch only (sent again at the next tick)
    if (refuse) { var mOn = !!(SC.sent && SC.sent !== 'off'), tOn = false; for (k in TS.t) if (TS.t[k].sent && TS.t[k].sent !== 'off') tOn = true; if (mOn || !tOn) SC.refused = true; if (tOn && !mOn) TS.refused = true; }   // (an err without `tr` is the master's when the master is watched, else the tracks')
    SC.sent = null; for (k in TS.t) TS.t[k].sent = null;
  }
  function scopeDecode(m, h) {   // a `scope` event's window into the holder (SC for the master, a track's own)
    var n = m.n | 0; if (n < 1 || n > 8192 || typeof m.b !== 'string') return;
    try {
      var bin = atob(m.b), u = new Uint8Array(bin.length), i;
      if (u.length !== n * 4) return;
      for (i = 0; i < u.length; i++) u[i] = bin.charCodeAt(i);
      h.win = { id: ++h.wid, f: +m.f || 0, sr: +m.sr > 0 ? +m.sr : (NC.sr || 48000), data: new Float32Array(u.buffer, 0, n) };
    } catch (e) { /* a bad window is dropped */ }
  }
  function onScope(m) {
    if (!m) return;
    if (m.tr != null) { var q = TS.t[m.tr]; if (q && typeof m.tr === 'number' && q.sent && q.sent !== 'off') scopeDecode(m, q.h); return; }   // build 805: a track's window (the master's event has no `tr`)
    if (SC.sent === null || SC.sent === 'off') return;
    scopeDecode(m, SC);
  }
  function scopeFft(re, im, n) {   // in place radix-2
    var i, j = 0, k, len, t;
    for (i = 1; i < n; i++) { k = n >> 1; for (; j & k; k >>= 1) j ^= k; j ^= k; if (i < j) { t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (len = 2; len <= n; len <<= 1) {
      var ang = -2 * Math.PI / len, wr = Math.cos(ang), wi = Math.sin(ang), h = len >> 1;
      for (i = 0; i < n; i += len) {
        var cr = 1, ci = 0;
        for (k = 0; k < h; k++) {
          var a = i + k, b = a + h, xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
          re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
          t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
        }
      }
    }
  }
  function scopeBlock(o) {   // the last fftSize samples of the newest window (left-padded with zeros), as the AnalyserNode's time-domain block
    var n = o.fftSize, w = (o._h || SC).win, d = o._blk;
    if (!d || d.length !== n) d = o._blk = new Float32Array(n);
    d.fill(0);
    if (w) { var wn = w.data.length, take = Math.min(n, wn); d.set(w.data.subarray(wn - take), n - take); }
    return d;
  }
  function scopeSpectrum(o) {   // smoothed linear magnitudes, advanced once per new window
    var n = o.fftSize, N = n >> 1;
    if (!o._sm || o._sm.length !== N) { o._sm = new Float32Array(N); o._wid = -1; }
    var h = o._h || SC;   // the master's holder is SC; a track's is its own (build 805)
    if (!h.win || o._wid === h.win.id) return o._sm;
    o._wid = h.win.id;
    var blk = scopeBlock(o), re = o._re, im = o._im, bw = o._bw, i;
    if (!re || re.length !== n) { re = o._re = new Float64Array(n); im = o._im = new Float64Array(n); }
    if (!bw || bw.length !== n) { bw = o._bw = new Float64Array(n); for (i = 0; i < n; i++) { var x = i / n; bw[i] = 0.42 - 0.5 * Math.cos(2 * Math.PI * x) + 0.08 * Math.cos(4 * Math.PI * x); } }   // Blackman, alpha 0.16
    for (i = 0; i < n; i++) { re[i] = blk[i] * bw[i]; im[i] = 0; }
    scopeFft(re, im, n);
    var tau = o.smoothingTimeConstant; tau = tau >= 0 && tau <= 1 ? tau : 0.8;
    for (i = 0; i < N; i++) o._sm[i] = tau * o._sm[i] + (1 - tau) * (Math.sqrt(re[i] * re[i] + im[i] * im[i]) / n);
    return o._sm;
  }
  function scopeMake(h) {
    var o = { fftSize: 2048, smoothingTimeConstant: 0.8, minDecibels: -100, maxDecibels: -30, native: true };
    Object.defineProperty(o, '_h', { value: h || SC, enumerable: false });
    Object.defineProperty(o, 'frequencyBinCount', { get: function () { return this.fftSize >> 1; }, enumerable: true });
    Object.defineProperty(o, 'sr', { get: function () { var w = this._h.win; return w ? w.sr : (NC.sr || 48000); }, enumerable: true });
    o.getFloatTimeDomainData = function (buf) { var d = scopeBlock(this), n = Math.min(buf.length, d.length), i; for (i = 0; i < n; i++) buf[i] = d[i]; };
    o.getByteTimeDomainData = function (buf) { var d = scopeBlock(this), n = Math.min(buf.length, d.length), i, v; for (i = 0; i < n; i++) { v = Math.round(128 * (1 + d[i])); buf[i] = v < 0 ? 0 : v > 255 ? 255 : v; } };
    o.getFloatFrequencyData = function (buf) { var s = scopeSpectrum(this), n = Math.min(buf.length, s.length), i; for (i = 0; i < n; i++) buf[i] = 20 * Math.log10(s[i]); };
    o.getByteFrequencyData = function (buf) {
      var s = scopeSpectrum(this), n = Math.min(buf.length, s.length), lo = this.minDecibels, hi = this.maxDecibels, i, v;
      for (i = 0; i < n; i++) { v = s[i] > 0 ? Math.round(255 * (20 * Math.log10(s[i]) - lo) / (hi - lo)) : 0; buf[i] = v < 0 ? 0 : v > 255 ? 255 : v; }
    };
    return o;
  }
  /* PER-TRACK SPECTRUM (build 805; hello caps.scopeTracks = how many tracks the engine can tap, 4; native #777, docs/port/SCOPE-TAP.md "Per-track taps" on n1/track-analysers): the FX curve's faint per-track spectrum (`buses[t].an`, fftSize 512, smoothing 0.8)
     comes from `scope.want {on, tr, hz, frames}` and `{t:'scope', tr, ...}` events, through the same machinery as the master (NC.scopeAn(kind, fft, tau, tr): the AnalyserNode-like object, a 700 ms LEASE per track, FFT only on a new window).
     At most caps.scopeTracks tracks are watched at once (a further track gets null: no analyser there); frames 128 .. 4096 (the page asks 512). Ends (`on:false`) are sent before starts so the engine's slots are free. The master's path is unchanged. */
  var TS = { t: {}, timer: 0, refused: false, errN: 0 }, TS_HZ = 20;
  function tscopeCap() { return !!(NC.on && NC.caps && (NC.caps.scopeTracks | 0) > 0 && !TS.refused); }
  function tscopeLive() {   // tracks whose lease is live, as {tr: frames}; expired leases end
    var n = nowMs(), o = {}, k;
    for (k in TS.t) { var q = TS.t[k]; if (q.at && n - q.at <= SC_LEASE_MS) o[k] = q.fft; else q.at = 0; }
    return o;
  }
  function tscopeSync() {
    if (!tc || down() || !tscopeCap()) return;
    var live = tscopeLive(), k, q, sg;
    for (k in TS.t) {   // ends first
      q = TS.t[k]; if (live[k] != null || q.sent === null || q.sent === 'off') continue;
      q.sent = 'off'; q.h.win = null; send({ t: 'scope.want', on: false, tr: +k });
    }
    for (k in live) {
      q = TS.t[k]; sg = 'on:' + live[k]; if (q.sent === sg) continue;
      q.sent = sg; send({ t: 'scope.want', on: true, tr: +k, hz: TS_HZ, frames: live[k] });
    }
  }
  function tscopeTick() { TS.timer = 0; tscopeSync(); if (Object.keys(tscopeLive()).length) TS.timer = setTimeout(tscopeTick, 300); }
  function tscopeDown() { var k; for (k in TS.t) { TS.t[k].sent = null; TS.t[k].h.win = null; } clearTimeout(TS.timer); TS.timer = 0; }
  function tscopeUp() { var k; for (k in TS.t) { TS.t[k].sent = null; TS.t[k].h.win = null; } tscopeSync(); if (Object.keys(tscopeLive()).length && !TS.timer) TS.timer = setTimeout(tscopeTick, 300); }
  function tscopeReset() { tscopeDown(); TS.t = {}; TS.refused = false; TS.errN = 0; }
  function tscopeAn(tr, fft, tau) {
    if (!tscopeCap() || !tc || down() || !(tr >= 0 && tr < 32) || tr !== Math.floor(tr)) return null;
    fft = Math.max(128, Math.min(4096, Math.pow(2, Math.round(Math.log(+fft || 512) / Math.LN2))));
    var q = TS.t[tr], live = tscopeLive();
    if (live[tr] == null && Object.keys(live).length >= (NC.caps.scopeTracks | 0)) return null;   // all the engine's slots watch other tracks: no analyser for this one
    if (!q) q = TS.t[tr] = { at: 0, fft: 512, sent: null, h: { win: null, wid: 0 }, obj: null };
    if (!q.obj) { q.obj = scopeMake(q.h); q.obj.fftSize = 512; }
    var o = q.obj; if (o.fftSize !== fft) { o.fftSize = fft; o._wid = -1; }
    if (o.smoothingTimeConstant !== tau && tau >= 0 && tau <= 1) o.smoothingTimeConstant = tau;
    q.at = nowMs(); q.fft = fft;
    tscopeSync(); if (!TS.timer) TS.timer = setTimeout(tscopeTick, 300);
    return o;
  }
  NC.scopeAn = function (kind, fft, tau, tr) {
    if (tr != null) return tscopeAn(tr, fft, tau);   // build 805: a track's tap (the page's `buses[t].an`)
    if (!scopeCap() || !tc || down()) return null;
    fft = Math.max(128, Math.min(8192, Math.pow(2, Math.round(Math.log(+fft || 2048) / Math.LN2))));
    var o = SC.objs[kind] || (SC.objs[kind] = scopeMake());
    if (o.fftSize !== fft) { o.fftSize = fft; o._wid = -1; }
    if (o.smoothingTimeConstant !== tau && tau >= 0 && tau <= 1) o.smoothingTimeConstant = tau;
    SC.leases[kind] = { at: nowMs(), fft: fft };
    scopeSync(); if (!SC.t) SC.t = setTimeout(scopeTick, 300);
    return o;
  };
  NC.scopeState = function () {
    var tr = {}, k; for (k in TS.t) tr[k] = { sent: TS.t[k].sent, win: TS.t[k].h.win ? TS.t[k].h.win.id : 0 };
    return { sent: SC.sent, leases: Object.keys(SC.leases), win: SC.win ? SC.win.id : 0, tr: tr };
  };
  /* WAVES LIVE EDITS ON THE NATIVE ENGINE (build 803; hello caps.wavesEdit; native #768, docs/port/WAVES-LIVE-NOTES.md "Live edits" on n1/waves-live-edits): while a native PLAY runs, every edit the waves screen sends to the live nodes
     (the page's `{ed}` op, see wvLiveMod) also goes as `waves.edit {ed, doc?}`. `doc` is the patch AFTER the edit, sent for a structural op (text / add / remove / connect / disconnect, or a param naming `lab`); a parameter op goes alone.
     N3 (build 911): also while a waves pad is live on dry notes. No cap, neither of the two, engine down: nothing is sent (the page's own nodes are the only ones). An `err` where:'waves.edit' is that edit only. */
  var WE = { refused: false, errN: 0 };
  function wavesEditCap() { return !!(NC.on && NC.caps && NC.caps.wavesEdit === true && !WE.refused); }
  NC.wavesEdit = function (ed, doc) {
    if (!wavesEditCap() || !tc || down() || !(playSent || NC.dryLiveWaves()) || !ed || typeof ed !== 'object' || typeof ed.op !== 'string') return false;
    var m = { t: 'waves.edit', ed: ed };
    if (doc && typeof doc === 'object') m.doc = doc;
    send(m); return true;
  };
  function onWavesEditErr(m) {
    if (WE.errN++ < 10) log('native core client: ' + m.where + ': ' + (m.msg || ''));
    if (/not in the live API|unknown message|unsupported/i.test(String(m.msg || ''))) WE.refused = true;
  }
  /* CHAINS READ-OUTS FROM THE NATIVE ENGINE (build 803; hello caps.chainsTel; native #769, docs/port/CHAINS-TELEMETRY.md on n1/chains-readouts): while a native PLAY runs and the chains screen is visible (host.chWant() names tracks, METERS on)
     `chains.tel {on:true}` (every track's node, merged by the core as the page merges its engines) is sent once; `{on:false}` when the screen is hidden, STOP, METERS off or the engine goes down. Looked at from mtrNote (the 100 ms / 500 ms ticks and every
     stop / start). `chains.tel` events {mods, shows, jacks, byp} go to host.chTelIn(frame) (the page stamps them and drops a frame older than 500 ms); `load` stays the page's own. */
  var CT = { sent: null, refused: false, errN: 0 };
  function chTelCap() { return !!(NC.on && NC.caps && NC.caps.chainsTel === true && !CT.refused); }
  function chTelNote() {
    if (!chTelCap() || !tc || down()) return;
    var on = playSent && !mtrHold() && chainsWish().length > 0, sg = on ? 'on' : 'off';
    if (CT.sent === sg || (CT.sent === null && !on)) return;   // nothing was ever asked and nothing is wanted: the shell's own state stands
    CT.sent = sg; send(on ? { t: 'chains.tel', on: true } : { t: 'chains.tel', on: false });
  }
  function chTelDown() { CT.sent = null; }   // the engine went down / came back / hello: it holds no watching: the wish goes again at the next look
  function onChTelErr(m) {
    if (CT.errN++ < 10) log('native core client: ' + m.where + ': ' + (m.msg || ''));
    if (/not in the live API|unknown message|unsupported/i.test(String(m.msg || ''))) CT.refused = true;
    CT.sent = null;   // (E_BUSY: sent again at the next tick)
  }
  function onChTel(m) {
    if (!m || CT.sent !== 'on' || !playSent || typeof host.chTelIn !== 'function') return;
    var ar = function (a) { return Array.isArray(a) ? a : []; };
    try { host.chTelIn({ mods: ar(m.mods), shows: ar(m.shows), jacks: ar(m.jacks), byp: ar(m.byp) }); } catch (e) { log('native core client: chTelIn failed', e); }
  }
  function mtrNote(force) {
    ckNote(); metNote(false); llNote(false); ifNote(false); chTelNote();
    if (!mtrAny() || !tc || down()) return;   // (an engine that is down hears nothing: engine {up:true} sends it all again)
    var sg = mtrSig(mtrState());
    if (!force && sg === MTR.sig) return;
    if (force) MTR.force = true;
    MTR.sig = sg; clearTimeout(MTR.t); MTR.t = setTimeout(mtrFlush, METER_MS);
  }
  function mtrFlush() {
    MTR.t = 0; if (!mtrAny() || !tc || down()) return;
    var m = mtrState(), sg = mtrSig(m); MTR.sig = sg;
    var frc = MTR.force; MTR.force = false;
    if (MTR.sent === sg) return;   // the core already has exactly this (a change that went back within the 100 ms)
    if (MTR.sent === null && !frc && !m.fx.length && !m.dyn.length && !m.chains.length && !m.master && !m.notes) return;   // nothing was ever asked and nothing is wanted: the shell's own hello state stands
    MTR.sent = sg; NT.wants++; if (m.notes) NT.wantNotes++; if (m.fx.length || m.dyn.length) NT.wantFx++; send(m);
  }
  function mtrReset() { noteReset(); scopeReset(); chTelDown(); WE.refused = false; WE.errN = 0; CT.refused = false; CT.errN = 0; NO.refused = false; NO.errN = 0; MET.sent = null; LL.sent = null; IFD.sent = null; CK.sent = false; LF.sent = false; LF.keep = false; CK.fit = null; CK.pendAdopt = false; ckTimer(false); clearTimeout(MTR.t); MTR.t = 0; MTR.sig = null; MTR.sent = null; MTR.force = false; }   // detach: nothing pending, nothing remembered
  function want(list, tr, on) {
    var i = list.indexOf(tr);
    if (on) { if (list.length === 1 && i === 0) return false; list.length = 0; list.push(tr); return true; }   // ONE track at a time (ruling 3)
    if (i < 0) return false; list.splice(i, 1); return true;
  }
  /* ---- ML (docs/port/MASTER-LEARN-NATIVE.md on `native`): the pump windows on the native engine. Only with hello.caps.fxHold. The fxNode view's port also takes the page's own {phold} (a hold: auto master LEARN, EQ listen,
     CALM audition, LIMIT reset) -> fx.hold, and {ptel} (a window watches a slot) -> fx.telOn / fx.telOff; the shell's fx.tel reports come back as the worklet's {pump} frames through host.pumpFeed(view, frames)
     (PumpFX._feed), so PumpFX and the windows are unchanged. A watching is kept per view (tel: key -> {back, mask}) and stated again when the engine comes back up. Not tied to PLAY: the effect runs (and LEARN can start)
     while the song is stopped too. ---- */
  function fxHoldCap() { return !!(NC.on && NC.caps && NC.caps.fxHold === true); }
  NC.fxHoldOn = function () { return fxHoldCap() && !down(); };
  function keyParts(key) { var m = /^(\d+):(p[a-z0-9]+)$/.exec(String(key || '')); return m ? { slot: +m[1], type: m[2] } : null; }
  function ringMask(r) { if (!r || typeof r.length !== 'number') return 15; var mk = 0; for (var i = 0; i < r.length; i++) { var k = r[i]; if (k >= 0 && k <= 3 && k === Math.floor(k)) mk |= 1 << k; } return mk; }
  function telSend(v, key, w) { var p = keyParts(key); if (!p || !tc || down()) return; if (w) send({ t: 'fx.telOn', tr: v.tr, slot: p.slot, type: p.type, back: w.back, mask: w.mask }); else send({ t: 'fx.telOff', tr: v.tr, slot: p.slot }); }
  function viewPost(v, m) {
    if (m.phold) { if (!fxHoldCap() || !tc || down()) return; var q = m.phold, p = keyParts(q.key); if (!p) return; var num = function (x) { x = +x; return isFinite(x) ? x : 0; };
      send({ t: 'fx.hold', tr: v.tr, slot: p.slot, type: p.type, kind: q.kind | 0, a: num(q.a), b: num(q.b), c: num(q.c), d: num(q.d) }); return true; }
    if (m.ptel) { if (!fxHoldCap()) return; var r = m.ptel, tel = v.tel || (v.tel = {});
      if (r.on) { var w = { back: Math.max(0, Math.min(32768, r.back | 0)), mask: ringMask(r.rings) }; tel[r.key] = w; telSend(v, r.key, w); } else if (tel[r.key]) { delete tel[r.key]; telSend(v, r.key, null); }
      return true; }
  }
  function telResend() { if (!fxHoldCap()) return; for (var tr in MTR.views) { var v = MTR.views[tr]; if (v && v.tel) for (var key in v.tel) telSend(v, key, v.tel[key]); } }
  var B64 = (function () { var a = new Int16Array(128).fill(-1), c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; for (var i = 0; i < 64; i++) a[c.charCodeAt(i)] = i; return a; })();
  /** base64 of little-endian float32 (the shell's t64 / d64) -> Float32Array; null when it is not that. */
  function f32Of(s) {
    if (typeof s !== 'string') return null; var n = s.length; if (n % 4) return null; var pad = n && s[n - 1] === '=' ? (s[n - 2] === '=' ? 2 : 1) : 0, len = n / 4 * 3 - pad; if (len % 4) return null;
    var u = new Uint8Array(len), o = 0;
    for (var i = 0; i < n; i += 4) { var x = 0; for (var j = 0; j < 4; j++) { var ch = s.charCodeAt(i + j), v = ch === 61 ? 0 : ch < 128 ? B64[ch] : -1; if (v < 0) return null; x = x << 6 | v; }
      if (o < len) u[o++] = x >> 16 & 255; if (o < len) u[o++] = x >> 8 & 255; if (o < len) u[o++] = x & 255; }
    var f = new Float32Array(len / 4), dv = new DataView(u.buffer); for (var k = 0; k < f.length; k++) f[k] = dv.getFloat32(k * 4, true);
    return f;
  }
  /* fx.tel {tr, slot, pt, seq, sr, lat, lost, t64, rings:[{k, pos, d64}]}: one report of a watched slot -> the worklet's {pump} frame {slot, key, type, sr, lat, t, rings:[{k, pos, d}]} for the view's subscribers (key = slot + ':' + the page's
     slot type now: a slot that holds another effect now matches no subscriber). */
  function onFxTel(m) {
    if (!fxHoldCap() || !m || !(m.tr >= 0 && m.tr <= 32) || m.tr !== Math.floor(m.tr) || !(m.slot >= 0 && m.slot <= 7)) return;
    var v = MTR.views[m.tr]; if (!v || !v.tel) return;
    var S = host.S && host.S(), A = S ? (m.tr === 32 ? S.mfx : S.tfx && S.tfx[m.tr]) : null, f = A && A[m.slot]; if (!f || typeof f.type !== 'string') return;
    var key = m.slot + ':' + f.type; if (!v.tel[key]) return;
    var t = f32Of(m.t64); if (!t) return;
    var rings = []; if (m.rings && typeof m.rings.length === 'number') for (var i = 0; i < m.rings.length; i++) { var r = m.rings[i], d = r && f32Of(r.d64); if (d) rings.push({ k: r.k | 0, pos: r.pos >>> 0, d: d }); }
    if (typeof host.pumpFeed === 'function') try { host.pumpFeed(v, [{ slot: m.slot, key: key, type: m.pt | 0, sr: +m.sr || NC.sr, lat: m.lat | 0, t: t, rings: rings }]); } catch (e) { log('native core client: pumpFeed failed', e); }
  }
  /* build 770 (plan 3(d)): fx.state {tr, slot, pt, key, text}: what pump MASTER learned, read by the core while stopped. Into the slot as the worklet's {pst}: host.pumpState(tr, [[slot, slot:type, key, text]]) (PumpFX._pstAt
     saves it with the song when it differs and toasts). Only with caps.fxState; the key is built from the page's slot type now (a slot that holds another effect matches nothing). */
  function fxStateCap() { return !!(NC.on && NC.caps && NC.caps.fxState === true); }
  function onFxState(m) {
    if (!fxStateCap() || !m || !(m.tr >= 0 && m.tr <= 32) || m.tr !== Math.floor(m.tr) || !(m.slot >= 0 && m.slot <= 7) || typeof m.key !== 'string' || typeof m.text !== 'string') return;
    var S = host.S && host.S(), A = S ? (m.tr === 32 ? S.mfx : S.tfx && S.tfx[m.tr]) : null, f = A && A[m.slot]; if (!f || typeof f.type !== 'string') return;
    if (typeof host.pumpState === 'function') try { host.pumpState(m.tr, [[m.slot, m.slot + ':' + f.type, m.key, m.text]]); } catch (e) { log('native core client: pumpState failed', e); }
  }
  /* build 798: the native chains host's Resample takes. `chains.resample.chunk` {rid, c, off, n, b} (base64 LE float32; c 0 = Left first, then 1 = Right; pieces of up to 262144 frames) then the closing
     `chains.resample` {rid, tr, id, n, sr, bars, tempo, pad, slices, dropped}. Rebuilt into the take the web worklet's {op:'resample'} message gives, {id, L, R, sr, bars, tempo, pad, slices, track}, for host.resampleIn.
     Only the native engine sends these (the web path never reaches here). A closing event without all of its pieces is dropped; the pieces are freed after use; at most RS_MAX takes wait (the oldest goes) and a take is at most 32 s. */
  var RS_MAX = 4, RS_SRMAX = 384000, RS_FRMAX = 32 * RS_SRMAX, RS_PIECE = 262144, rsPend = {}, rsOrder = [];
  function rsDrop(rid) { delete rsPend[rid]; var i = rsOrder.indexOf(rid); if (i >= 0) rsOrder.splice(i, 1); }
  function onRsChunk(m) {
    if (!m || typeof m.rid !== 'number' || (m.c !== 0 && m.c !== 1) || !(m.off >= 0) || m.off !== Math.floor(m.off) || !(m.n > 0 && m.n <= RS_PIECE) || m.off + m.n > RS_FRMAX) return;
    var f = f32Of(m.b); if (!f || f.length !== m.n) return;
    var e = rsPend[m.rid];
    if (!e) { e = rsPend[m.rid] = { p: [{}, {}], fr: 0 }; rsOrder.push(m.rid); while (rsOrder.length > RS_MAX) rsDrop(rsOrder[0]); }
    if (e.p[m.c][m.off]) return;   // a repeated piece
    e.p[m.c][m.off] = f; e.fr += f.length;
    if (e.fr > 2 * RS_FRMAX) rsDrop(m.rid);
  }
  function onResample(m) {
    if (!m || typeof m.rid !== 'number') return;
    var e = rsPend[m.rid]; rsDrop(m.rid);   // (the pieces are freed whatever follows)
    if (!e) return;
    var n = m.n | 0, sr = +m.sr;
    if (!(n > 0) || !(sr >= 8000 && sr <= RS_SRMAX) || n > Math.ceil(32 * sr) + 1 || typeof m.id !== 'string') return;
    var ch = [];
    for (var c = 0; c < 2; c++) {
      var a = new Float32Array(n), got = 0, offs = Object.keys(e.p[c]).map(Number).sort(function (x, y) { return x - y; });
      for (var i = 0; i < offs.length; i++) { var off = offs[i], f = e.p[c][off]; if (off !== got || off + f.length > n) break; a.set(f, off); got += f.length; }
      if (got !== n) { log('native core client: resample take ' + m.id + ' dropped: channel ' + c + ' has ' + got + ' of ' + n + ' frames'); return; }   // (a gap or an overlap stops the copy short)
      ch.push(a);
    }
    e = null;
    if (typeof host.resampleIn === 'function') try { host.resampleIn({ id: m.id, L: ch[0], R: ch[1], sr: sr, bars: m.bars | 0, tempo: +m.tempo, pad: m.pad | 0, slices: m.slices | 0, track: m.tr | 0 }); } catch (err) { log('native core client: resampleIn failed', err); }
  }
  NC._f32Of = f32Of;   // (tests)
  /** The page's node-like view of track tr (32 = the master's effects), or null: neither meters2 nor fxHold (the panels stay empty as today) or a track outside 0..32. */
  NC.fxNode = function (tr) {
    if (!(meters2() || fxHoldCap()) || !(tr >= 0 && tr <= 32) || tr !== Math.floor(tr)) return null;
    var v = MTR.views[tr];
    if (!v) {
      v = MTR.views[tr] = { tr: tr, lvl: null, lvlT: 0, dyn: null, port: { postMessage: function (m) {
        if (!m) return;
        if (viewPost(v, m)) return;   // ML: a hold or a watching
        if (!meters2()) return;
        var ch = false;
        if (m.lvl !== undefined) ch = want(MTR.wanted.fx, tr, !!m.lvl) || ch;
        if (m.tel !== undefined) ch = want(MTR.wanted.dyn, tr, !!m.tel) || ch;
        if (ch) mtrNote(false);
      } } };
    }
    return v;
  };
  /** Anything that changes whether a PLAY runs, the engine, or the page's hold: the state is looked at again. */
  NC.metersSync = function (force) { mtrNote(!!force); };
  /** NC: METRONOME / CLICK LEVEL / REC changed: the click's setting is looked at again (sent at once when it differs). */
  NC.metroSync = function () { metNote(false); };
  /** LOW LATENCY (live): the engine has it (hello caps.lowLat): Settings shows its row. lowLatSync sends a changed setting at once (the engine takes it at the next PLAY). */
  NC.lowLatOk = function () { return lowLatCap(); };
  NC.lowLatSync = function () { llNote(false); };
  /** FADE OUT WHEN IDLE: the engine has it (hello caps.idleFade). idleFadeSync sends a changed setting at once; idleTouch is the user-input ping. */
  NC.idleFadeOk = function () { return idleFadeCap(); };
  NC.idleFadeSync = function () { ifNote(false); };
  NC.idleTouch = function () { ifNote(true); };
  try { if (typeof window !== 'undefined' && window.addEventListener) window.addEventListener('tp-input', function () { ifNote(true); }); } catch (e) { /* ignore */ }   // the page's key / pointer / touch / MIDI ping (idleFadeWake)
  /** REC-NATIVE: the engine can play the REC count-in (`play` {ci}: hello caps.countIn, which needs the engine's click, caps.metro). False: the page keeps handing a count-in PLAY to the old engine. */
  /** MIDI CLOCK FOLLOW: the shell can follow the external clock on the native engine (hello caps.clockFollow): the page lifts its "MIDI clock follow needs the old engine" block. clockFollowSync sends a changed state at once (the setting toggled while a native PLAY runs). */
  NC.clockFollowOk = function () { return clockFollowCap() && !!tc; };
  NC.clockFollowSync = function () { ckNote(); };
  /** ABLETON LINK ON THE NATIVE ENGINE (build 805): the shell can follow Link in the engine (hello caps.linkFollow): the page lifts its "Ableton Link needs the old engine" block. linkFollowSync sends a changed state at once (the Link switch toggled). linkFollowOn: link.follow on was sent (the page stands its own Link work down). */
  NC.linkFollowOk = function () { return linkFollowCap() && !!tc; };
  NC.linkFollowSync = function () { try { lfNote(); } catch (e) { /* ignore */ } };
  NC.linkFollowOn = function () { return !!(LF.sent && tc && NC.on); };
  NC.countInOk = function () { return !!(NC.on && tc && NC.caps && NC.caps.countIn === true && NC.caps.metro === true); };
  /** STEM: the engine has the track effect (hello caps.stem): the page lets a song with an audible STEM play (and render) on it. */
  NC.stemOk = function () { return !!(NC.on && tc && NC.caps && NC.caps.stem === true); };
  /* NATIVE RENDER (build 808; hello caps.nativeRender, native caps2 bit 2 THUNDER_LIVE_CAP2_RENDER; CORE-BRIDGE 7.4 on `native`): RENDER SONG / RENDER STEMS on the core's offline renderer over the song and pads the engine
     holds, the file written by the SHELL (desktop: the Save dialog's path; Android: the app's cache, then the system save dialog, as a download). Only small JSON crosses the bridge, so a long song or many stems never sit in
     the page's memory. NC.renderOk(sr) says it may be used: the cap, the engine up, native wanted, nothing forcing the old engine, the export rate is the engine's. NC.render(o, onProg) first makes sure the engine has the
     song as it is now (its verdict ok: a song that falls back is rendered by the page) and every pad (whenPads), then asks render.start; it resolves with the shell's final `render` event ({ok:true, ...} or {cancelled:true})
     and rejects when the native render cannot be used or fails (the page then renders itself). NC.renderCancel() stops it. A shell that goes quiet for RENDER_QUIET_MS is given up on (cancel sent, rejected). */
  var RENDER_PADS_MS = 20000, RENDER_QUIET_MS = 60000;
  var RD = { cur: null, rid: (Date.now() % 100000) * 1000, cancelReq: false };
  function renderCap() { return !!(NC.on && tc && NC.caps && NC.caps.nativeRender === true); }
  /* RENDER SEED ON THE ENGINE (build 825; hello caps.renderSeed, native caps2 bit 3 THUNDER_LIVE_CAP2_RENDER_SEED, `native` n1/render-seed): render.start takes an optional `seed` (a whole number 0 .. 4294967295, the page's render seed, build 824),
     which seeds the engine's chance rolls and random stream the way the page's makeSeq does. It is sent ONLY to a shell that advertises the cap (an older shell would ignore or refuse the field); absent = the render as before.
     NC.renderSeedOk() tells the page whether a native render will honour its seed (the page remembers the seed of a render that did). */
  function renderSeedCap() { return renderCap() && !down() && NC.caps.renderSeed === true; }
  NC.renderSeedOk = function () { return renderSeedCap(); };
  NC.renderOk = function (sr) {
    if (!renderCap() || down() || !host) return false;
    try { if (!wanted()) return false; if (host.blocked && host.blocked()) return false; } catch (e) { return false; }
    return !(sr > 0) || !(NC.sr > 0) || Math.abs(sr - NC.sr) < 0.5;
  };
  function renderEnd(c, fn, v) { if (RD.cur !== c) return; RD.cur = null; clearInterval(c.watch); fn(v); }
  function onRender(m) {
    var c = RD.cur; if (!c || !m || m.rid !== c.rid) return;
    c.last = nowMs();
    if (m.ok === undefined) { try { if (c.onProg) c.onProg(m); } catch (e) { /* ignore */ } return; }
    if (m.ok === true || m.cancelled) return renderEnd(c, c.res, m);
    renderEnd(c, c.rej, new Error(m.err || 'the native render failed'));
  }
  NC.render = function (o, onProg) {
    if (!o || !NC.renderOk(o.sr)) return Promise.reject(new Error('the native render is not available'));
    if (RD.cur) return Promise.reject(new Error('busy: another render is running'));
    RD.cancelReq = false;
    var api = host.padApi ? host.padApi() : undefined;
    try { if (typeof NC.kit === 'function') NC.kit(api); if (typeof NC.chopAll === 'function') NC.chopAll(api); } catch (e) { log('native core client: render kit hook failed', e); }
    return Promise.all([NC.whenPads(RENDER_PADS_MS), verdictNow()]).then(function (r) {
      if (!r[0]) throw new Error('the pads did not reach the native engine in time');
      var v = r[1]; if (!v || !v.ok) throw new Error('the native engine cannot play this song (' + reasonText(v) + ')');
      if (RD.cancelReq) { RD.cancelReq = false; return { ok: false, cancelled: true }; }   // cancelled while the song and pads were being made current: nothing was asked
      if (!NC.renderOk(o.sr)) throw new Error('the native render is not available');
      var rid = ++RD.rid, pm = 1; try { var p0 = host.pdc ? host.pdc() : 1; if (p0 === 0 || p0 === 1 || p0 === 2) pm = p0; } catch (e) { /* ignore */ }
      var m = { t: 'render.start', rid: rid, what: o.stems ? 'stems' : 'song', bits: o.bits === 16 ? 16 : 24, norm: !!o.norm, tail: !!o.tail, pdc: pm, sr: +o.sr || NC.sr, name: String(o.name || '') };
      if (o.stems) { m.stems = o.stems.slice(); m.names = o.names.slice(); }
      if (o.path) m.path = String(o.path);
      var sd = o.seed == null ? NaN : Math.floor(+o.seed); if (renderSeedCap() && isFinite(sd) && sd >= 0 && sd <= 4294967295) m.seed = sd;   // build 825: only with the cap; a bad value is left out (the render is unseeded, as before)
      return new Promise(function (res, rej) {
        var c = { rid: rid, res: res, rej: rej, onProg: onProg, last: nowMs(), watch: 0 };
        RD.cur = c;
        c.watch = setInterval(function () { if (nowMs() - c.last > RENDER_QUIET_MS) { try { send({ t: 'render.cancel', rid: rid }); } catch (e) { /* ignore */ } renderEnd(c, rej, new Error('no answer from the native render')); } }, 1000);
        var p; try { p = tc.ask(m, ASK_MS); } catch (e) { return renderEnd(c, rej, e); }
        Promise.resolve(p).then(function (r) {
          c.last = nowMs();
          if (!r || r.ok !== true) renderEnd(c, rej, new Error((r && (r.error || r.err)) || 'the shell refused the render'));
        }, function (e) { renderEnd(c, rej, e || new Error('no answer to render.start')); });
      });
    });
  };
  NC.renderCancel = function () { var c = RD.cur; if (c && tc) send({ t: 'render.cancel', rid: c.rid }); else RD.cancelReq = true; };
  function onFxLvl(m) {
    if (!meters2() || !m || !(m.tr >= 0 && m.tr <= 32) || !m.a || typeof m.a.length !== 'number') return;
    var v = MTR.views[m.tr | 0]; if (!v) return;
    var a = []; for (var i = 0; i < 8; i++) { var x = +m.a[i]; a.push(isFinite(x) && x > 0 ? x : 0); }
    v.lvl = a; v.lvlT = nowMs();
  }
  /* ch.lvl {tr, in:[l,r], out:[l,r]} (linear peaks): the page's mono bar is max(l, r). Fed to the page's chains screen through host.chLvlIn(tr, in, out); the page keeps its own age limit and the frame its own decay. Only while a native PLAY runs. */
  function onChLvl(m) {
    if (!meters2() || !playSent || !m || !(m.tr >= 0 && m.tr <= 31) || m.tr !== Math.floor(m.tr)) return;
    var pk = function (a) { if (!a || typeof a.length !== 'number') return 0; var x = Math.max(+a[0] || 0, +a[1] || 0); return isFinite(x) && x > 0 ? x : 0; };
    if (typeof host.chLvlIn === 'function') try { host.chLvlIn(m.tr, pk(m['in']), pk(m.out)); } catch (e) { log('native core client: chLvlIn failed', e); }
  }
  /* meters {seq, at, a:[70]} (live.h THUNDER_LIVE_EV_METERS): a[2s] peak, a[2s + 1] rms of slot s; slots 0..31 the tracks, 32 the preview bus, 33 master L, 34 master R (linear, mono downmix of a track as the page's analysers read it).
     Fed to the page through host.metersIn(Array(70)) (every number checked: a bad one is 0); the page stamps the time and keeps its own 600 ms age limit and its decay / hold. Only while a native PLAY runs. */
  function onMeters(m) {
    if (!playSent || !m || !m.a || typeof m.a.length !== 'number' || m.a.length < 70 || !host || typeof host.metersIn !== 'function') return;
    var a = new Array(70); for (var i = 0; i < 70; i++) { var x = +m.a[i]; a[i] = isFinite(x) && x > 0 ? x : 0; }
    try { host.metersIn(a); } catch (e) { log('native core client: metersIn failed', e); }
  }
  /* master.lvl {inPk, outPk, tp (linear), inLu, outLu (LUFS, -180 = silence), comp, compIn (dB, -200 = compressor off), lim, load, sup: [48 dB]|null}: the field names of the master worklet's e.data.meter. Fed to the page through host.mstIn(obj), the page stamps the time
     and keeps its own 600 ms age limit. Only with meters2 and while a native PLAY runs. Every number is checked: a bad one becomes the silent value (0; loudness -180; compIn -200), a bad sup becomes null (what the page shows with the suppressor off). */
  function onMstLvl(m) {
    if (!meters2() || !playSent || !m || typeof m !== 'object' || typeof host.mstIn !== 'function') return;
    var n = function (x, d) { x = typeof x === 'number' ? x : NaN; return isFinite(x) ? x : d; };
    var o = { inPk: Math.max(0, n(m.inPk, 0)), outPk: Math.max(0, n(m.outPk, 0)), tp: Math.max(0, n(m.tp, 0)), inLu: n(m.inLu, -180), outLu: n(m.outLu, -180),
      comp: Math.min(0, n(m.comp, 0)), compIn: n(m.compIn, -200), lim: Math.min(0, n(m.lim, 0)), load: Math.max(0, n(m.load, 0)), sup: null };
    var a = m.sup; if (a && typeof a.length === 'number' && a.length === 48) { var u = []; for (var i = 0; i < 48; i++) u.push(Math.max(0, n(a[i], 0))); o.sup = u; }
    try { host.mstIn(o); } catch (e) { log('native core client: mstIn failed', e); }
  }
  function onFxDyn(m) {
    if (!meters2() || !m || !(m.tr >= 0 && m.tr <= 32) || !m.d || typeof m.d.length !== 'number') return;
    var v = MTR.views[m.tr | 0]; if (!v) return;
    var S = host.S && host.S(), A = S ? (m.tr === 32 ? S.mfx : S.tfx && S.tfx[m.tr]) : null, list = [];
    for (var i = 0; i < m.d.length; i++) {
      var e = m.d[i]; if (!e || e.length < 5) continue;
      var slot = e[0] | 0, f = A && A[slot];
      if (!f || f.type !== e[1]) continue;   // a plan was just swapped: the report is for the old effect (4.5)
      list.push([slot, slot + ':' + f.type, [+e[2] || 0, +e[3] || 0, +e[4] || 0]]);
    }
    if (list.length && typeof host.fxDynIn === 'function') try { host.fxDynIn(v, list); } catch (e) { log('native core client: fxDynIn failed', e); }
  }

  /* ---- PC6: the shell's recovery copy (N2-NOTES H5: `recovery`, `recovery.get`, `recovery.drop`; and the new `recovery.put`, docs/plans/PC6-NOTES.md).
     The shell keeps what the page last gave it when the app is swiped away with unsaved work. Today that copy is the last `song.load` message (the engine snapshot, NOT the project text and not the kit).
     So: while the song is unsaved (host.dirty()) the page hands the shell its project text every ~10 s (`recovery.put {project}`, fire and forget, only with caps.recoveryPut and only when the text changed).
     On start-up the shell says `recovery {title, time, file}` once per hello when it holds a copy: the page asks "Restore unsaved changes?" (Restore / Discard). Restore loads the project text (the page's own
     put; a copy that is only the song.load message restores the song alone: the kit and sample audio, presets and impulse responses are NOT in it); both answers end in `recovery.drop`.
     No put is sent while a copy waits for the answer (it would overwrite the copy the person is deciding about); a prompt closed without an answer keeps the copy and the hold for the session. ---- */
  var RCV_MS = 10000;         // the put interval
  var RCV_MAX = 24e6;         // characters: a project with more is not put (a bridge message that size would hold the page); rcvTooBig
  var RCV_COST = 40;          // the next put waits at least this many times the last one's cost (a big project is not stringified every 10 s on a slow phone)
  var RV = { t: 0, last: '', hold: false, asked: false, cost: 0, big: null, put: false };   // big: the title of the project last found too big   // put: a recovery.put of this session may still be on the shell's disk
  function rcvPutOn() { return !!(NC.on && NC.caps && NC.caps.recoveryPut && host && typeof host.projText === 'function' && typeof host.dirty === 'function'); }
  // The older copy the shell holds would be offered as if it were current: it is dropped (no `clean`: the song is still unsaved, so a swipe-away still writes the shell's song.load copy), and the person is told once.
  function rcvTooBig(n) {
    var title = typeof host.title === 'function' ? String(host.title()) : '';
    if (RV.big === title) return;
    RV.big = title; RV.last = ''; RV.put = false;
    log('native core client: project too big for recovery.put (' + n + ' characters)');
    try { Promise.resolve(tc.ask({ t: 'recovery.drop' }, ASK_MS)).then(function () {}, function (e) { log('native core client: recovery.drop failed', e); }); } catch (e) { log('native core client: recovery.drop failed', e); }
    host.toast('Recovery copies are off for this project: it is too big. Save often.', 6000);
  }
  function rcvTick() {
    RV.t = 0; if (!NC.on || !rcvPutOn()) return;
    var wait = RCV_MS;
    if (rcvPutOn() && !RV.hold && !down()) {
      try {
        if (host.dirty()) {
          var t0 = nowMs(), text = host.projText(); RV.cost = nowMs() - t0;
          if (typeof text === 'string' && text && text !== RV.last) {
            if (text.length > RCV_MAX) rcvTooBig(text.length);
            else { RV.big = null; RV.last = text; RV.put = true; send({ t: 'recovery.put', project: text }); }
          }
        } else { RV.last = ''; rcvClean(); }   // saved: the next unsaved change puts again (and the shell's copy is dropped, in case the page's dirty flag fell between two looks)
      } catch (e) { log('native core client: recovery.put failed', e); }
      wait = Math.max(RCV_MS, RV.cost * RCV_COST);
    }
    RV.t = setTimeout(rcvTick, wait);
  }
  /* PC8: the page's unsaved state went false (a save, a new / opened project, undo back to clean): the put this session made is stale, so the shell is told to forget it (`recovery.drop`, both shells: translator `recovery.drop`
     / Recovery.kt; an ASK that deletes the put and the song.load copy). Only when this session put something and no copy awaits the person's answer (RV.hold: that copy is the one being decided). */
  function rcvClean() {
    if (!RV.put || RV.hold || !rcvPutOn() || down()) return;
    try { if (host.dirty()) return; } catch (e) { return; }
    RV.put = false; RV.last = '';
    try { Promise.resolve(tc.ask({ t: 'recovery.drop', clean: true }, ASK_MS)).then(function () {}, function (e) { log('native core client: recovery.drop failed', e); }); } catch (e) { log('native core client: recovery.drop failed', e); }
  }
  function rcvStart() { if (!RV.t && rcvPutOn()) RV.t = setTimeout(rcvTick, RCV_MS); }   // (no timer at all without caps.recoveryPut: nothing to put, and nothing keeps a test process alive)
  function rcvStop() { clearTimeout(RV.t); RV.t = 0; RV.put = false; RV.last = ''; RV.hold = false; RV.asked = false; }
  function ago(ms) { var m = Math.round((Date.now() - ms) / 60000); return !(m >= 0) ? '' : m < 1 ? 'just now' : m < 90 ? m + ' min ago' : m < 2880 ? Math.round(m / 60) + ' h ago' : Math.round(m / 1440) + ' days ago'; }
  /** The copy as a project text for the page's loader: the page's own put, or (only the song.load message) the song wrapped as a project, which has no kit. */
  function rcvProject(text) {
    var j; try { j = JSON.parse(text); } catch (e) { return null; }
    if (!j || typeof j !== 'object') return null;
    if (j.app === 'thunder-project' && j.song) return { text: text, full: true };
    if (j.t === 'song.load' && j.S && typeof j.S === 'object') return { text: JSON.stringify({ app: 'thunder-project', v: 1, song: j.S }), full: false };
    return null;
  }
  function onRecovery(m) {
    if (!NC.on || !m || RV.asked) return;
    RV.asked = true; RV.hold = true;   // from now on the shell's copy is being decided: no put
    var title = m.title ? String(m.title).slice(0, 60) : (m.file ? String(m.file).split(/[\\/]/).pop() : 'your song'), when = +m.time > 0 ? ago(+m.time) : '';
    var go = function () { rcvAsk(title, when); };
    setTimeout(go, 1200);   // let the page finish starting before a question appears on it
  }
  function rcvAsk(title, when) {
    if (!NC.on || typeof host.askRestore !== 'function' || typeof host.restore !== 'function') { RV.asked = false; RV.hold = false; return; }
    Promise.resolve().then(function () { return host.askRestore(title, when); }).then(function (i) {
      if (i === 1) return drop();                   // Discard
      if (i !== 0) { return; }                       // closed without an answer: the copy stays (asked again at the next start); no put this session so as not to replace it
      return tc.ask({ t: 'recovery.get' }, ASK_MS).then(function (r) {
        var pr = r && r.ok ? rcvProject(r.text) : null;
        if (!pr) { host.toast('The unsaved changes could not be read back.', 4000); return; }   // the copy stays
        return Promise.resolve(host.restore(pr.text, title)).then(function (ok) {
          if (!ok) return;   // the page refused or the person said no (Save changes? asked first): the copy stays
          if (!pr.full) host.toast('Restored the song. Its kit and sample audio are not in the recovery copy: check them.', 6000);
          return drop();
        });
      });
    }).catch(function (e) { log('native core client: recovery restore failed', e); });
    function drop() { return Promise.resolve(tc.ask({ t: 'recovery.drop' }, ASK_MS)).then(function () { RV.hold = false; RV.last = ''; }, function () { RV.hold = false; }); }
  }

  /* ---- build 800: files from the Android shell (SongFiles.kt; PARITY-AUDIT 11). Behind hello caps.files AND host.fileOpened (the page gives none in the desktop app, which has its own file bridge).
     The shell holds a `.thunder` tapped in a file manager (VIEW / SEND) until the page says `file.ready`, then sends {t:'file.opened', ok, uri, name, text, mtime, size, writable} (or ok:false + error); the page says it again after
     every load, so it is sent once per attach: after the recovery question (if any) is settled and the page has had a moment to start. file.open {uri} reads a file again by its uri (Open recent). ---- */
  var FL = { sent: false, T: 0, tries: 0 };
  function filesCap() { return capOn('files') && !!host && typeof host.fileOpened === 'function'; }
  NC.filesOn = function () { return filesCap() && !!tc; };
  function fileReadySend() {
    if (!filesCap() || FL.sent) return;
    if (RV.hold && FL.tries++ < 120) { FL.T = setTimeout(fileReadySend, 500); return; }   // the recovery question is on screen: a tapped file waits (at most a minute)
    FL.sent = true; send({ t: 'file.ready' });
  }
  function onFileOpened(m) {
    if (!m || !filesCap()) return;
    if (m.ok === false || typeof m.text !== 'string') { try { host.toast('Couldn\u2019t open the file' + (m.name ? ' ' + m.name : '') + (m.error ? ': ' + m.error : '') + '.', 6000); } catch (e) { /* ignore */ } return; }
    Promise.resolve().then(function () { return host.fileOpened(m); }).catch(function (e) { log('native core client: file.opened failed', e); });
  }
  function filesSubscribe(on) {
    clearTimeout(FL.T); FL.sent = false; FL.tries = 0;
    if (!filesCap()) return;
    on('file.opened', onFileOpened);
    FL.T = setTimeout(fileReadySend, 1500);   // let the page finish starting (as the recovery question does)
  }
  /** Open recent: the shell reads the file again by its uri. Resolves {ok, text, name, ...} or {ok:false, error}. */
  NC.fileRead = function (uri) {
    if (!filesCap() || !tc) return Promise.resolve({ ok: false, error: 'this app has no file access' });
    return tc.ask({ t: 'file.open', uri: String(uri) }, 30000).then(function (r) { return r || { ok: false, error: 'no answer' }; }, function (e) { return { ok: false, error: 'the app did not answer (' + (e && e.message ? e.message : e) + ')' }; });
  };

  /** Open: the shell's own file picker, which keeps a write grant, so a later SAVE writes the file back. Resolves {ok, uri, name, text, mtime, size}, {ok:false, cancelled:true}, or {ok:false, error}. The dialog can stay open a long time. */
  NC.fileOpenDialog = function () {
    if (!filesCap() || !tc) return Promise.resolve({ ok: false, error: 'this app has no file access' });
    return tc.ask({ t: 'file.open', dialog: true }, 600000).then(function (r) { return r || { ok: false, error: 'no answer' }; }, function (e) { return { ok: false, error: 'the app did not answer (' + (e && e.message ? e.message : e) + ')' }; });
  };

  /* ---- build 838: QUICK SAVE. Save in place with no dialog (the shell's file.save: conflict check, backup, size check) and Save as through the system picker (file.saveAs {dialog:true}). Behind hello caps.quickSave (an older app lacks it: the page keeps the download path). ---- */
  NC.quickSaveOn = function () { return filesCap() && !!tc && !!NC.caps && NC.caps.quickSave === true; };
  /** SAVE: the shell writes [text] over the file at [uri]. o: {force, mtime, size} (force = overwrite a changed file; mtime / size = what the page last saw, for a file saved before a relaunch). Resolves {ok, uri, name, mtime, size} or {ok:false, error, changed?, gone?, noSession?, noGrant?}. */
  NC.fileSave = function (uri, text, o) {
    if (!NC.quickSaveOn()) return Promise.resolve({ ok: false, error: 'this app cannot save in place' });
    o = o || {}; var m = { t: 'file.save', uri: String(uri), text: String(text) };
    if (o.force) m.force = true; if (+o.mtime > 0) m.mtime = +o.mtime; if (+o.size >= 0) m.size = +o.size;
    return tc.ask(m, 60000).then(function (r) { return r || { ok: false, error: 'no answer' }; }, function (e) { return { ok: false, error: 'the app did not answer (' + (e && e.message ? e.message : e) + ')' }; });
  };
  /** SAVE AS: the system's save dialog (name suggested), then the file is written. Resolves {ok, uri, name, mtime, size}, {ok:false, cancelled:true}, or {ok:false, error}. The dialog can stay open a long time. */
  NC.fileSaveAs = function (name, text) {
    if (!NC.quickSaveOn()) return Promise.resolve({ ok: false, error: 'this app cannot save in place' });
    return tc.ask({ t: 'file.saveAs', name: String(name), text: String(text), dialog: true }, 600000).then(function (r) { return r || { ok: false, error: 'no answer' }; }, function (e) { return { ok: false, error: 'the app did not answer (' + (e && e.message ? e.message : e) + ')' }; });
  };

  /* ---- PC7: the desktop shell's audio devices, input / takes and MIDI (H7; docs/port/H7-NOTES.md, CORE-BRIDGE 8). Everything is behind the hello caps:
     devices -> dev.list / dev.open / the `dev` events, inputs -> rec.* / take, midi -> midi.cfg / midi.ports / midi.in, rt -> rt.*. An Android shell says none of them: no code here runs. ---- */
  var DV = { devices: [], wantOut: '', wantIn: '', audio: null, input: null, listed: false };   // the shell's truth: the last dev.list / dev.open / hello bodies
  var MI = { devs: [], ins: [], ports: [], late: 0, sent: 0, sig: '', cfg: '', off: null, offT: 0, heard: false };
  var LS = {};   // listeners by event type
  var LISTEN = { dev: 1, rec: 1, 'rec.done': 1, 'midi.ports': 1, 'midi.in': 1 };
  var BUFS = [64, 128, 256, 512, 1024];   // what Settings offers for the buffer (the shell takes 0 or 16..8192)
  function capOn(k) { return !!(NC.on && tc && NC.caps && NC.caps[k] === true); }
  function emit7(t, m) { var a = LS[t]; if (!a) return; for (var i = 0; i < a.length; i++) { try { a[i](m); } catch (e) { log('native core client: ' + t + ' listener failed', e); } } }
  function h7Hello(r) {
    DV.devices = []; DV.listed = false; DV.wantOut = ''; DV.wantIn = ''; MI.sig = ''; MI.cfg = ''; MI.off = null; MI.heard = false;
    DV.audio = r && r.audio && typeof r.audio === 'object' ? r.audio : null; DV.input = r && r.input && typeof r.input === 'object' ? r.input : null;
    if (DV.audio && DV.audio.id != null) DV.wantOut = String(DV.audio.id);   // until dev.list says what was asked for
    if (DV.input && DV.input.id != null && DV.input.open) DV.wantIn = String(DV.input.id);
    if (DV.audio && DV.audio.latOut > 0) NC.outLat = DV.audio.latOut;
  }
  function h7Reset() { DV.devices = []; DV.listed = false; DV.audio = DV.input = null; MI.ins = []; MI.devs = []; MI.ports = []; MI.sig = ''; MI.cfg = ''; MI.off = null; MI.heard = false; LS = {}; }
  function h7Subscribe(on) {
    if (capOn('devices') || capOn('inDevs') || capOn('outDevs')) {   // outDevs (the Android shell, build 804): dev.list / dev.open for the OUTPUT too. inDevs (the Android shell, REC (c)): dev.list / dev.open for the INPUT only; it is not the desktop shell (no MIDI path, no output list)
      on('dev', onDev);
      devList();   // the list for Settings > Audio (the hello reply carries the open device only)
    }
    if (capOn('inputs')) { on('rec', function (m) { emit7('rec', m); }); on('rec.done', function (m) { emit7('rec.done', m); }); }
    if (NC.midiOn()) { on('midi.ports', onMidiPorts); on('midi.in', onMidiIn); }
  }
  function h7EngineUp() { MI.cfg = ''; if (NC.midiOn() && host && typeof host.midiCfg === 'function') { try { NC.midiCfg(host.midiCfg()); } catch (e) { /* ignore */ } } }

  // devices
  function takeList(r) {
    if (!r) return;
    if (Array.isArray(r.devices)) { DV.devices = r.devices; DV.listed = true; }
    if (r.out != null) DV.wantOut = String(r.out); if (r.in != null) DV.wantIn = String(r.in);
    if (r.audio && typeof r.audio === 'object') { DV.audio = r.audio; if (r.audio.latOut > 0) NC.outLat = r.audio.latOut; }
    if (r.input && typeof r.input === 'object') DV.input = r.input;
  }
  function devList() {
    if (!capOn('devices') && !capOn('inDevs') && !capOn('outDevs')) return Promise.resolve(null);
    return tc.ask({ t: 'dev.list' }, ASK_MS).then(function (r) { if (r && r.ok) { takeList(r); emit7('dev', { kind: 'list' }); } return r; }, function (e) { log('native core client: dev.list failed', e); return null; });
  }
  function onDev(m) {
    if (!m) return;
    if (m.kind === 'changed' && Array.isArray(m.devices)) { DV.devices = m.devices; DV.listed = true; }
    if (m.kind === 'lost' && m.which === 'in') DV.input = { open: false };   // the choice (wantIn) stays: the shell keeps it saved
    if (m.kind === 'reopened') { DV.audio = Object.assign({}, DV.audio || {}, { open: true, name: m.name != null ? m.name : (DV.audio && DV.audio.name), sr: m.sr || (DV.audio && DV.audio.sr), buf: m.buf != null ? m.buf : (DV.audio && DV.audio.buf) }); devList(); }
    emit7('dev', m);
  }
  /** The rates a device really has (its own `rates` list). The rule of the F-review: Settings offers these or 0 (the device's default), never another one. outId '' = the system default output. */
  function devRates(outId) {
    var d = null, i;
    for (i = 0; i < DV.devices.length; i++) { var x = DV.devices[i]; if (outId ? x.outId === outId : (x.isDefaultOut && x.outId)) { d = x; break; } }
    var r = d && Array.isArray(d.rates) ? d.rates : [], o = [];
    for (i = 0; i < r.length; i++) if (isFinite(+r[i]) && +r[i] > 0 && o.indexOf(+r[i]) < 0) o.push(+r[i]);
    return o.sort(function (a, b) { return a - b; });
  }
  /** Can this output (outId '' = the system default) run WASAPI exclusive? Only a device that says `exclusive: true` in dev.list (Windows shell); never on the Mac. */
  function devExcl(outId) {
    for (var i = 0; i < DV.devices.length; i++) { var x = DV.devices[i]; if (outId ? x.outId === outId : (x.isDefaultOut && x.outId)) return x.exclusive === true; }
    return false;
  }
  /** dev.open. cfg {out, in, sr, buf, exclusive}: out defaults to the one wanted now ('' = default), `in` is left out unless given (the input stays as it is), sr / buf default to the page's saved choice (aset.natSr / natBuf).
   *  An sr that is not in the output device's own rates is sent as 0 (the shell's miniaudio would resample it, with bursty callbacks and MIDI jitter: the F-review's rule). Never rejects. */
  function devOpen(cfg) {
    cfg = cfg || {};
    if (!capOn('devices') && !capOn('inDevs') && !capOn('outDevs')) return Promise.resolve({ ok: false, error: 'this shell has no audio devices' });
    var a = host.aset || {}, out = cfg.out != null ? String(cfg.out) : DV.wantOut;
    var sr = cfg.sr != null ? +cfg.sr : +a.natSr, buf = cfg.buf != null ? +cfg.buf : +a.natBuf;
    if (!(sr > 0) || devRates(out).indexOf(sr) < 0) sr = 0;
    buf = buf >= 16 && buf <= 8192 ? Math.round(buf) : 0;
    var m = { t: 'dev.open', out: out, sr: sr, buf: buf };
    var xc = cfg.exclusive != null ? !!cfg.exclusive : !!a.natExcl;   // exclusive is sent only for a device that can (or to switch one that runs exclusive / fell back off): a shell without it never sees the field
    if (devExcl(out)) m.exclusive = xc; else if (DV.audio && (DV.audio.exclusive || DV.audio.shared)) m.exclusive = false;
    if (cfg.in != null) m.in = String(cfg.in);
    return tc.ask(m, 30000).then(function (r) {   // 30 s: the first open of an input can sit on the macOS microphone prompt
      if (r && r.ok) { takeList(r); DV.wantOut = out; if (m.in != null) DV.wantIn = m.in; emit7('dev', { kind: 'opened', reply: r }); }
      return r || { ok: false, error: 'no answer' };
    }, function (e) { return { ok: false, error: 'the shell did not answer (' + (e && e.message ? e.message : e) + ')' }; });
  }
  function rtAsk(t) { return capOn('rt') ? tc.ask({ t: t }, ASK_MS).then(function (r) { return r; }, function () { return null; }) : Promise.resolve(null); }

  // input, takes
  function recAsk(m, ms) {
    if (!capOn('inputs')) return Promise.resolve({ ok: false, error: 'this shell has no audio input' });
    return tc.ask(m, ms || ASK_MS).then(function (r) { return r || { ok: false, error: 'no answer' }; }, function (e) { return { ok: false, error: 'the shell did not answer (' + (e && e.message ? e.message : e) + ')' }; });
  }
  /** The take's channels as Float32Arrays (c = the take's channel numbers, in order), at most 8M frames (32 MiB) a call: the shell refuses more than 64 MiB. Resolves {ok, sr, frames, data[], hostNs0, latencyFrames} or {ok:false, error}. */
  function recTake(id, chans, frames) {
    if (!capOn('inputs') || !tc || (typeof tc.take !== 'function' && typeof tc.ask !== 'function')) return Promise.resolve({ ok: false, error: 'the page cannot fetch takes here' });
    var STEP = 8 * 1024 * 1024, out = { ok: true, sr: 0, frames: frames, data: [], hostNs0: 0, latencyFrames: 0 }, jobs = [];
    chans.forEach(function (c, k) { out.data[k] = new Float32Array(frames); });
    var seq = Promise.resolve();
    chans.forEach(function (c, k) {
      for (var off = 0; off < frames; off += STEP) (function (off) {
        seq = seq.then(function () { var n = Math.min(STEP, frames - off); return takeOne(id, { ch: c, off: off, n: n }).then(function (r) { if (r && r.data && r.data[0]) out.data[k].set(r.data[0].subarray(0, n), off); if (r) { out.sr = r.sr || out.sr; out.hostNs0 = r.hostNs0 || out.hostNs0; out.latencyFrames = r.latencyFrames || out.latencyFrames; } }); });
      })(off);
    });
    return seq.then(function () { return out; }, function (e) { return { ok: false, error: String(e && e.message ? e.message : e) }; });
  }
  // REC step 4: the Android shim (res/raw/thunder_bridge.js) has no take(): the same wire the desktop shim decodes (desktop_bridge.js take) is read here, `take.chunk` {rid, c, off, b} (base64 LE float32, off from the asked range's start) then the reply
  function takeOne(id, o) {
    if (typeof tc.take === 'function') return tc.take(id, o);
    return new Promise(function (res, rej) {
      var msg = { t: 'take', take: id, ch: o.ch, off: o.off, n: o.n }, parts = [];
      var onChunk = function (m) { if (m && msg.id != null && m.rid === msg.id) parts.push(m); };   // (ask sets msg.id before any port message can arrive)
      tc.on('take.chunk', onChunk);
      var asked; try { asked = tc.ask(msg, 120000); } catch (e) { if (typeof tc.off === 'function') tc.off('take.chunk', onChunk); throw e; }   // (review) a throw from ask left onChunk on for good
      asked.then(function (r) {
        if (typeof tc.off === 'function') tc.off('take.chunk', onChunk);
        if (!r || !r.ok) { rej(new Error((r && (r.error || r.err)) || 'take refused')); return; }
        var nch = r.nch | 0, n = r.frames | 0, data = [], c, i, k;
        for (c = 0; c < nch; c++) data.push(new Float32Array(n));
        for (i = 0; i < parts.length; i++) {
          var p = parts[i], bin = atob(p.b), u = new Uint8Array(bin.length);
          for (k = 0; k < bin.length; k++) u[k] = bin.charCodeAt(k);
          var f = new Float32Array(u.buffer, 0, u.length >> 2);
          if (p.c >= 0 && p.c < nch && p.off >= 0 && p.off + f.length <= n) data[p.c].set(f, p.off);
        }
        res({ sr: r.sr, ch: nch, frames: n, data: data, hostNs0: r.hostNs0, latencyFrames: r.latencyFrames });
      }, function (e) { if (typeof tc.off === 'function') tc.off('take.chunk', onChunk); rej(e); });
    });
  }

  // MIDI
  function onMidiPorts(m) {
    if (!m) return;
    MI.heard = true; MI.devs = Array.isArray(m.devs) ? m.devs : []; MI.ins = Array.isArray(m.ins) ? m.ins : []; MI.ports = Array.isArray(m.ports) ? m.ports : [];
    MI.late = +m.late || 0; MI.sent = +m.sent || 0;
    var sig = JSON.stringify([MI.devs, MI.ins]);   // late / sent move every 3 s: not a change of the ports
    var changed = sig !== MI.sig; MI.sig = sig;
    emit7('midi.ports', { changed: changed, devs: MI.devs, ins: MI.ins, ports: MI.ports, late: MI.late, sent: MI.sent });
  }
  // The shell stamps a message with its own clock (wallNs: the host clock, not performance.now()): the page's clock for it is that stamp plus the lowest arrival delay seen (a lower envelope, let up 100 ppm), so spacing is kept and the page's own jitter is not added.
  function onMidiIn(m) {
    if (!m || !Array.isArray(m.bytes) || !m.bytes.length) return;
    var now = nowMs(), wall = +(m.wallNs != null ? m.wallNs : m.wall) / 1e6, ts = now;
    if (isFinite(wall) && wall > 0) {
      var cand = now - wall;
      if (MI.off == null || cand < MI.off) MI.off = cand; else MI.off = Math.min(cand, MI.off + (now - MI.offT) * 1e-4);
      MI.offT = now; ts = wall + MI.off;
    }
    emit7('midi.in', { port: m.port, bytes: m.bytes, ts: ts, f: m.f });
  }

  /** PC8: the page's unsaved state is gone (host.dirty() is false): drop the shell's recovery copy. */
  NC.dirtyOff = function () { rcvClean(); };
  /** PC8: the PEAK readout's reset. No shell has a message for it yet (CORE-BRIDGE 7.2 "Known gaps"): sent only when hello says caps.masterResetPeak === true, else nothing. Returns true when sent. */
  NC.mstResetPeak = function () { if (!capOn('masterResetPeak') || !playSent) return false; send({ t: 'master.resetPeak' }); return true; };
  NC.devOn = function () { return capOn('devices'); };
  NC.outOn = function () { return capOn('devices') || capOn('outDevs'); };   // build 804: the output chooser (Settings > Audio): the desktop shell, or the Android shell's caps.outDevs (dev.list / dev.open for the output). devOn / midiOn stay desktop-only
  NC.inOn = function () { return (capOn('devices') || capOn('inDevs')) && capOn('inputs'); };   // inDevs: the Android shell's input (REC (c)); NC.devOn / NC.midiOn stay desktop-only
  NC.midiOn = function () { return capOn('midi') && capOn('devices'); };   // the Android live shell also says caps.midi (its own MIDI path): the desktop shell is the one that says caps.devices
  NC.rtOn = function () { return capOn('rt'); };
  NC.devState = function () { return DV; };
  /** REC-NATIVE (b): the shell's monotonic ns (the clock rec.start's hostNs and the clock events' wallNs are on) of a page time in ms (performance.now()); null until the first clock pair. */
  NC.nsOfPage = function (ms) { return PH.have && PH.off != null && isFinite(ms) ? (ms - PH.off) * 1e6 : null; };
  NC.devList = devList; NC.devOpen = devOpen; NC.devRates = devRates; NC.devExcl = devExcl; NC.bufSizes = function () { return BUFS.slice(); };
  NC.recArm = function (chs) { return recAsk({ t: 'rec.arm', ins: chs }); };
  NC.recStart = function () { return recAsk({ t: 'rec.start' }); };
  NC.recStop = function () { return recAsk({ t: 'rec.stop' }, 15000); };
  NC.recTake = recTake;
  NC.recFree = function (id) { if (capOn('inputs')) send({ t: 'take.free', take: id }); };
  NC.rtSnapshot = function () { return rtAsk('rt.snapshot'); };
  NC.rtReset = function () { if (capOn('rt')) send({ t: 'rt.reset' }); };
  NC.midiState = function () { return MI; };
  /** The page's four ports: {outs:[4 ids], clockOut:[4 bool], gearDelay:[4 ms], clockIn}. Sent when it differs from what the shell holds. */
  NC.midiCfg = function (c) {
    if (!NC.midiOn() || !c) return false;
    var outs = [], ck = [], gd = [], i;
    for (i = 0; i < 4; i++) { outs.push(c.outs && typeof c.outs[i] === 'string' ? c.outs[i] : ''); ck.push(!!(c.clockOut && c.clockOut[i])); gd.push(Math.max(-50, Math.min(200, Math.round(+(c.gearDelay && c.gearDelay[i]) || 0)))); }
    var m = { t: 'midi.cfg', outs: outs, clockOut: ck, gearDelay: gd, clockIn: !!c.clockIn }, sig = JSON.stringify(m);
    if (sig === MI.cfg) return false;
    MI.cfg = sig; send(m);
    var g = Math.max.apply(null, gd.concat(0)); if (g !== gearMs) { gearMs = g; if (playSent && !leadT) lead(false); }   // (in the first 1.5 s the timer picks it up)
    return true;
  };
  /** Listen to 'dev', 'rec', 'rec.done', 'midi.ports' (changed, devs, ins, ports, late, sent) or 'midi.in' ({port, bytes, ts}); returns the function that stops it. */
  NC.listen = function (t, fn) {
    if (!LISTEN[t] || typeof fn !== 'function') return function () {};
    (LS[t] = LS[t] || []).push(fn);
    return function () { LS[t] = (LS[t] || []).filter(function (f) { return f !== fn; }); };
  };

  window.__thunderClient = NC;
})();
