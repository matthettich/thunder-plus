// The Mac shell's WKWebView shims (native/desktop/js/wk_shims.js), shim 2: the first worklet module of an AudioContext never registers while the context runs (the 27 Dec / 30 Dec WebKit freeze).
// Runs the shim in a pretend window (node:vm) whose AudioContext records its state at each registration. Run: node native/desktop/tests/test_wk_shims.mjs
import fs from 'node:fs'; import vm from 'node:vm'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const here = path.dirname(fileURLToPath(import.meta.url));
const src = fs.readFileSync(path.join(here, '..', 'js', 'wk_shims.js'), 'utf8');
let fails = 0; const ok = (c, m) => { if (!c) { fails++; console.log('FAIL ' + m); } else console.log('ok   ' + m); };
const tick = (ms = 0) => new Promise(r => setTimeout(r, ms));

function makeWindow() {
  const log = [];
  class AudioWorklet { constructor(ac) { this._ac = ac; } addModule(url) { const ac = this._ac; return tick(url === 'slow' ? 80 : 20).then(() => { log.push({ url, state: ac.state }); if (url === 'bad') throw new Error('bad module'); }); } }
  class BaseAudioContext {
    constructor() { this.state = 'suspended'; this._w = new AudioWorklet(this); }
    get audioWorklet() { return this._w; }
    resume() { if (this.hang) return new Promise(() => {}); return tick(5).then(() => { if (this.state !== 'closed') this.state = 'running'; }); }
  }
  class AudioContext extends BaseAudioContext { suspend() { return tick(5).then(() => { if (this.state !== 'closed') this.state = 'suspended'; }); } }
  class OfflineAudioContext extends BaseAudioContext {}
  const win = { AudioContext, OfflineAudioContext, AudioWorklet, document: { createElement: () => ({ getContext: () => null }) }, Promise, WeakMap, Object, setTimeout };
  win.window = win;
  vm.createContext(win); vm.runInContext(src, win);
  return { win, log };
}

{ // the page's own order: new context (suspended), addModule, resume() at once
  const { win, log } = makeWindow(); const ac = new win.AudioContext();
  const m = ac.audioWorklet.addModule('master'); const r = ac.resume();
  await Promise.all([m, r]);
  ok(log.length === 1 && log[0].state === 'suspended', 'the first module registers while the context is suspended (' + JSON.stringify(log) + ')');
  ok(ac.state === 'running', 'the resume asked meanwhile is done once the module is in (state ' + ac.state + ')');
  await ac.audioWorklet.addModule('later');
  ok(log[1].state === 'running', 'a later module passes straight through (no gap)');
}
{ // a context that is already running when its first module comes
  const { win, log } = makeWindow(); const ac = new win.AudioContext(); await ac.resume();
  await ac.audioWorklet.addModule('first');
  ok(log[0].state === 'suspended', 'a running context is suspended for its first module');
  ok(ac.state === 'running', 'and runs again afterwards');
}
{ // a suspend() asked while the module loads wins over an earlier resume()
  const { win, log } = makeWindow(); const ac = new win.AudioContext();
  const m = ac.audioWorklet.addModule('m'); const r = ac.resume(); const s = ac.suspend();
  await Promise.all([m, r, s]);
  ok(ac.state === 'suspended', 'a suspend asked meanwhile cancels the held resume');
}
{ // two modules at once, the first one fails: the second still registers suspended, the resume still happens, the failure still reaches the page
  const { win, log } = makeWindow(); const ac = new win.AudioContext();
  const a = ac.audioWorklet.addModule('bad').then(() => 'resolved', e => 'rejected'); const b = ac.audioWorklet.addModule('b'); const r = ac.resume();
  const [ra] = await Promise.all([a, b, r]);
  ok(ra === 'rejected', 'a failed module still rejects');
  ok(log.every(x => x.state === 'suspended'), 'both held modules register suspended');
  ok(ac.state === 'running', 'the context runs after both settled');
}
{ // no resume asked: the context stays as the page left it
  const { win } = makeWindow(); const ac = new win.AudioContext();
  await ac.audioWorklet.addModule('m');
  ok(ac.state === 'suspended', 'without a resume the context stays suspended');
}
{ // an OfflineAudioContext is not touched
  const { win, log } = makeWindow(); const oc = new win.OfflineAudioContext();
  await oc.resume(); await oc.audioWorklet.addModule('off');
  ok(log[0].state === 'running', 'an offline context passes straight through');
}
{ // two modules settling at different times: no resume until the second has settled
  const { win, log } = makeWindow(); const ac = new win.AudioContext();
  const a = ac.audioWorklet.addModule('fast'); const b = ac.audioWorklet.addModule('slow'); const r = ac.resume();
  await a; await tick(10);
  ok(ac.state === 'suspended', 'after only the first module settled the context is still suspended');
  await Promise.all([b, r]);
  ok(log.length === 2 && log.every(x => x.state === 'suspended'), 'both registered suspended'); ok(ac.state === 'running', 'and the context runs once the second settled');
}
{ // WebKit keeps the resume pending: the module promise still settles (within 1.5 s)
  const { win } = makeWindow(); const ac = new win.AudioContext(); ac.hang = true;
  const m = ac.audioWorklet.addModule('m'); ac.resume(); const t0 = Date.now();
  const got = await Promise.race([m.then(() => 'settled'), tick(2500).then(() => 'hung')]);
  ok(got === 'settled' && Date.now() - t0 < 2200, 'a module promise does not hang on a resume that never settles (' + got + ', ' + (Date.now() - t0) + ' ms)');
}
console.log(fails ? fails + ' FAIL' : 'all passed'); process.exit(fails ? 1 : 0);
