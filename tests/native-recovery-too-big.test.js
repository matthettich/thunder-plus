// Audit N5: a project over RCV_MAX was silently left out of the recovery copy, and the older, smaller copy stayed on the shell's disk to be offered as current.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

function rig() {
  let now = 1000, id = 0; const T = new Map(), sent = [], asked = [], toasts = [], handlers = {};
  const sb = { Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date,
    setTimeout: (fn, ms) => { T.set(++id, { fn, at: now + Math.max(0, ms | 0) }); return id; }, clearTimeout: k => T.delete(k),
    setInterval: (fn, ms) => { T.set(++id, { fn, at: now + ms, every: Math.max(1, ms | 0) }); return id; }, clearInterval: k => T.delete(k) };
  sb.window = sb;
  sb.thunderCore = { host: 'android', send: m => sent.push(m), on: (t, fn) => (handlers[t] = handlers[t] || []).push(fn), off: () => {},
    ask: m => { asked.push(m); return Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true, recoveryPut: true }, sr: 48000, host: 'android' } : { t: 'reply', ok: true, reasons: [], warn: [] }); } };
  vm.createContext(sb); vm.runInContext(CLIENT, sb);
  const r = { sent, asked, toasts, text: 'small', dirty: true, title: 'Night' };
  const host = { S: () => ({ name: 'Night', bpm: 120, song: [], mix: [], tfx: [], mfx: [] }), songVer: () => 1, aset: { core: 'native' }, toast: t => toasts.push(t), tpLog: () => {}, pbLog: () => {}, now: () => now,
    prerender: () => {}, build: () => 1, vars: () => ({}), title: () => r.title, lxp: () => 0, perf: () => null, blocked: () => '', prep: () => {}, stopped: () => {}, fxSlot: () => null, pdc: () => 1, chainMods: () => ({}),
    dirty: () => r.dirty, projText: () => r.text };
  r.puts = () => sent.filter(m => m.t === 'recovery.put');
  r.drops = () => asked.filter(m => m.t === 'recovery.drop');
  r.run = async ms => { const end = now + ms; for (;;) { (handlers.clock || []).forEach(f => f({ t: 'clock', f: 0, sr: 48000 }));
    let best = null; for (const [k, t] of T) if (t.at <= end && (!best || t.at < best[1].at)) best = [k, t]; if (!best) break;
    now = Math.max(now, best[1].at); const [k, t] = best; if (t.every) t.at = now + t.every; else T.delete(k); t.fn(); await flush(); } now = end; await flush(); };
  r.start = async () => { await sb.__thunderClient.attach(host); await r.run(300); };
  return r;
}

test('too big for the recovery copy: the older copy is dropped and the page is told once', async () => {
  const r = rig(); await r.start(); await r.run(11000);
  assert.equal(r.puts().length, 1); assert.equal(r.drops().length, 0);
  r.text = 'x'.repeat(24e6 + 1); await r.run(60000);
  assert.equal(r.puts().length, 1, 'not put');
  assert.equal(r.drops().length, 1, 'the stale copy goes, once');
  assert.notEqual(r.drops()[0].clean, true, 'not "saved": the shell keeps treating the song as unsaved');
  assert.equal(r.toasts.filter(t => /Recovery copies are off/.test(t)).length, 1);
  r.text = 'small'; await r.run(60000);
  assert.equal(r.puts().length, 2, 'back under the limit: put again, even the same text as before');
});
