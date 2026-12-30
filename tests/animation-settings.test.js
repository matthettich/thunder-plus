// EVERY ANIMATION SETTING UNDER SCREEN SETTINGS > ANIMATIONS (owner, 30 Dec: "make sure we can choose dancing dogs and any other animation setting via the screen settings > animation").
// Source pins always; the real page (computer, folded and unfolded phone) opt-in: TP_BROWSER_TESTS=1. Screenshots: /tmp/shots/anim/*.png.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), vm = require('vm');
const src = require('./helpers').read('index.html');
const ALL = ['ANIMATIONS', 'DANCING DOGS', 'STAGE', 'PHRASE PICTURE', 'SONG PEEK', 'PLAYING BLOCK FILL', 'MUTE SHUTTER', 'BUS PULSE', 'LIVE DOT', 'LOOP FLICK', 'EFFECT PICTURES', 'RAINBOW DRIFT', 'METER ANIMATION QUALITY', 'LOW POWER DISPLAY'];

test('source: the Animations group lists every animation setting, and each is a projRows row (so PROJ has it too)', () => {
  const block = src.slice(src.indexOf('const SET_SHEETS = true;'), src.indexOf('const rowKey = r =>'));
  const shown = vm.runInNewContext(block + '\nSHEET_SHOWN.Animations;', {});
  assert.deepEqual([...shown], ALL);
  const rows = src.slice(src.indexOf('function projRows(){'), src.indexOf('\n}\n', src.indexOf('function projRows(){')));
  for (const k of ALL) assert.ok(rows.includes(`{l:'${k}'`), k);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const SIZES = [['computer', 1280, 720, false, 1], ['folded', 344, 780, true, 2], ['unfolded', 830, 750, true, 2]];

for (const [name, width, height, mobile, dpr] of SIZES) test('real page, ' + name + ': the submenu has every row; the dogs go off and on there and PROJ and the side picture agree', { skip, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width, height, mobile, dpr, storage: { 'thunderplus-platform-v1': mobile ? 'mobile' : 'desktop', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  const p = B.page, A = s => m.app(p, s), wait = t => p.waitForTimeout(t);
  const shot = f => p.screenshot({ path: `/tmp/shots/anim/${name}-${f}.png` });
  p.removeAllListeners('dialog'); p.on('dialog', d => d.accept().catch(() => {}));   // (the desktop page asks before a reload; boot's handler says no)
  try {
    await p.locator('.ttabs button[data-v="project"]').first().click(); await wait(1000);   // (the dogs have room beside PROJECT; a wide Song leaves none)
    assert.equal(await A(`tv`), 'project');
    await A(`setSheet('screen'); 0`); await wait(600);
    const sheet = p.locator('.pbs.ssh');
    await sheet.locator('.pcat', { hasText: 'Animations' }).click(); await wait(400);
    const labels = await A(`[...document.querySelectorAll('.pbs.ssh .ssg .tsr')].map(r => (r.querySelector('label.cb, .tsl') || r).textContent.trim())`);
    assert.equal(labels.length, ALL.length, labels.join(' | '));
    assert.equal(await sheet.locator('.pcat.open small').textContent(), String(ALL.length));
    await A(`document.querySelector('.pbs.ssh .pcat.open').scrollIntoView({block:'start'}); 0`); await wait(200); await shot('1-menu');
    await A(`(() => { const l = document.querySelector('.pbs.ssh .plist'); l.scrollTop = l.scrollHeight; })(); 0`); await wait(200); await shot('2-menu-end');

    const dogsBox = sheet.locator('label.cb', { hasText: 'Show the dancing dogs' }).locator('input');
    const proj = () => A(`(() => { const r = projRows().find(r => r.l === 'DANCING DOGS'); return r.fmt(r.get()); })()`);
    const select = label => sheet.locator('.tsr', { has: p.locator('.tsl', { hasText: label }) }).locator('select');
    assert.equal(await dogsBox.isChecked(), true); assert.equal(await proj(), 'ON');
    // the side picture and the phrase's picture: the menu writes what PROJ and the tracker's own switch read
    await select('Side picture').selectOption({ label: 'Dogs' });
    assert.deepEqual(await A(`[stage, localStorage.getItem('thunderplus-stage-v1'), projRows().find(r => r.l === 'STAGE').get()]`), ['dogs', 'dogs', 1]);
    await select('Phrase screen picture').selectOption({ label: 'Drumming dogs' });
    assert.deepEqual(await A(`[phStage, localStorage.getItem('thunderplus-phstage-v1')]`), ['drum', 'drum']);
    assert.equal(await A(`stageKind()`), 'dogs');
    await A(`pbOpen(); 0`); await wait(600);
    const dogsShown = () => A(`!$('tStage').hidden && !$('tStageDogs').hidden`);
    const room = await dogsShown(); await shot('3-dogs-' + (room ? 'shown' : 'noroom'));
    if (name === 'computer') assert.equal(room, true, 'the dogs are beside PROJECT');

    await A(`setSheet('screen'); 0`); await wait(600);   // (the group stays open from before)
    await dogsBox.uncheck(); await wait(300);
    assert.equal(await proj(), 'OFF'); assert.equal(await A(`localStorage.getItem('thunderplus-anim-dogs-v1')`), '0');
    assert.equal(await A(`stageKind()`), ''); assert.equal(await dogsShown(), false);
    assert.equal(await A(`animOn`), true, 'the other animations stay on');
    await A(`pbOpen(); 0`); await wait(400); await shot('4-dogs-off');
    // PROJ writes, the menu reads
    await A(`projRows().find(r => r.l === 'DANCING DOGS').set(1); draw(); setSheet('screen'); 0`); await wait(600);
    assert.equal(await dogsBox.isChecked(), true); assert.equal(await dogsShown(), room);
    await dogsBox.uncheck(); await A(`pbOpen(); 0`);
    // the rainbow skin's drift has its own switch now
    await A(`applySkin('rainbowdyn'); 0`); await wait(500);
    const rbo = () => A(`document.documentElement.style.getPropertyValue('--rbo')`);
    assert.notEqual(await rbo(), '');
    await A(`anSet('rainbow', false); 0`); await wait(300); assert.equal(await rbo(), '');
    // kept across a reload
    await p.reload(); await wait(2500);
    assert.deepEqual(await A(`[anSw.dogs, anSw.rainbow, anSw.fill, stage, phStage]`), [false, false, true, 'dogs', 'drum']);
    assert.equal(await rbo(), '', 'the drift stays off');
    assert.deepEqual(m.takeErrors(B.errors), []);
  } finally { await B.close(); }
});
