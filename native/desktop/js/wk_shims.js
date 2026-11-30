/* H9: small, feature-checked page shims for the Mac shell's WKWebView, injected at document start in the main frame next to desktop_bridge.js (native/desktop/mac/main_mac.mm). Each one tests for the difference first and does
   nothing where it is absent, so the page's own files stay untouched (docs/port/H9-NOTES.md lists every difference found, fixed or not). ES5 on purpose.
   1. Canvas colour read-back. A CSS colour that is not plain sRGB-with-integers (color-mix(), oklch(), ...) is read back by WebKit as `color(srgb 0.5 0 0.5)`; Chrome reads back `rgb(128, 0, 128)`. The page's rgbOf() (the Synth page's
      spectrogram / scope colours) takes the first three numbers as 0..255 and would paint those colours black. So `fillStyle`, `strokeStyle` and `shadowColor` of a 2D context answer rgb() / rgba() when WebKit would answer color(srgb ...). */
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
