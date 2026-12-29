// Audit N4: a WebView renderer death must not take the app (and its sound) with it: the shell stops the run, drops the dead WebView, builds a new one and reloads the page, once per 10 s.
// Source-level (there is no Android here); the reload rule itself is also JVM-tested (ShellPolicyTest.kt).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const fs = require('fs'), path = require('path');
const dir = 'native/android/app/src/main/java/app/thunderplus/nativetest/';
// a copy of the web app alone (the wasm parity run tests one) has no native/ folder: nothing to read there
const here = fs.existsSync(path.join(__dirname, '..', dir, 'MainActivity.kt')), opt = { skip: !here && 'no native/ folder in this tree' };
const rd = f => here ? H.read(dir + f) : '';
const main = rd('MainActivity.kt'), live = rd('LiveBridge.kt'), policy = rd('ShellPolicy.kt');
const fn = (src, head) => { const i = src.indexOf(head); assert.ok(i >= 0, 'missing: ' + head); return src.slice(i, src.indexOf('\n    }\n', i)); };

test('the WebViewClient handles a dead renderer and keeps the app alive', opt, () => {
  assert.match(main, /override fun onRenderProcessGone\(view: WebView, detail: RenderProcessGoneDetail\): Boolean \{[^\n]*rendererGone\(view[^\n]*return true/);
});
test('the run is ended, the dead WebView destroyed, and a new Activity builds a new one (or an error shows)', opt, () => {
  const body = fn(main, 'private fun rendererGone(');
  const at = s => { const i = body.indexOf(s); assert.ok(i >= 0, 'missing: ' + s); return i; };
  at('LiveBridge.pageLost()'); at('bridge.close()'); at('fold.stop()');
  assert.ok(at('root.removeView(view)') < at('view.destroy()'));
  assert.ok(at('view.destroy()') < at('recreate()'));
  assert.match(body, /if \(rendererDeaths\.reload\(SystemClock\.elapsedRealtime\(\)\)\) recreate\(\) else showPageError\(\)/);
  assert.match(main, /companion object \{[^}]*RendererDeaths\(10_000L\)/, 'the memory of the last death outlives the Activity');
  assert.match(policy, /class RendererDeaths\(/);
});
test('nothing touches the destroyed WebView afterwards', opt, () => {
  assert.match(main, /if \(!webGone\) webView\.destroy\(\)/);
  assert.match(main, /ShellPolicy\.back\(!webGone && webView\.canGoBack\(\)\)/);
  assert.match(main, /if \(!webGone\) webView\.loadUrl\(base \+ page\)/);
});
test('the native side stops the transport, the dry notes, the clips and the input', opt, () => {
  const body = fn(live, 'fun pageLost()');
  for (const s of ['exec.execute', 'LiveEngine.stop()', 'LiveNative.nativeNoteOffDry(0xFFFFFFFFL, true, BridgeTranslator.NOW)', 'LiveNative.nativePlayerClose(-1)', 'RecInput.closeAll()']) assert.ok(body.includes(s), 'missing: ' + s);
});
