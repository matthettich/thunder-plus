// HAND-PLAYED SOUND IN THE PLAYBACK REPORT (24 Dec): the Synth page's Play, the recorder's input, a take's peak and Reset audio engine each leave a line that says where a sound was lost.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path'), http = require('http');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i > 0 && j > i, 'moved: ' + a); return src.slice(i, j); };
const sb = vm.createContext({ Math, console });
vm.runInContext(cut('const sndDb = ', 'const sndPath = ') + '\nthis.api = {sndDb, sndPk, sndVerdict};', sb);
const { sndDb, sndPk, sndVerdict } = sb.api;

test('levels: dB, silence, and a bad sample is never read as silence', () => {
  assert.equal(sndDb(1), '0.0 dB'); assert.equal(sndDb(0), 'silent'); assert.equal(sndDb(NaN), 'NOT A NUMBER'); assert.equal(sndDb(Infinity), 'INFINITE');
  assert.equal(sndPk([0.1, -0.5, 0.2], 3), 0.5); assert.ok(Number.isNaN(sndPk([0.1, NaN, 0.2], 3)));
});
test('the verdict names the place the sound was lost', () => {
  const ok = { ren: 0.5, pad: 0.5, out: 0.45, gain: 0.9, clock: 0.5 }, v = o => sndVerdict(Object.assign({}, ok, o));
  assert.equal(v({}), ''); assert.match(v({ clock: 0 }), /CLOCK/); assert.match(v({ ren: 0 }), /pad itself/); assert.match(v({ pad: 0 }), /BUS/);
  assert.match(v({ gain: 0, out: 0 }), /MASTER IS DOWN/); assert.match(v({ out: 0 }), /limiter/); assert.match(v({ out: NaN }), /BAD/);
});
test('the probe makes no audio node and the limiter reports a dead worklet', () => {
  const p = cut('function sndProbe(i){', 'function sndInput(){');
  assert.doesNotMatch(p, /create[A-Z]|new AudioWorkletNode|\.connect\(/);
  assert.match(cut('function safeLim(', '\nfunction resetAudio'), /wk\.onprocessorerror = /);
});

const PW = process.env.PLAYWRIGHT;
test('in a browser: a good play, a dead limiter, a lowered master, an input and a take', { skip: process.env.TP_BROWSER_TESTS !== '1' || !PW ? 'TP_BROWSER_TESTS=1 and PLAYWRIGHT=<playwright index> to run' : false, timeout: 120000 }, async () => {
  const { chromium } = await import(PW), root = path.resolve(__dirname, '..');
  const T = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.wasm': 'application/wasm', '.css': 'text/css' };
  const srv = http.createServer((q, r) => { const f = path.join(root, decodeURIComponent(new URL(q.url, 'http://x').pathname)); if (!f.startsWith(root) || !fs.existsSync(f) || !fs.statSync(f).isFile()){ r.writeHead(404); return r.end(); }
    let b = fs.readFileSync(f); if (f.endsWith('index.html') && path.dirname(f) === root) b = b.toString().replace(/^const BUILD = (\d+);/m, 'const BUILD = $1; window.__ev = s => eval(s);');   // (the page's names are inside its own scope)
    r.writeHead(200, { 'content-type': T[path.extname(f)] || 'application/octet-stream' }); r.end(b); });
  await new Promise(r => srv.listen(0, '127.0.0.1', r));
  const b = await chromium.launch({ executablePath: ['/usr/bin/google-chrome'].find(f => fs.existsSync(f)), args: ['--autoplay-policy=no-user-gesture-required', '--use-fake-ui-for-media-stream', '--use-fake-device-for-media-stream'] });
  try {
    const p = await b.newPage(); await p.goto(`http://127.0.0.1:${srv.address().port}/index.html`); await p.waitForFunction(() => window.__ev);
    const ev = s => p.evaluate(x => window.__ev(x), s);
    await ev('(async()=>{rtInit(); padOut(); for (let k = 0; k < 100 && padBus.lim._st !== "worklet"; k++) await new Promise(r => setTimeout(r, 100));})()');
    const go = async pre => ev(`(async()=>{${pre}; await new Promise(r => setTimeout(r, 1500)); const n = PB.log.length; document.getElementById('vPlay').click(); for (let k = 0; k < 100; k++){ await new Promise(r => setTimeout(r, 50)); const l = PB.log.slice(n).find(x => /Synth page Play/.test(x)); if (l) return l; } return 'none';})()`);
    let l = await go(''); assert.match(l, /limiter worklet · /); assert.doesNotMatch(l, /LOST|DOWN|CLOCK DID|BAD|REACH/, l);
    l = await go("master.gain.value = 0; aset.vol = 0"); assert.match(l, /THE MASTER IS DOWN/, l);
    await ev('aset.vol = 90; resetAudio(true)'); assert.match(await ev('PB.log.join("\\n")'), /Reset audio engine \(by the app\) · before: limiter worklet · master gain 0\.000/);
    // a limiter that has gone silent: its worklet node is told to end, as a dead processor would
    await ev('(async()=>{const P = MessagePort.prototype, o = P.postMessage; window.__ports = []; P.postMessage = function(m){ window.__ports.push(this); return o.apply(this, arguments); }; })()');
    await ev('(async()=>{padOut(); for (let k = 0; k < 100 && padBus.lim._st !== "worklet"; k++) await new Promise(r => setTimeout(r, 100)); padBus.lim._look(3); window.__ports.at(-1).postMessage({dispose:true}); await new Promise(r => setTimeout(r, 200));})()');
    l = await go(''); assert.match(l, /LOST BETWEEN THE PAD BUS AND THE MASTER/, l);
    const rec = await ev(`(async()=>{rcdSet.mode = 'free'; await rcdOpen(); await rcdStart(); await new Promise(r => setTimeout(r, 1500)); rcdStop(); for (let k = 0; k < 50 && !RCD.take; k++) await new Promise(r => setTimeout(r, 100)); rcdClose(); return PB.log.join('\\n');})()`);
    assert.match(rec, /input open: browser · .*echoCancellation false/); assert.match(rec, /take: peak -?[\d.]+ dB · /);
  } finally { await b.close(); srv.close(); }
});
