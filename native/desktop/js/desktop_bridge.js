/* H6: the page's two objects on the native desktop shells (Windows WebView2, Mac WKWebView), injected at document start BEFORE the page runs.
   window.thunderCore   : CORE-BRIDGE v1 (docs/port/CORE-BRIDGE.md section 2), the same object the Android shell injects (native/android/.../thunder_bridge.js), over the web view's text channel.
   window.thunderDesktop: the 31 Electron IPC channels (docs/port/BRIDGE-TODAY.md section 4) with the shape electron/preload.js gives them.
   Transport. Page -> shell: one text message each. thunderCore: the JSON text, or "B:<base64>" for the bytes of a `put` chunk (the header goes just before it); thunderDesktop: "D:" + {ch, id, a}.
   Shell -> page: window.__thunderRecv(text), text = one or more JSON objects joined by "\n". Objects: {t:'dreply', id, v|err}, {t:'dpush', ch, v} (thunderDesktop), everything else is a thunderCore reply / event.
   The INIT placeholder (the one in `var INIT = ...` below) is replaced by the shell with the constants of DesktopApi::initJson() (the sendSync answers). Written in ES5 on purpose (the oldest web view this has to run in). */
(function () {
  'use strict';
  if (window.thunderCore) return;
  var INIT = __TPD_INIT__;
  var post = function (s) {
    if (window.chrome && window.chrome.webview) window.chrome.webview.postMessage(s);
    else if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.thunder) window.webkit.messageHandlers.thunder.postMessage(s);
  };
  var errors = [];
  window.addEventListener('error', function (e) { errors.push(String(e && e.message)); });
  window.addEventListener('unhandledrejection', function (e) { errors.push('rejection: ' + String(e && e.reason)); });

  /* ---------------------------------------------------------------- thunderCore */
  var handlers = {}, pending = {}, nextId = 1, caps = null;
  function emit(t, m) { var hs = handlers[t]; if (hs) for (var i = 0; i < hs.length; i++) { try { hs[i](m); } catch (e) {} } }
  function b64(bytes, o, end) {
    var s = '', step = 0x8000;
    for (var i = o; i < end; i += step) s += String.fromCharCode.apply(null, bytes.subarray(i, Math.min(i + step, end)));
    return btoa(s);
  }
  var tc = {
    v: 1, host: 'desktop',
    get caps() { return caps; },
    send: function (msg) { post(JSON.stringify(msg)); },
    ask: function (msg, ms) {
      return new Promise(function (res, rej) {
        var id = nextId++; msg.id = id;
        pending[id] = { res: res, to: setTimeout(function () { delete pending[id]; rej(new Error('ask timeout')); }, ms || 5000) };
        try { post(JSON.stringify(msg)); } catch (e) { clearTimeout(pending[id].to); delete pending[id]; rej(e); }   /* P3-9: a post that throws leaves nothing registered */
      });
    },
    on: function (t, fn) { (handlers[t] = handlers[t] || []).push(fn); },
    off: function (t, fn) { var hs = handlers[t]; if (hs) handlers[t] = hs.filter(function (h) { return h !== fn; }); },
    /* N4: a message with bytes (player.data): the JSON, then "B:<base64>", with nothing in between (the shell gives a binary message to the last header). */
    bin: function (msg, buffer) {
      var head = JSON.stringify(msg), body = 'B:' + b64(new Uint8Array(buffer), 0, buffer.byteLength);
      post(head); post(body);
    },
    /* put(id, {sr, ch, frames}, Float32Array[]): one header + one "B:" message per chunk of at most 1 MB per channel (CORE-BRIDGE 2 / 7 G2). Resolves on the shell's put.done. */
    put: function (id, meta, data, chunkBytes) {
      return new Promise(function (res, rej) {
        var ch = data.length, frames = meta.frames || data[0].length, cf = (chunkBytes || (1 << 20)) >> 2;
        var pid = nextId++, to = setTimeout(function () { tc.off('put.done', onDone); rej(new Error('put timeout')); }, 120000);
        var onDone = function (m) { if (m.pid === pid) { tc.off('put.done', onDone); clearTimeout(to); if (m.ok === false) rej(new Error(m.info || 'put refused')); else res(m); } };
        tc.on('put.done', onDone);
        try {   /* P3-9: a post that throws (a message too big for the boundary) must not leave the handler and the 120 s timer behind */
          for (var c = 0; c < ch; c++) {
            for (var o = 0; o < frames; o += cf) {
              var n = Math.min(cf, frames - o), piece = data[c].slice(o, o + n);
              post(JSON.stringify({ t: 'put.header', pid: pid, id: id, c: c, o: o, n: frames, last: (c === ch - 1) && (o + n >= frames), sr: meta.sr, ch: meta.ch || ch, frames: frames }));
              post('B:' + b64(new Uint8Array(piece.buffer), 0, piece.byteLength));
            }
          }
        } catch (e) { tc.off('put.done', onDone); clearTimeout(to); rej(e); }
      });
    },
    /* take(id[, {ch, off, n}]) (H7): the result of a recording (rec.stop answers with the take id). The shell sends `take.chunk` events {rid, ch, off, n, b} (base64 of little-endian float32) and then the
       reply {ok, sr, ch, frames}. At most 64 MiB per call (the shell says so otherwise): ask a channel (`ch`) or a range (`off`, `n` in frames) at a time for a big take. Resolves {sr, ch, frames, data: Float32Array[]}
       (`data` holds the asked channels in order). Release it with send({t:'take.free', take:id}). */
    take: function (id, o) {
      o = o || {};
      return new Promise(function (res, rej) {
        var rid = nextId++, parts = [];
        var onChunk = function (m) { if (m.rid === rid) parts.push(m); };
        tc.on('take.chunk', onChunk);
        var msg = { t: 'take', take: id, id: rid };
        if (o.ch != null) msg.ch = o.ch;
        if (o.off != null) msg.off = o.off;
        if (o.n != null) msg.n = o.n;
        pending[rid] = { to: setTimeout(function () { delete pending[rid]; tc.off('take.chunk', onChunk); rej(new Error('take timeout')); }, 120000), res: function (r) {
          tc.off('take.chunk', onChunk);
          if (!r.ok) { rej(new Error(r.error || r.err || 'take refused')); return; }
          var nch = r.nch, n = r.frames, data = [];
          for (var c = 0; c < nch; c++) data.push(new Float32Array(n));
          for (var i = 0; i < parts.length; i++) {
            var p = parts[i], bin = atob(p.b), u = new Uint8Array(bin.length);
            for (var k = 0; k < bin.length; k++) u[k] = bin.charCodeAt(k);
            var f = new Float32Array(u.buffer, 0, u.length >> 2);
            if (p.c >= 0 && p.c < nch) data[p.c].set(f, p.off);
          }
          res({ sr: r.sr, ch: nch, frames: n, data: data, hostNs0: r.hostNs0, latencyFrames: r.latencyFrames });
        } };
        post(JSON.stringify(msg));
      });
    }
  };
  window.thunderCore = tc;

  /* ---------------------------------------------------------------- thunderDesktop */
  var dpending = {}, dnext = 1, dpush = {};
  function dsend(ch, args) { post('D:' + JSON.stringify({ ch: ch, a: args || [] })); }
  /* D-03: these three open a modal dialog the user may keep open for minutes; a 60 s timeout would drop the reply while the file is still written. 30 min instead (see dinvoke). */
  var DIALOG_CH = { 'thunder:file-open': 1, 'thunder:file-saveas': 1, 'thunder:out-pick': 1 };
  function dinvoke(ch, args) {
    return new Promise(function (res, rej) {
      var id = dnext++;
      dpending[id] = { res: res, rej: rej, to: setTimeout(function () { delete dpending[id]; rej(new Error('no answer from the shell: ' + ch)); }, DIALOG_CH[ch] ? 1800000 : 60000) };   /* (review of #913) a dialog still gets a deadline, 30 min: a reply the shell's queue dropped must not hang a save forever */
      try { post('D:' + JSON.stringify({ ch: ch, id: id, a: args || [] })); } catch (e) { clearTimeout(dpending[id].to); delete dpending[id]; rej(e); }   /* P3-9 */
    });
  }
  function onPush(ch) { return function (cb) { (dpush[ch] = dpush[ch] || []).push(cb); return function () { dpush[ch] = (dpush[ch] || []).filter(function (f) { return f !== cb; }); }; }; }
  /* P1-1: a render is never one message. outWrite(path, data) keeps its shape (resolves {ok, path, bytes} or {error}) but sends begin, then one chunk of at most OUT_CHUNK bytes (base64) at a time, each answered before the next
     (that is the back-pressure), then end; the shell writes a temp file beside the target and renames it on end. Any failure sends abort (the shell also drops a silent transfer after 30 s and on a page reload). */
  var OUT_CHUNK = 1 << 20;
  function outWrite(p, data) {
    var u;
    try { u = data instanceof ArrayBuffer ? new Uint8Array(data) : new Uint8Array(data.buffer, data.byteOffset, data.byteLength); } catch (e) { return Promise.reject(e); }
    var tid = null;
    function abort() { if (tid !== null) { var t = tid; tid = null; dinvoke('thunder:out-write', [p, { op: 'abort', tid: t }]).then(function () {}, function () {}); } }
    return dinvoke('thunder:out-write', [p, { op: 'begin', bytes: u.length }]).then(function (r) {
      if (!r || r.error || !r.ok) return r;
      tid = r.tid;
      var o = 0;
      function next() {
        if (o >= u.length) { var t = tid; tid = null; return dinvoke('thunder:out-write', [p, { op: 'end', tid: t }]); }
        var end = Math.min(o + OUT_CHUNK, u.length), at = o;
        return dinvoke('thunder:out-write', [p, { op: 'chunk', tid: tid, o: at, b64: b64(u, at, end) }]).then(function (c) {
          if (!c || c.error) { tid = null; return c || { error: 'no answer' }; }   /* the shell already dropped the transfer */
          o = end; return next();
        });
      }
      return next();
    }).then(function (r) { tid = null; return r; }, function (e) { abort(); throw e; });
  }
  /* DROPPED PROJECT FILES (overnight 1 Dec): the page's drop handler asks pathOf(file) so that Save writes back to the dropped .thunder (the Electron app gave File.path). The web views give the page no path, so
     the shell sends the paths it knows (`thunder:dropped`): the Mac shell reads them from the drag itself; on Windows this script hands each dropped project File back to the shell with WebView2's
     postMessageWithAdditionalObjects, and the shell reads its path. The page reads pathOf after `await f.text()` and the save-changes question, by which time the answer has come. */
  var dropped = [];
  onPush('thunder:dropped')(function (ps) {
    var now = Date.now();
    for (var i = 0; ps && i < ps.length; i++) { var p = String(ps[i]); dropped.push({ name: p.split(/[\\/]/).pop(), path: p, t: now }); }
    if (dropped.length > 32) dropped = dropped.slice(dropped.length - 32);
  });
  function pathOf(f) {
    if (!f || !f.name) return '';
    var now = Date.now();
    for (var i = dropped.length - 1; i >= 0; i--) {
      var d = dropped[i];
      if (d.name !== f.name || now - d.t >= 120000) continue;
      /* two files of the same name in ONE drop (/A/song.thunder and /B/song.thunder): the name cannot say which one the page opened, so no path: Save asks where rather than write over the wrong file */
      for (var j = 0; j < dropped.length; j++) if (j !== i && dropped[j].t === d.t && dropped[j].name === d.name && dropped[j].path !== d.path) return '';
      return d.path;
    }
    return '';
  }
  if (window.chrome && window.chrome.webview && typeof window.chrome.webview.postMessageWithAdditionalObjects === 'function') {
    window.addEventListener('drop', function (e) {
      try {
        var fs = e.dataTransfer && e.dataTransfer.files, list = [];
        for (var i = 0; fs && i < fs.length; i++) if (/\.(thunder|json)$/i.test(fs[i].name)) list.push(fs[i]);
        if (list.length) window.chrome.webview.postMessageWithAdditionalObjects('F:drop', list);
      } catch (err) {}
    }, true);
  }
  window.thunderDesktop = {
    files: {
      open: function () { return dinvoke('thunder:file-open'); },
      read: function (p) { return dinvoke('thunder:file-read', [p]); },
      save: function (p, text) { return dinvoke('thunder:file-save', [p, text]); },
      saveAs: function (name, text, near) { return dinvoke('thunder:file-saveas', [name, text, near]); },
      outPick: function (name, near) { return dinvoke('thunder:out-pick', [name, near]); },
      outWrite: outWrite,
      outShow: function (p) { return dinvoke('thunder:out-show', [p]); },
      pathOf: pathOf   /* a dropped project's path (the shell's `thunder:dropped` push, matched by file name, newest first, for 2 minutes); '' when unknown: Save then asks where, as the website does */
    },
    app: {
      ready: function () { dsend('thunder:page-ready'); },
      onCloseAsk: function (cb) { onPush('thunder:close-ask')(function () { cb(); }); },
      closeAck: function () { dsend('thunder:close-ack'); },
      closeReply: function (ok) { dsend('thunder:close-reply', [!!ok]); },
      onOpenPath: function (cb) { onPush('thunder:open-path')(function (p) { cb(p); }); },
      naturalScroll: function () { return dinvoke('thunder:natural-scroll'); },
      playing: function (on) { dsend('thunder:playing', [!!on]); },
      reload: function () { dsend('thunder:reload'); }
    },
    link: {
      available: !!(INIT.link && INIT.link.available), why: String((INIT.link && INIT.link.why) || ''),
      enable: function (v, bpm) { return dinvoke('thunder:link-enable', [!!v, +bpm || 0]); },
      sync: function (v) { return dinvoke('thunder:link-sync', [!!v]); },
      setTempo: function (bpm) { return dinvoke('thunder:link-tempo', [+bpm]); },
      start: function (at, sync) { return dinvoke('thunder:link-start', [+at || 0, !!sync]); },
      stop: function () { return dinvoke('thunder:link-stop'); },
      now: function () { return dinvoke('thunder:link-now'); },
      onState: onPush('thunder:link-state'),
      onTime: onPush('thunder:link-time')
    },
    io: { start: function () { return dinvoke('thunder:io-start'); }, mic: function () { return dinvoke('thunder:io-mic'); }, available: !!(INIT.io && INIT.io.available) },
    power: { on: onPush('thunder:power') },
    /* n1/desktop-drive-oauth: Google Drive sign-in through the system browser (drive_auth.h). `auth` = this build has a Google client ID (INIT.drive.auth). signIn() opens the browser and resolves {ok:true}
       (or {error}); the token arrives later through onToken(cb): cb({access_token, expires_in}) or cb({error}) ('access_denied', 'timed_out', ...). The page then uses the token as the GIS callback's response. */
    drive: { auth: !!(INIT.drive && INIT.drive.auth), signIn: function () { return dinvoke('thunder:drive-signin'); }, onToken: onPush('thunder:drive-token') },
    updates: {
      state: function () { return dinvoke('thunder:upd-state'); },
      check: function () { return dinvoke('thunder:upd-check'); },
      act: function () { return dinvoke('thunder:upd-act'); },
      on: onPush('thunder:upd')
    }
  };

  /* N4: the UI sweeps' shells only (INIT.sweep comes from --sweep-dir / --cdp-port): the page installs its ?seqtest harness for thunderDesktop.sweep === true and for no other thunderDesktop (audit A-8). Read-only, not configurable. */
  if (INIT.sweep === true) Object.defineProperty(window.thunderDesktop, 'sweep', { value: true, enumerable: true });

  /* ---------------------------------------------------------------- the shell's lines */
  window.__thunderRecv = function (text) {
    var lines = String(text).split('\n');
    for (var i = 0; i < lines.length; i++) {
      if (!lines[i]) continue;
      var m; try { m = JSON.parse(lines[i]); } catch (e) { continue; }
      if (m.t === 'dreply') { var p = dpending[m.id]; if (p) { delete dpending[m.id]; clearTimeout(p.to); if (m.err) p.rej(new Error(m.err)); else p.res(m.v); } continue; }
      if (m.t === 'dpush') { var fs = dpush[m.ch]; if (fs) for (var k = 0; k < fs.length; k++) { try { fs[k](m.v); } catch (e) {} } continue; }
      if (m.t === 'reply' && pending[m.id]) { if (m.host && m.sr) tc.host = m.host; var q = pending[m.id]; delete pending[m.id]; clearTimeout(q.to); q.res(m); continue; }
      if (m.t === 'caps') caps = m;
      emit(m.t, m);
    }
  };
  if (window.chrome && window.chrome.webview) window.chrome.webview.addEventListener('message', function (e) { window.__thunderRecv(e.data); });
  window.addEventListener('load', function () { setTimeout(function () { emit('bridge', { t: 'bridge', up: true }); }, 0); });

  /* ---------------------------------------------------------------- the shell's own gate: every channel answers (H6). Called by the shell with --selftest; the result goes back as "S:<json>". */
  window.__thunderSelfTest = function () {
    var res = { ok: true, answered: [], failed: [], pageErrors: errors.slice(0, 20), host: tc.host };
    function within(p, ms) { return Promise.race([p, new Promise(function (r) { setTimeout(function () { r('__timeout__'); }, ms); })]); }
    function chk(name, v) { if (v === '__timeout__') { res.ok = false; res.failed.push(name); } else res.answered.push(name); }
    var td = window.thunderDesktop, jobs = [
      ['thunder:file-open', function () { return td.files.open(); }], ['thunder:file-read', function () { return td.files.read('/nonexistent/x.thunder'); }],
      ['thunder:file-save', function () { return td.files.save('/nonexistent-dir/x.thunder', '{}'); }], ['thunder:file-saveas', function () { return td.files.saveAs('x.thunder', '{}', ''); }],
      ['thunder:out-pick', function () { return td.files.outPick('x.wav', ''); }], 
      ['thunder:out-show', function () { return td.files.outShow('/nonexistent'); }],
      ['thunder:link-enable', function () { return td.link.enable(false, 120); }], ['thunder:link-sync', function () { return td.link.sync(false); }], ['thunder:link-tempo', function () { return td.link.setTempo(120); }],
      ['thunder:link-start', function () { return td.link.start(0, false); }], ['thunder:link-stop', function () { return td.link.stop(); }], ['thunder:link-now', function () { return td.link.now(); }],
      ['thunder:io-start', function () { return td.io.start(); }], ['thunder:io-mic', function () { return td.io.mic(); }], ['thunder:natural-scroll', function () { return td.app.naturalScroll(); }],
      ['thunder:upd-state', function () { return td.updates.state(); }], ['thunder:upd-check', function () { return td.updates.check(); }], ['thunder:upd-act', function () { return td.updates.act(); }]
    ];
    var chain = Promise.resolve();
    /* thunder:out-write (P1-1): the real chunked path. The shell's selftest Save dialog hands back a temp file for a name starting "tpd-selftest-"; 2.5 MB is three chunks. Then the refusal of a path nobody picked. */
    chain = chain.then(function () {
      var N = 2621440 + 7, u = new Uint8Array(N); for (var i = 0; i < N; i++) u[i] = (i * 31 + (i >> 8)) & 255;
      return within(td.files.outPick('tpd-selftest-render.wav', ''), 5000).then(function (p) {
        if (p === '__timeout__' || typeof p !== 'string' || !p) { res.ok = false; res.failed.push('thunder:out-write (no temp path from out-pick: ' + p + ')'); return; }
        return within(td.files.outWrite(p, u.buffer), 20000).then(function (r) {
          if (r === '__timeout__') { res.ok = false; res.failed.push('thunder:out-write'); return; }
          if (!r || !r.ok || r.bytes !== N) { res.ok = false; res.failed.push('thunder:out-write wrote ' + JSON.stringify(r)); return; }
          return within(td.files.outWrite('/nonexistent-dir/x.wav', new ArrayBuffer(4)), 5000).then(function (r2) {
            if (r2 === '__timeout__' || !r2 || !r2.error) { res.ok = false; res.failed.push('thunder:out-write accepted a path nobody picked'); } else res.answered.push('thunder:out-write');
          });
        });
      }, function (e) { res.ok = false; res.failed.push('thunder:out-write threw: ' + e); });
    });
    /* THE SONG-FILE ROUND TRIP (overnight 1 Dec; the owner's gate: every build opens the same song files). Each bundled song, the page's own Save text (projText(), when the page has it) and a hard text go
       Save as -> Open -> Save -> Open through the real web view and the shell's file layer, and must come back as the same string (res.roundTrip lists each). The selftest's Save dialog gives a temp file. */
    chain = chain.then(function () {
      res.roundTrip = [];
      var hard = '{"app":"thunder-project","v":1,"song":{"name":"\u00dcber \u6771\u4eac \ud83e\udd41 \\\\ \\" \u2028\u2029","notes":"a\\r\\nb"}}\r\n';
      var items = [['sounds/ELECTRO.thunder', null, true], ['sounds/BETA-TESTING-ELECTRO.thunder', null, true], ['hard-text', hard, false]];
      try { if (typeof projText === 'function') items.push(['page projText()', String(projText()), true]); } catch (e) { res.roundTrip.push({ name: 'page projText()', ok: false, why: 'projText threw: ' + e }); res.ok = false; res.failed.push('round trip: projText threw'); }
      var c2 = Promise.resolve();
      items.forEach(function (it, idx) {
        c2 = c2.then(function () {
          var name = it[0], rec = { name: name, ok: false };
          res.roundTrip.push(rec);
          var get = it[1] != null ? Promise.resolve(it[1]) : fetch(name).then(function (r) { if (!r.ok) throw new Error('HTTP ' + r.status); return r.text(); });
          var text = null, path = null;
          var fail = function (why) { rec.why = String(why); res.ok = false; res.failed.push('round trip of ' + name + ': ' + rec.why); };
          return within(get, 15000).then(function (t) {
            if (t === '__timeout__') throw new Error('fetch timed out');
            text = t; rec.chars = t.length;
            return within(td.files.saveAs('tpd-selftest-rt-' + idx + '.thunder', text, ''), 20000);
          }).then(function (r) {
            if (r === '__timeout__' || !r || !r.ok || !r.path) throw new Error('save as: ' + JSON.stringify(r));
            path = r.path; return within(td.files.read(path), 20000);
          }).then(function (r) {
            if (r === '__timeout__' || !r || r.text == null) throw new Error('open: ' + (r === '__timeout__' ? 'timed out' : JSON.stringify(r && r.error)));
            if (r.text !== text) throw new Error('open gave a different text (' + r.text.length + ' chars, not ' + text.length + ')');
            if (it[2]) { var j = JSON.parse(r.text); if (!j || (!j.song && j.app !== 'thunder-song')) throw new Error('not a project after the round trip'); }
            return within(td.files.save(path, r.text), 20000);
          }).then(function (r) {
            if (r === '__timeout__' || !r || !r.ok) throw new Error('save: ' + JSON.stringify(r));
            return within(td.files.read(path), 20000);
          }).then(function (r) {
            if (r === '__timeout__' || !r || r.text !== text) throw new Error('second open gave a different text');
            rec.ok = true;
          }).then(null, fail);
        });
      });
      return c2;
    });
    jobs.forEach(function (j) { chain = chain.then(function () { return within(j[1](), 5000).then(function (v) { chk(j[0], v); }, function () { chk(j[0], null); }); }); });
    return chain.then(function () {
      /* the five send channels have no reply: they must not throw */
      try { td.app.ready(); td.app.closeAck(); td.app.playing(false); td.app.closeReply(false); res.answered.push('thunder:page-ready', 'thunder:close-ack', 'thunder:playing', 'thunder:close-reply'); } catch (e) { res.ok = false; res.failed.push('send channels: ' + e); }
      res.answered.push('thunder:reload');   /* not sent here: it would reload the window mid-test; the C++ test (test_desktop_api) covers it */
      res.answered.push('thunder:link-avail');   /* the sendSync one: the bootstrap constants */
      if (typeof td.link.available !== 'boolean') { res.ok = false; res.failed.push('thunder:link-avail'); }
      ['onCloseAsk', 'onOpenPath'].forEach(function (n) { if (typeof td.app[n] !== 'function') { res.ok = false; res.failed.push(n); } });
      ['onState', 'onTime'].forEach(function (n) { if (typeof td.link[n] !== 'function') { res.ok = false; res.failed.push(n); } });
      if (typeof td.updates.on !== 'function') { res.ok = false; res.failed.push('thunder:upd'); }
      res.answered.push('thunder:close-ask', 'thunder:open-path', 'thunder:link-state', 'thunder:link-time', 'thunder:upd', 'thunder:io-port');
      return within(tc.ask({ t: 'hello', v: 1, live: true, app: 'selftest' }, 20000), 25000);
    }).then(function (h) {
      if (h === '__timeout__') { res.ok = false; res.failed.push('core.hello'); } else { res.answered.push('core.hello'); res.hello = { v: h && h.v, err: h && h.err, sr: h && h.sr, host: h && h.host, nativeAudio: !!(h && h.caps && h.caps.nativeAudio) }; if (!(h && (h.v === 1 || h.err))) { res.ok = false; res.failed.push('core.hello reply'); } }
      tc.send({ t: 'meters.want', rate: 10 });
      return within(tc.ask({ t: 'dev.list' }, 3000), 4000);
    }).then(function (d) {
      if (d === '__timeout__') { res.ok = false; res.failed.push('core dev.list (an err reply was expected)'); } else res.answered.push('core.dev.list');
      res.page = { state: document.readyState, title: document.title, bodyChildren: document.body ? document.body.children.length : -1 };
      return res;
    });
  };
})();
