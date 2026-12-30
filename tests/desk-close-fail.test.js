// E3: the desktop app's close question must fail closed: an error while saving keeps the app open and says so.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { extract } = require('./helpers/extract'), { read } = require('./helpers.js');
const LINE = read('index.html').split('\n').find(l => l.includes('DESK_APP.onCloseAsk('));

function app(over) {
  const replies = [], toasts = []; let ask = null;
  const env = Object.assign({ projDirty: true, smpNew: false, saving: false, smpB64Mode: null, S: { name: 'A' }, window: {}, projPath: '/x/a.thunder', projFile: null, projLoose: null,
    DESK_APP: { onCloseAsk: f => { ask = f; }, closeAck() {}, closeReply: ok => replies.push(ok) },
    DESK: { save: async () => ({ ok: true }), saveAs: async () => ({ ok: true, path: '/x/a.thunder' }) },
    askPick: async () => 0, backupNow: async () => {}, projLabel: () => 'a.thunder', projName: () => 'a.thunder', projText: () => '{}', projSet() {}, setDirty() {}, adoptFileName: () => false,
    flushSong() {}, presetSmpFill: async () => {}, smpSaveGate: async () => true, projPrep: async () => {}, quickCan: () => false, tpLog() {}, toast: m => toasts.push(m), toastErr: m => toasts.push(m) }, over);
  vm.createContext(env); vm.runInContext(extract('index.html', ['okToLeave', 'saveProj']) + '\n' + LINE, env);
  return { env, replies, toasts, close: () => ask() };
}

test('a save that works lets the app close', async () => {
  const a = app(); await a.close(); assert.deepEqual(a.replies, [true]);
});
for (const [what, over] of [
  ['building the project text throws', { projText: () => { throw new Error('boom'); } }],
  ['the write is refused by the app', { DESK: { save: async () => { throw new Error('boom'); }, saveAs: async () => { throw new Error('boom'); } } }],
  ['finishing the edits throws', { flushSong: () => { throw new Error('boom'); } }],
  ['the question itself throws', { askPick: async () => { throw new Error('boom'); } }],
]) test(what + ': the app stays open and the error is shown', async () => {
  const a = app(over); await a.close();
  assert.deepEqual(a.replies, [false]); assert.match(a.toasts.join('|'), /boom/); assert.equal(a.env.saving, false);
});
test('File ▾ → Save shows the error too', async () => {
  const a = app({ projText: () => { throw new Error('boom'); } });
  assert.equal(await a.env.saveProj(false), false); assert.match(a.toasts.join('|'), /Couldn’t save: boom/);
});
