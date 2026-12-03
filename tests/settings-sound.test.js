// Settings clean-up 2 (3 Dec): Audio is now Sound, with Output / Format / Timing / Advanced / Fix problems, and MIDI is
// Keyboard in / Outputs A-D / Sync. Read from index.html: the layout is in place and every id other code uses survived.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const src = H.read('index.html');
const sect = id => { const a = src.indexOf('<section class="band grey" id="' + id + '"'); assert.ok(a > 0, id); return src.slice(a, src.indexOf('</section>', a)); };
const sound = sect('pAudio'), midi = sect('pMidi');
const has = (html, id) => html.includes('id="' + id + '"');

test('the section is called Sound (menu title and panel bar); the desktop button keeps its name', () => {
  assert.match(src, /const GLOBAL_SECS = \[\['pAudio', 'Sound'\]/);
  assert.match(sound, /<span class="ttl">Sound<\/span>/);
  assert.match(src, /Audio &amp; MIDI ▾<\/button>/);
});
test('Sound headings come in the agreed order', () => {
  const hs = [...sound.matchAll(/<h3>([^<]*)<\/h3>|<summary>([^<]*)<\/summary>/g)].map(m => m[1] || m[2]);
  assert.deepEqual(hs, ['Output', 'Format', 'Timing', 'Advanced', 'Fix problems']);
});
test('Advanced is a closed <details> holding the four test rows, Apply and Copy audio stats', () => {
  const m = sound.match(/<details id="audAdv"([^>]*)>([\s\S]*?)<\/details>/); assert.ok(m, 'details#audAdv');
  assert.ok(!/\bopen\b/.test(m[1]), 'closed by default');
  for (const id of ['coreRow', 'segCore', 'psLiveRow', 'segPsLive', 'noWkRow', 'segNoWk', 'rkRow', 'segRk', 'audRestartRow', 'audRestart', 'naStats']) assert.ok(has(m[2], id), id + ' is in Advanced');
  for (const label of ['Engine', 'Pump and waves', 'Effects processing (test)', 'Fix fast audio clock (test)']) assert.ok(m[2].includes('<span>' + label + '</span>'), label);
  for (const id of ['segLat', 'segARate', 'segPdc', 'audReset', 'audReport', 'audDefaults']) assert.ok(!has(m[2], id), id + ' is not in Advanced');
});
test('one Sample rate row and one Audio buffer row, each holding the web and the native control', () => {
  assert.equal((sound.match(/<span>Sample rate<\/span>/g) || []).length, 1);
  assert.equal((sound.match(/<span>Rate<\/span>/g) || []).length, 0);
  assert.equal((sound.match(/<span>Audio buffer<\/span>/g) || []).length, 1);
  const row = id => sound.match(new RegExp('<div [^>]*id="' + id + '"[^>]*>[\\s\\S]*?</div>(?=\\s*<)'))[0];
  assert.ok(has(row('audRateRow'), 'segARate') && has(sound.slice(sound.indexOf('id="audRateRow"'), sound.indexOf('id="audBufRow"')), 'naRate'));
  assert.ok(has(sound.slice(sound.indexOf('id="audBufRow"'), sound.indexOf('id="naInRow"')), 'naBuf'));
  assert.equal((sound.match(/<span>Output<\/span>/g) || []).length, 1, 'one Output row');
  assert.ok(sound.slice(sound.indexOf('id="audOutRow"'), sound.indexOf('Volume')).includes('id="naOut"'), 'the native chooser is in the Output row');
});
test('renamed labels', () => {
  for (const l of ['Volume', 'Delay compensation', 'Audio buffer', 'Sample rate']) assert.ok(sound.includes('<span>' + l + '</span>'), l);
  for (const l of ['Level', 'Latency comp', 'Sequencer', 'Live engines', 'Worklets']) assert.ok(!sound.includes('<span>' + l + '</span>'), l + ' is gone');
  assert.match(src, /makeSeg\(\$\('segPdc'\), \[\['auto', 'Auto'\], \['on', 'On'\], \['off', 'Off'\]\]/);
  assert.match(src, /makeSeg\(\$\('segPsLive'\), \[\['auto', 'Live'\], \['render', 'Prerendered'\]\]/);
  assert.match(src, /\[\['core', 'Tight timing'\], \['page', 'Classic'\]\]/);
});
test('stored values did not change', () => {
  assert.match(src, /psLive:'auto', pdc:false, core:'core',/);
  assert.match(src, /aset\.pdcMode = v === 'on' \|\| v === 'off' \? v : 'auto'/);
  assert.match(src, /thunderplus-runkick-v1/);
});
test('every Sound id other code uses still exists', () => {
  for (const id of ['audStat', 'audOutRow', 'audOut', 'audNames', 'audTest', 'audLvl', 'audLvlV', 'naOut', 'naIn', 'naInRow', 'naRate', 'naBuf', 'naStat', 'naStats', 'segLat', 'segARate', 'segPdc', 'psLiveRow', 'segPsLive', 'coreRow', 'segCore', 'coreWhy', 'noWkRow', 'segNoWk', 'rkRow', 'segRk', 'audRestartRow', 'audRestart', 'audReset', 'audReport', 'audDefaults'])
    assert.equal((sound.match(new RegExp('id="' + id + '"', 'g')) || []).length, 1, id);
});
test('MIDI: Keyboard in / Outputs A-D / Sync, Output delay, every id kept', () => {
  const hs = [...midi.matchAll(/<h3[^>]*>([^<]*)<\/h3>/g)].map(m => m[1]);
  assert.deepEqual(hs, ['Keyboard in', 'Outputs A–D', 'Sync', 'Ableton Link']);
  assert.ok(midi.includes('<span>Output delay</span>') && !/Gear delay/.test(midi));
  assert.ok(midi.indexOf('bMidiOn') < midi.indexOf('<h3>Outputs A–D</h3>') && midi.indexOf('midiEngRow') < midi.indexOf('midiInSel'));
  assert.ok(midi.indexOf('ckVel') < midi.indexOf('bLearn'), 'Velocity before Mapping');
  assert.ok(midi.indexOf('<h3>Sync</h3>') < midi.indexOf('ckClkIn'));
  const ids = ['bMidiOn', 'midiEngRow', 'segMidiEng', 'midiInSel', 'midiInCh', 'midiKeysSel', 'bLearn', 'bUnlearn', 'bMidiReset', 'ckVel', 'bMidiLat', 'segClkOut', 'ckClkIn', 'midiClkSel', 'linkBox', 'segLink', 'segLinkSync', 'linkSyncRow', 'midiStat'];
  for (let p = 0; p < 4; p++) ids.push('midiOutSel' + p, 'midiLat' + p, 'midiClk' + p);
  for (const id of ids) assert.ok(has(midi, id), id);
});
