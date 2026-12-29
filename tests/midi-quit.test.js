// E6: quit, window close or reload while native MIDI plays must not leave notes hanging on the gear.
'use strict';
const test = require('node:test'), assert = require('node:assert'), path = require('path'), vm = require('vm');
const H = require('./helpers');
const { extract } = require('./helpers/extract');
const { boot } = require('./helpers/fake-electron');
const { createIoHelper } = require(path.join(H.ROOT, 'electron/io-helper.js'));

// an addon like the real one: midiSend queues, "now or past" goes out at once, midiClose drops what that port still has queued
function make() {
  const sent = [], states = [], waits = []; let q = [], clock = 1000e6, next = 1;
  const flush = () => { for (const m of q.filter(m => m.due)) sent.push([m.port, ...m.bytes]); q = q.filter(m => !m.due); };
  const addon = { version: () => '1', now: () => clock, midiPorts: () => ({ outs: [], ins: [] }), midiOpenOut: () => ({ ok: true, port: next++ }), midiOpenIn: () => ({ ok: true, port: next++ }),
    midiSend: (port, bytes, at) => q.push({ port, bytes, due: at <= clock }), midiClear: () => { q = []; }, midiClose: port => { q = q.filter(m => m.port !== port); addon.closed.push(port); }, closed: [] };
  const h = createIoHelper({ loadAddon: () => addon, post: () => {}, midiState: on => states.push(on), timers: { setInterval: () => 1, clearInterval() {}, setTimeout: (f, ms) => waits.push({ f, ms }) } });
  const open = () => h.handle({ op: 'midiOpenOut', id: 1, name: 'Synth' });
  const send = (port, bytes, at) => { h.handle({ op: 'midiSend', port, bytes, at: at || 0 }); flush(); };
  const drain = () => { flush(); waits.splice(0).forEach(w => w.f()); };
  return { h, sent, states, waits, addon, open, send, drain, tick: ms => { clock += ms * 1e6; }, at: ms => clock + ms * 1e6 };
}
const has = (sent, m) => sent.some(x => x.join() === m.join());

test('helper: closing sends the offs for every note still on, and All Notes Off, before the port closes', () => {
  const t = make(); t.open();
  t.send(1, [0x90, 60, 100]); t.send(1, [0x80, 60, 0], t.at(200));   // sounding; its off is booked and will be dropped
  t.send(1, [0x93, 40, 90]);                                         // held, no off yet
  t.sent.length = 0; t.h.shutdown(); t.drain();
  assert.ok(has(t.sent, [1, 0x80, 60, 0]), 'booked off replaced'); assert.ok(has(t.sent, [1, 0x83, 40, 0]), 'held note let go');
  assert.ok(has(t.sent, [1, 0xB0, 123, 0])); assert.ok(has(t.sent, [1, 0xB3, 123, 0]));
  assert.deepEqual(t.addon.closed, [1]);
});
test('helper: a note whose off has long gone out is not sent again; a port that played nothing waits for nothing', () => {
  const t = make(); t.open(); t.send(1, [0x90, 60, 100]); t.send(1, [0x90, 60, 0]); t.tick(500); t.sent.length = 0;
  t.h.shutdown(); t.drain();
  assert.equal(t.sent.some(x => x[1] === 0x80), false);
  const u = make(); u.open(); u.h.shutdown(); assert.equal(u.waits.length, 0); assert.deepEqual(u.addon.closed, [1]);
});
test('helper: says when a MIDI output is open and when none is', () => {
  const t = make(); t.open(); t.open(); t.h.handle({ op: 'midiClose', port: 1 }); assert.deepEqual(t.states, [true]);
  t.h.shutdown(); t.drain(); assert.deepEqual(t.states, [true, false]);
});

// ---- main: quit waits (a little) for the helper, only when MIDI is open ----
async function quitting(midi) {
  const m = boot(); await m.handlers['thunder:io-start'](m.win().ipcEvent);
  const child = m.children[0]; if (midi) child.emit('message', { op: 'midiOpen', on: true });
  m.win().ev.closed();
  let held = 0; const e = { preventDefault: () => held++ };
  return { m, child, e, held: () => held };
}
test('main: with MIDI open, the helper is asked to let go and quit waits for it to exit', async () => {
  const { m, child, e, held } = await quitting(true);
  assert.deepEqual(child.posted.at(-1), { op: 'bye' }); assert.equal(child.killed, false, 'not killed straight away');
  m.on['will-quit'](e); assert.equal(held(), 1);
  child.emit('exit', 0); await new Promise(r => setImmediate(r));
  assert.equal(m.quits(), 1); m.on['will-quit'](e); assert.equal(held(), 1, 'the second time it goes');
});
test('main: a helper that does not answer is killed after 200 ms and the app quits', async () => {
  const { m, child, e } = await quitting(true);
  m.on['will-quit'](e); await new Promise(r => setTimeout(r, 300));
  assert.equal(child.killed, true); assert.equal(m.quits(), 1);
});
test('main: with no MIDI open, quit is not delayed', async () => {
  const { m, child, e, held } = await quitting(false);
  assert.equal(child.killed, true); m.on['will-quit'](e); assert.equal(held(), 0);
});

// ---- the page: leaving lets go of the notes, along the path STOP uses ----
function page(access) {
  const sent = [], ev = {};
  const out = { native: true, send: b => sent.push(b), clear: () => sent.push('clear') };
  const env = { midi: { access }, mx: { clk: { on: true, last: 5 }, held: [[{ p: 0, ch: 2, n: 64, t: 0, end: 1 }]] }, NPORT: 1, midiOut: () => out, mobDrop: () => sent.push('mobDrop'),
    moStop: () => sent.push(['moStop', env.mx.clk.last]), msend: b => sent.push(b), addEventListener: (k, f) => { ev[k] = f; } };
  vm.createContext(env); vm.runInContext(extract('index.html', ['moBye']) + '\n' + H.read('index.html').match(/^addEventListener\('pagehide', moBye\);.*$/m)[0], env);
  return { sent, leave: () => ev.pagehide() };
}
test('page: pagehide drops what is booked, stops as STOP does (clock Stop now), and sends each held note’s off', () => {
  const p = page({}); p.leave();
  assert.deepEqual(p.sent.slice(0, 3), ['mobDrop', 'clear', ['moStop', null]]);
  assert.ok(p.sent.some(b => Array.isArray(b) && b.join() === [0x82, 64, 0].join()), 'an off even for a note booked to have ended (it goes out later than booked)');
});
test('page: with no MIDI open (or the native shell, which plays its own) nothing is done', () => {
  for (const a of [null, { ncore: true }]) { const p = page(a); p.leave(); assert.deepEqual(p.sent, []); }
});
