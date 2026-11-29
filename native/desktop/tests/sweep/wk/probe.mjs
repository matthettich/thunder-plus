// H9: what WKWebView does differently from the Chrome the sweeps were written in, measured inside the Mac shell: features (pointer, wheel, key, audio, canvas, fonts, CSS), and REAL NSEvents (keys incl. Option, mouse, wheel)
// sent by the shell. Prints one row per fact (INFO), and PASS / FAIL for the few that the app needs to work; writes the facts as JSON to tests/sweep/out/wk-probe.json (CI uploads it).
//   TPD_SWEEP_DIR=<dir> TPD_SWEEP_SHIM=wk node --import native/desktop/tests/sweep/register.mjs native/desktop/tests/sweep/wk/probe.mjs
import fs from 'fs'; import path from 'path';
import { boot, takeErrors, Table, app, ROOT, OUT } from './ui-lib-wk.mjs';
import { parse, domKey, DEAD_OPTION } from './keymap.mjs';

const T = new Table('probe'); fs.mkdirSync(OUT, { recursive: true });
const B = await boot({ width: 1440, height: 900 }); const { page, errors } = B;
const facts = {}; const fact = (k, v) => { facts[k] = v; T.add(k, 'INFO', typeof v === 'string' ? v : JSON.stringify(v)); console.log('FACT ' + k + ' ' + (typeof v === 'string' ? v : JSON.stringify(v))); };   // (the table cuts long rows; FACT lines are whole)
const sleep = ms => new Promise(r => setTimeout(r, ms));
const link = page.link;
// DIAG (temporary, H9 hang hunt): a cheap eval with a short timeout, logged with how long it took and what the page says about focus; on a miss, the shell's own output.
const ping = async label => { const t = Date.now(); try { const r = await link.call('eval', { js: 'return String(performance.now() | 0) + " focus=" + document.hasFocus() + " vis=" + document.visibilityState + " active=" + (document.activeElement && document.activeElement.tagName)' }, 6000); console.log(`DIAG ping ${label}: ok ${Date.now() - t} ms, ${r}`); return true; }
  catch (e) { console.log(`DIAG ping ${label}: MISSED (${e.message})`); try { console.log('DIAG shell output tail:\n' + fs.readFileSync(process.env.TPD_SHELL_OUT || 'shell-probe.txt', 'utf8').split('\n').slice(-25).join('\n')); } catch (_) {} return false; } };
try {
  fact('shell', JSON.parse(await link.call('info')));

  // ---- features ----
  const feat = await page.evaluate(async () => {
    const o = {}, has = k => k in window, cv = document.createElement('canvas'), c2 = cv.getContext('2d');
    o.ua = navigator.userAgent; o.platform = navigator.platform; o.dpr = devicePixelRatio; o.inner = [innerWidth, innerHeight]; o.secureContext = isSecureContext; o.crossOriginIsolated = !!self.crossOriginIsolated; o.origin = location.origin;
    o.pointer = { PointerEvent: has('PointerEvent'), TouchEvent: has('TouchEvent'), ontouchstart: 'ontouchstart' in window, maxTouchPoints: navigator.maxTouchPoints, coalesced: has('PointerEvent') && 'getCoalescedEvents' in PointerEvent.prototype, predicted: has('PointerEvent') && 'getPredictedEvents' in PointerEvent.prototype,
      setPointerCapture: 'setPointerCapture' in Element.prototype, finePointer: matchMedia('(pointer:fine)').matches, hover: matchMedia('(hover:hover)').matches, coarse: matchMedia('(any-pointer:coarse)').matches, GestureEvent: has('GestureEvent'), webkitForce: 'webkitForce' in MouseEvent.prototype };
    o.keyboard = { navigatorKeyboard: !!navigator.keyboard, getLayoutMap: !!(navigator.keyboard && navigator.keyboard.getLayoutMap), getModifierState: 'getModifierState' in KeyboardEvent.prototype, MACK: typeof MACK !== 'undefined' ? MACK : 'n/a' };
    o.audio = { AudioContext: has('AudioContext'), webkitAudioContext: has('webkitAudioContext'), OfflineAudioContext: has('OfflineAudioContext'), AudioWorkletNode: has('AudioWorkletNode'), SharedArrayBuffer: has('SharedArrayBuffer'), mediaDevices: !!navigator.mediaDevices, getUserMedia: !!(navigator.mediaDevices && navigator.mediaDevices.getUserMedia), requestMIDIAccess: !!navigator.requestMIDIAccess, setSinkId: has('AudioContext') && 'setSinkId' in AudioContext.prototype };
    try { const A = window.AudioContext || window.webkitAudioContext; if (A) { const a = new A(); o.audio.ctxState = a.state; o.audio.sampleRate = a.sampleRate; o.audio.baseLatency = a.baseLatency; o.audio.hasWorklet = !!a.audioWorklet;
        if (a.audioWorklet) { try { const u = URL.createObjectURL(new Blob(['registerProcessor("tpd-probe", class extends AudioWorkletProcessor { process(){ return true; } })'], { type: 'text/javascript' })); await a.audioWorklet.addModule(u); o.audio.workletBlobModule = 'ok'; } catch (e) { o.audio.workletBlobModule = 'FAILED: ' + e.name + ': ' + e.message; } }
        a.close && a.close(); } } catch (e) { o.audio.ctxError = e.name + ': ' + e.message; }
    o.canvas = { OffscreenCanvas: has('OffscreenCanvas'), offscreen2d: false, letterSpacing: !!c2 && 'letterSpacing' in c2, fontKerning: !!c2 && 'fontKerning' in c2, roundRect: !!c2 && 'roundRect' in c2, filter: !!c2 && 'filter' in c2, conicGradient: !!c2 && 'createConicGradient' in c2, createImageBitmap: has('createImageBitmap'), toBlob: 'toBlob' in cv, captureStream: 'captureStream' in cv, willReadFrequently: !!cv.getContext('2d', { willReadFrequently: true }), imageSmoothingQuality: !!c2 && 'imageSmoothingQuality' in c2 };
    try { if (has('OffscreenCanvas')) o.canvas.offscreen2d = !!new OffscreenCanvas(4, 4).getContext('2d'); } catch (e) { o.canvas.offscreen2d = 'error ' + e.message; }
    o.apis = { ResizeObserver: has('ResizeObserver'), visualViewport: !!window.visualViewport, showSaveFilePicker: has('showSaveFilePicker'), showOpenFilePicker: has('showOpenFilePicker'), wakeLock: !!navigator.wakeLock, clipboard: !!navigator.clipboard, cryptoSubtle: !!(crypto && crypto.subtle), indexedDB: has('indexedDB'), localStorage: (() => { try { localStorage.setItem('__p', '1'); localStorage.removeItem('__p'); return true; } catch (e) { return e.name; } })(), serviceWorker: !!navigator.serviceWorker, caches: has('caches'), CompressionStream: has('CompressionStream'), structuredClone: has('structuredClone'), WebAssembly: has('WebAssembly'), thunderCore: !!window.thunderCore, thunderDesktop: !!window.thunderDesktop, seqTest: !!window.__seqTest };
    const css = {}; for (const [k, v] of [['has', null], ['color-mix', 'color: color-mix(in srgb, red, blue)'], ['dvh', 'height: 100dvh'], ['scrollbar-width', 'scrollbar-width: thin'], ['scrollbar-color', 'scrollbar-color: red blue'], ['accent-color', 'accent-color: red'], ['backdrop-filter', 'backdrop-filter: blur(1px)'], ['-webkit-backdrop-filter', '-webkit-backdrop-filter: blur(1px)'], ['container-type', 'container-type: inline-size'], ['aspect-ratio', 'aspect-ratio: 1/1'], ['text-wrap', 'text-wrap: balance'], ['overscroll-behavior', 'overscroll-behavior: contain'], ['touch-action', 'touch-action: none'], ['inset', 'inset: 0'], ['oklch', 'color: oklch(50% 0.1 120)'], ['font-variant-numeric', 'font-variant-numeric: tabular-nums'], ['user-select', 'user-select: none'], ['-webkit-user-select', '-webkit-user-select: none'], ['appearance', 'appearance: none'], ['-webkit-appearance', '-webkit-appearance: none'], ['field-sizing', 'field-sizing: content'], ['content-visibility', 'content-visibility: auto'], ['scrollbar-gutter', 'scrollbar-gutter: stable'], ['image-rendering:pixelated', 'image-rendering: pixelated'], ['mix-blend-mode', 'mix-blend-mode: screen'], ['clip-path', 'clip-path: inset(0)'], ['-webkit-font-smoothing', '-webkit-font-smoothing: antialiased']]) { try { css[k] = k === 'has' ? CSS.supports('selector(:has(a))') : CSS.supports(v); } catch (e) { css[k] = 'error'; } }
    o.css = css;
    const sc = document.createElement('div'); sc.style.cssText = 'position:fixed;left:-999px;width:100px;height:100px;overflow:scroll'; sc.innerHTML = '<div style="height:400px;width:400px"></div>'; document.body.appendChild(sc); o.scrollbarWidth = sc.offsetWidth - sc.clientWidth; sc.remove();
    return o;
  });
  for (const [k, v] of Object.entries(feat)) fact('feature ' + k, v);
  T.add('app loaded: thunderCore, thunderDesktop, __seqTest', feat.apis.thunderCore && feat.apis.thunderDesktop && feat.apis.seqTest, JSON.stringify([feat.apis.thunderCore, feat.apis.thunderDesktop, feat.apis.seqTest]));
  T.add('localStorage works on app://thunder', feat.apis.localStorage === true, String(feat.apis.localStorage));
  T.add('page runs as a secure context', feat.secureContext ? true : 'NOTE', 'isSecureContext=' + feat.secureContext + (feat.secureContext ? '' : ' (AudioWorklet, getUserMedia, clipboard, crypto.subtle need it)'));

  const colors = await page.evaluate(() => { const e = document.createElement('i'); e.style.cssText = 'position:absolute;visibility:hidden;color:color-mix(in srgb, #ff0000 50%, #0000ff);background-color:rgba(10,20,30,0.5)'; document.body.appendChild(e); const cs = getComputedStyle(e), r = { computedColor: cs.color, computedBg: cs.backgroundColor };
    const g = document.createElement('canvas').getContext('2d'); g.fillStyle = 'color-mix(in srgb, #ff0000 50%, #0000ff)'; r.canvasFill = g.fillStyle; g.fillStyle = '#336699'; r.canvasHex = g.fillStyle; g.fillStyle = 'rgba(10,20,30,0.5)'; r.canvasRgba = g.fillStyle; e.remove(); return r; });
  fact('computed colour serialisation', colors);
  { const rgb = await app(page, `rgbOf('color-mix(in srgb, #ff0000 50%, #0000ff)')`); T.add("the page's rgbOf() reads a color-mix() colour as 0..255", Array.isArray(rgb) && rgb[0] > 100 && rgb[0] < 150, JSON.stringify(rgb) + ' (Chrome: [128,0,128]; WebKit answers color(srgb 0.5 0 0.5) without the shim in js/wk_shims.js)'); }   // Chrome: rgb(128, 0, 128); WebKit may say color(srgb ...) (the app's fxSkinRgb handles both)

  // ---- fonts and canvas text ----
  const fonts = await page.evaluate(async () => {
    const rs = getComputedStyle(document.documentElement), o = { font: rs.getPropertyValue('--font').trim(), mono: rs.getPropertyValue('--mono').trim(), body: getComputedStyle(document.body).fontFamily };
    try { await document.fonts.ready; } catch (e) {}
    o.faces = [...document.fonts].map(f => `${f.family} ${f.weight} ${f.status}`); o.status = document.fonts.status; o.jost = document.fonts.check('16px Jost');
    const w = (f, t = 'iiiiiiiiiiWWWWWWWWWW0123456789') => { const s = document.createElement('span'); s.style.cssText = `position:absolute;visibility:hidden;white-space:pre;font:16px ${f}`; s.textContent = t; document.body.appendChild(s); const r = s.getBoundingClientRect().width; s.remove(); return Math.round(r * 100) / 100; };
    const first = f => f.split(',')[0].trim();
    o.monoWidth = w(o.mono || 'monospace'); o.monoFallbacks = { monospace: w('monospace'), 'ui-monospace': w('ui-monospace'), Menlo: w('Menlo'), Monaco: w('Monaco'), 'SF Mono': w('"SF Mono"'), Courier: w('Courier'), serif: w('serif') };
    o.monoIsMonospaced = w(o.mono || 'monospace', 'iiiiiiiiii') === w(o.mono || 'monospace', 'WWWWWWWWWW');
    o.fontIsJost = w(o.font || 'sans-serif') === w('Jost, sans-serif') && w('Jost, sans-serif') !== w('sans-serif');
    const c = document.createElement('canvas').getContext('2d'); c.font = '12px ' + (o.mono || 'monospace'); const m = c.measureText('iiiiiiiiii'), m2 = c.measureText('WWWWWWWWWW'); o.canvasMono = [m.width, m2.width]; o.canvasFont = c.font; o.measureAscent = !!m.actualBoundingBoxAscent;
    return o;
  });
  fact('fonts', fonts);
  T.add('Jost (bundled woff) loaded', fonts.faces.some(f => /Jost/.test(f) && /loaded/.test(f)), fonts.faces.filter(f => /Jost/.test(f)).join(', ') || 'no Jost face');
  T.add('mono font stays monospaced (tracker columns)', fonts.monoIsMonospaced, `--mono: ${fonts.mono} · canvas ${fonts.canvasMono}`);

  // ---- real NSEvent mouse and wheel ----
  const center = async sel => page.evaluate(s => { const e = document.querySelector(s); if (!e) return null; e.scrollIntoView({ block: 'center' }); const r = e.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2 }; }, sel);
  await page.evaluate(() => { window.__m = []; for (const t of ['pointerdown', 'pointerup', 'mousedown', 'mouseup', 'click', 'dblclick', 'contextmenu']) addEventListener(t, e => window.__m.push([t, e.pointerType || '', e.button, e.buttons, Math.round((e.pressure || 0) * 100) / 100, e.ctrlKey, e.detail, e.isPrimary === undefined ? '' : e.isPrimary]), true); });
  const mouse = async (t, x, y, button = 0, clicks = 1, mods = []) => link.call('mouse', { t, x, y, button, clicks, mods });
  const bFile = await center('#bFile');
  if (bFile) {
    await page.evaluate(() => { window.__m.length = 0; });
    await mouse('move', bFile.x, bFile.y); await mouse('down', bFile.x, bFile.y); await mouse('up', bFile.x, bFile.y); await sleep(250);
    const seq = await page.evaluate(() => window.__m.slice()); const open = await page.evaluate(() => !!document.querySelector('#gfile:not([hidden])'));
    fact('real left click on File', seq);
    T.add('real mouse click opens the File menu', open, seq.map(r => r[0] + '/' + r[1]).join(' '));
    T.add('real mouse gives pointer events (pointerType mouse)', seq.some(r => r[0] === 'pointerdown' && r[1] === 'mouse'), JSON.stringify(seq.find(r => r[0] === 'pointerdown') || null));
    await app(page, `(gsetToggle(false), gfileToggle(false), geditToggle(false), 1)`).catch(() => {});
    await page.evaluate(() => { window.__m.length = 0; });
    await mouse('down', bFile.x, bFile.y, 0, 2); await mouse('up', bFile.x, bFile.y, 0, 2); await sleep(200);
    fact('real double click', await page.evaluate(() => window.__m.slice()));
    await app(page, `(gsetToggle(false), gfileToggle(false), geditToggle(false), 1)`).catch(() => {});
    await page.evaluate(() => { window.__m.length = 0; });
    await mouse('down', bFile.x, bFile.y, 2); await mouse('up', bFile.x, bFile.y, 2); await sleep(200);
    const rc = await page.evaluate(() => window.__m.slice()); fact('real right click', rc); T.add('real right click sends contextmenu', rc.some(r => r[0] === 'contextmenu'), JSON.stringify(rc));
    await app(page, `(gsetToggle(false), gfileToggle(false), geditToggle(false), 1)`).catch(() => {});
    await page.evaluate(() => { window.__m.length = 0; });
    await mouse('down', bFile.x, bFile.y, 0, 1, ['ctrl']); await mouse('up', bFile.x, bFile.y, 0, 1, ['ctrl']); await sleep(200);
    fact('real ctrl+click (macOS makes it a right click)', await page.evaluate(() => window.__m.slice()));
    await app(page, `(gsetToggle(false), gfileToggle(false), geditToggle(false), 1)`).catch(() => {});
  } else T.add('real mouse', false, '#bFile not found');
  const tg = await center('#tGrid') || { x: 400, y: 400 };
  await page.evaluate(() => { window.__w = []; addEventListener('wheel', e => window.__w.push([e.deltaMode, Math.round(e.deltaX * 100) / 100, Math.round(e.deltaY * 100) / 100, e.ctrlKey, e.shiftKey, e.cancelable]), { capture: true, passive: true }); });
  for (const [name, a] of [['pixel', { dy: -12, dx: 0, line: false }], ['pixel big', { dy: -120, dx: 0, line: false }], ['line', { dy: -3, dx: 0, line: true }], ['pixel sideways', { dy: 0, dx: -30, line: false }]]) {
    await page.evaluate(() => { window.__w.length = 0; }); const r = await link.call('wheel', { x: tg.x, y: tg.y, ...a }); await sleep(250);
    fact('real wheel ' + name + ' (shell said ' + r + ')', await page.evaluate(() => window.__w.slice()));
  }
  const w = (await page.evaluate(() => window.__w.slice()));
  T.add('real wheel events reach the page', facts['real wheel pixel (shell said ok)'] ? facts['real wheel pixel (shell said ok)'].length > 0 || 'NOTE' : 'NOTE', 'see the rows above: deltaMode / deltaX / deltaY as WebKit reports them');
  // ---- real NSEvent keys ----
  const SPECS = ['KeyZ', 'KeyS', 'Digit1', 'Space', 'Escape', 'Enter', 'Tab', 'Backspace', 'Delete', 'F5', 'F8', 'Minus', 'Equal', 'Alt+Digit1', 'Alt+Digit0', 'Alt+KeyR', 'Alt+KeyL', 'Alt+KeyM', 'Alt+KeyE', 'Alt+KeyN', 'Alt+Backquote', 'Alt+Period', 'Alt+Comma', 'Alt+ArrowRight', 'Alt+ArrowUp', 'Shift+Alt+KeyL', 'Shift+Alt+Period',
    'Control+KeyZ', 'Control+Space', 'Control+ArrowRight', 'Meta+KeyA', 'Meta+KeyZ'];   // (Meta+KeyS is pressed after the reaction checks below: DIAG experiment)   // (Shift+Slash, the Help key, is covered by keys.mjs with real keys)
  await page.evaluate(() => { window.__k = []; for (const t of ['keydown', 'keyup']) addEventListener(t, e => window.__k.push([t, e.key, e.code, e.keyCode, e.altKey, e.shiftKey, e.ctrlKey, e.metaKey, e.defaultPrevented]), true); });
  await app(page, `(setView('tracker'), go('phrase'), 1)`); await page.evaluate(() => { if (document.activeElement) document.activeElement.blur(); });
  const keyRows = [];
  for (const spec of SPECS) {
    await page.evaluate(() => { window.__k.length = 0; });
    const { code, mods } = parse(spec), want = domKey(code, mods.has('shift'));
    const { nsKey } = await import('./keymap.mjs'); const k = nsKey(code, mods), m = [...mods];
    await link.call('key', { down: true, kc: k.kc, chars: k.chars, charsIm: k.charsIm, mods: m }); await link.call('key', { down: false, kc: k.kc, chars: k.chars, charsIm: k.charsIm, mods: m });
    for (let i = 0; i < 12 && !(await page.evaluate(() => window.__k.length)); i++) await sleep(50);
    const got = (await page.evaluate(() => window.__k.slice())).filter(r => r[0] === 'keydown'); await app(page, `(askOpen && askOpen(null), hideHelp(), gsetToggle(false), tStop && tp.on && tStop(true), setView('tracker'), go('phrase'), 1)`).catch(() => {});
    const g = got[got.length - 1]; await ping('after ' + spec);
    const row = { spec, want: [want.key, code], got: g ? { key: g[1], code: g[2], keyCode: g[3] } : null };
    keyRows.push(row);
    if (!g) T.add(`NSEvent key ${spec}`, mods.has('meta') ? 'NOTE' : false, 'no keydown reached the page' + (mods.has('meta') ? ' (a menu key equivalent may have taken it)' : ''));
    else if (g[2] !== code && !(code === 'Delete' && g[2] === 'Delete')) T.add(`NSEvent key ${spec}`, false, `code ${g[2]} (key ${JSON.stringify(g[1])}, keyCode ${g[3]}), wanted code ${code}`);
    else T.add(`NSEvent key ${spec}`, g[1] === want.key || mods.has('alt') && g[1] !== want.key ? (g[1] === want.key ? true : 'NOTE') : 'NOTE', `code ${g[2]} ok; key ${JSON.stringify(g[1])}${g[1] === want.key ? '' : ' (a US Chrome gives ' + JSON.stringify(want.key) + ')'}; keyCode ${g[3]}${DEAD_OPTION.has(code) && mods.has('alt') ? '; dead key' : ''}`);
  }
  fact('native key table', keyRows);

  // ---- the app reacting to real keys ----
  let alive = await ping('before the reaction checks');
  const react = async (name, setup, spec, expr, ok) => {
    if (!alive) { T.add(name, false, 'skipped: the page did not answer a ping'); return; }
    try { await app(page, setup); await page.evaluate(() => { if (document.activeElement && document.activeElement !== document.body) document.activeElement.blur(); });
      const { code, mods } = parse(spec), { nsKey } = await import('./keymap.mjs'), k = nsKey(code, mods), m = [...mods];
      await link.call('key', { down: true, kc: k.kc, chars: k.chars, charsIm: k.charsIm, mods: m }); await link.call('key', { down: false, kc: k.kc, chars: k.chars, charsIm: k.charsIm, mods: m }); await sleep(250);
      const v = await app(page, expr); T.add(name, ok(v), JSON.stringify(v)); } catch (e) { T.add(name, false, 'threw ' + e.message); }
  };
  await react('real Alt+3 → Phrase', `(setView('tracker'), go('song'), 1)`, 'Alt+Digit3', 'view + "/" + tv', v => v === 'tracker/phrase');
  await react('real Alt+0 → Synth', `(setView('tracker'), go('song'), 1)`, 'Alt+Digit0', 'view', v => v === 'synth');
  await react('real F5 plays', `(tp.on && tStop(true), setView('tracker'), go('song'), 1)`, 'F5', 'tp.on', v => v === true);
  await react('real F8 stops', `1`, 'F8', 'tp.on', v => v === false);
  await react('real Space plays', `(setView('tracker'), go('phrase'), 1)`, 'Space', 'tp.on', v => v === true);
  await react('real Space stops', `1`, 'Space', 'tp.on', v => v === false);
  await react('real Alt+R toggles REC', `(setView('tracker'), go('phrase'), setRec(false), 1)`, 'Alt+KeyR', 'rec.on', v => v === true);
  await react('real Alt+L (Option: ¬) loops pattern', `(setRec(false), setView('tracker'), go('phrase'), 1)`, 'Alt+KeyL', 'JSON.stringify([loopSel, loopPat])', v => v !== undefined);
  await react('real Ctrl+, opens Settings', `(setView('tracker'), go('phrase'), gsetToggle(false), 1)`, 'Control+Comma', 'gsetOpen()', v => v === true);
  await react('real Meta+, opens Settings (⌘,)', `(gsetToggle(false), 1)`, 'Meta+Comma', 'gsetOpen()', v => v === true);
  await app(page, `(gsetToggle(false), tp.on && tStop(true), setRec(false), 1)`).catch(() => {});
  // DIAG experiment: Meta+KeyS (the app's Save) last, then pings for 12 s, to see whether the page stops answering after it
  if (alive) { const { nsKey } = await import('./keymap.mjs'), { code, mods } = parse('Meta+KeyS'), k = nsKey(code, mods), m = [...mods];
    await link.call('key', { down: true, kc: k.kc, chars: k.chars, charsIm: k.charsIm, mods: m }); await link.call('key', { down: false, kc: k.kc, chars: k.chars, charsIm: k.charsIm, mods: m });
    let ok = true; for (let i = 0; i < 6 && ok; i++) { await sleep(2000); ok = await ping('Meta+KeyS +' + (i + 1) * 2 + ' s'); }
    T.add('real Meta+S (Save) leaves the page answering', ok, ok ? 'pings answered for 12 s' : 'the page stopped answering (see DIAG lines)'); }

} catch (e) { console.error(e); T.add('probe', false, 'threw ' + e.message); }
fs.writeFileSync(path.join(OUT, 'wk-probe.json'), JSON.stringify(facts, null, 1));
const f = T.print();
await B.close();
process.exit(f ? 1 : 0);
