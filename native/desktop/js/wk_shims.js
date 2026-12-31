/* H9: small, feature-checked page shims for the Mac shell's WKWebView, injected at document start in the main frame next to desktop_bridge.js (native/desktop/mac/main_mac.mm). Each one tests for the difference first and does
   nothing where it is absent, so the page's own files stay untouched (docs/port/H9-NOTES.md lists every difference found, fixed or not). ES5 on purpose.
   1. Canvas colour read-back. A CSS colour that is not plain sRGB-with-integers (color-mix(), oklch(), ...) is read back by WebKit as `color(srgb 0.5 0 0.5)`; Chrome reads back `rgb(128, 0, 128)`. The page's rgbOf() (the Synth page's
      spectrogram / scope colours) takes the first three numbers as 0..255 and would paint those colours black. So `fillStyle`, `strokeStyle` and `shadowColor` of a 2D context answer rgb() / rgba() when WebKit would answer color(srgb ...).
   2. The first worklet module of an AudioContext never registers while that context runs (owner, 30 Dec: the Mac app froze on its first open; HANDOVER "Mac app: a rare freeze inside WebKit's audio").
      The CI hang samples of 27 Dec: the page's main thread in AudioWorkletGlobalScope::registerProcessor -> DefaultAudioDestinationNode::restartRendering -> SharedAudioDestination::stop ->
      AudioDestinationResampler::stop, waiting on a lock forever. The page makes its context (WebKit starts it `suspended`), calls addModule (the master worklet) and resume() at once, so the module registers
      while the context starts. Here, until the context's first module has settled (loaded or failed), the context is kept suspended: a running one is suspended first, a resume() asked meanwhile waits and is
      done when the modules have settled (its promise settles then), a suspend() asked meanwhile cancels that. Later modules pass straight through (no gap in the sound). Realtime AudioContexts only. */
(function () {
  'use strict';
  try {
    var Ctx = window.CanvasRenderingContext2D; if (!Ctx || !Ctx.prototype) return;
    var probe = document.createElement('canvas').getContext('2d'); if (!probe) return;
    probe.fillStyle = 'color-mix(in srgb, #ff0000 50%, #0000ff)';
    if (!/^color\(srgb /.test(String(probe.fillStyle))) return;                                     /* feature check: this engine already answers rgb() */
    var re = /^color\(srgb ([-\d.e]+) ([-\d.e]+) ([-\d.e]+)(?: \/ ([-\d.e]+))?\)$/;
    var fix = function (v) {
      if (typeof v !== 'string') return v;                                                           /* a CanvasGradient / CanvasPattern */
      var m = re.exec(v); if (!m) return v;
      var c = function (i) { return Math.round(Math.max(0, Math.min(1, +m[i])) * 255); };
      return m[4] !== undefined && +m[4] < 1 ? 'rgba(' + c(1) + ', ' + c(2) + ', ' + c(3) + ', ' + m[4] + ')' : 'rgb(' + c(1) + ', ' + c(2) + ', ' + c(3) + ')';
    };
    ['fillStyle', 'strokeStyle', 'shadowColor'].forEach(function (p) {
      var d = Object.getOwnPropertyDescriptor(Ctx.prototype, p); if (!d || !d.get || !d.set) return;
      Object.defineProperty(Ctx.prototype, p, { configurable: true, enumerable: d.enumerable, get: function () { return fix(d.get.call(this)); }, set: function (v) { d.set.call(this, v); } });
    });
  } catch (e) { /* a shim must never stop the page */ }
})();
(function () {
  'use strict';
  try {
    var AC = window.AudioContext, AW = window.AudioWorklet;
    if (!AC || !AC.prototype || !AW || !AW.prototype || typeof AW.prototype.addModule !== 'function') return;   /* feature check: no worklets, nothing to do */
    var own = function (o, k) { for (; o; o = Object.getPrototypeOf(o)) { var d = Object.getOwnPropertyDescriptor(o, k); if (d) return d; } return null; };
    var dW = own(AC.prototype, 'audioWorklet'), dS = own(AC.prototype, 'suspend'), dR = own(AC.prototype, 'resume');
    if (!dW || !dW.get || !dS || typeof dS.value !== 'function' || !dR || typeof dR.value !== 'function') return;
    var add = AW.prototype.addModule, sus = dS.value, res = dR.value;
    var ctxOf = new WeakMap(), st = new WeakMap();
    var S = function (ac) { var s = st.get(ac); if (!s) st.set(ac, s = { n: 0, settled: false, pre: null, want: false, waiters: [] }); return s; };
    Object.defineProperty(AC.prototype, 'audioWorklet', { configurable: true, enumerable: dW.enumerable, get: function () {
      var w = dW.get.call(this); try { if (w && this instanceof AC) ctxOf.set(w, this); } catch (e) {} return w;
    } });
    var finish = function (ac, s) {   /* the last held module settled: the context's first module is in, the held resume (if any) runs now */
      s.settled = true; s.pre = null; var ws = s.waiters, want = s.want; s.waiters = []; s.want = false;
      var p = want && ac.state === 'suspended' ? res.call(ac) : Promise.resolve();
      return p.then(function () { ws.forEach(function (w) { w[0](); }); }, function (e) { ws.forEach(function (w) { w[1](e); }); });
    };
    AW.prototype.addModule = function () {
      var ac = ctxOf.get(this), self = this, args = arguments;
      if (!ac) return add.apply(this, args);
      var s = S(ac);
      if (s.settled) return add.apply(this, args);
      if (s.n++ === 0) { if (ac.state === 'running') { s.want = true; s.pre = sus.call(ac).then(null, function () {}); } else s.pre = Promise.resolve(); }
      /* the last module waits for the held resume, so nothing else registers while the context starts, but never longer than 1.5 s: WebKit can keep a resume pending (an interruption, a playback block),
         and a module promise must not hang on it (CodeRabbit on #1114) */
      var end = function () { if (--s.n !== 0) return Promise.resolve(); var f = finish(ac, s).then(null, function () {}); return typeof setTimeout === 'function' ? Promise.race([f, new Promise(function (ok) { setTimeout(ok, 1500); })]) : f; };
      return s.pre.then(function () { return add.apply(self, args); }).then(function (v) { return end().then(function () { return v; }); }, function (e) { return end().then(function () { throw e; }); });
    };
    Object.defineProperty(AC.prototype, 'resume', { configurable: true, enumerable: dR.enumerable, writable: true, value: function () {
      var s = st.get(this);
      if (!s || s.n === 0) return res.apply(this, arguments);
      s.want = true; return new Promise(function (ok, no) { s.waiters.push([ok, no]); });
    } });
    Object.defineProperty(AC.prototype, 'suspend', { configurable: true, enumerable: dS.enumerable, writable: true, value: function () {
      var s = st.get(this); if (s && s.n > 0) s.want = false;
      return sus.apply(this, arguments);
    } });
  } catch (e) { /* a shim must never stop the page */ }
})();
