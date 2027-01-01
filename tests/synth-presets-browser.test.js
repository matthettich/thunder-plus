// ONE PRESETS BROWSER (owner, 19 Dec 2026; docs/SYNTH-AUDIT-DEC.md section 7): one Presets button, a Pad | Engine | Layer scope selector,
// the browser stays open after a pick, ◀ ▶ step the least-impact kind. Browser checks are opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: one Presets button, the scope selector, the scope lines and the stay-open sheet CSS', () => {
  assert.match(src, /id="vPre"[^>]*>Presets…<\/button>/);
  assert.match(src, /\['pad', 'Pad'\], \['engine', 'Engine'\], \['layer', 'Layer'\]/);
  assert.match(src, /Replaces everything on this pad: name, engine, layers, effects\./);
  assert.match(src, /\.pbs\.pbsheet \.pbox\{[^}]*height:50dvh/);
  assert.match(src, /\.pbs\.pbside \.pbox\{/);
  assert.doesNotMatch(src, /presetSheet\('voice'\); done\(\)/);   // a pick no longer closes the browser
});
test('source: the pick handler does not close the sheet and plays Audition', () => {
  const i = src.indexOf("pn.addEventListener('click', () => { if (early()) return; recentPresets.add(rkind"), body = src.slice(i, i + 1400);
  assert.ok(i > 0); assert.doesNotMatch(body.split('\n')[0] + body.split('\n')[1], /\bdone\(\)/); assert.match(body, /audition\(cur\)/);
});
test('source: ◀ ▶ and Ctrl/⌘+◀ ▶ call presetStep (Engine presets; a Layers pad steps its layer presets)', () => {
  assert.match(src, /grp\.append\(arr\(-1, '◀', 'Previous preset'\), vp, arr\(1, '▶', 'Next preset'\)\)/);
  assert.match(src, /view === 'synth' && !pbOpen\)\{ e\.preventDefault\(\); (?:if \(!rp\) )?presetStep\(/);   // (rp: an auto-repeat is prevented but does not step again, audit U4)
  assert.match(src, /function presetStep\(d\)\{[\s\S]*?if \(ek\) preStep\(ek, d\);[\s\S]*?onLayerPreset\('f' \+ gi/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
for (const [name, opts, cls] of [['computer 1440x900', { width: 1440, height: 900 }, 'pbside'], ['folded phone 380x850', { width: 380, height: 850, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-passport-v1': '1', 'thunderplus-input-v1': 'pad' } }, 'pbsheet']]) {
  test(`in a real page (${name}): scopes, stay open, greyed scopes, ◀ ▶ and the label`, { skip, timeout: 120000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts), p = B.page;
    try {
      await app(p, `setView('synth'); 0`); await p.waitForTimeout(500);
      await p.click('#vPre'); await p.waitForTimeout(500);
      assert.equal(await p.locator('.pbs.' + cls).count(), 1);
      assert.equal(await p.locator('.pscope .seg button.on').textContent(), 'Engine', 'an engine with presets of its own opens on them (19 Dec, engine-aware presets)');
      await p.locator('.pscope .seg button', { hasText: 'Pad' }).click(); await p.waitForTimeout(500);
      assert.match(await p.locator('.pscl').first().textContent(), /Replaces everything on this pad/);
      const sc = await p.$$eval('.pscope .seg button', bs => bs.map(b => [b.textContent, b.disabled]));
      assert.deepEqual(sc, [['Pad', false], ['Engine', false], ['Layer', true], ['Kit', false]], 'Tone drum pad: Layer is greyed');
      assert.match(await p.locator('.pscn').textContent(), /Layers engine/);
      await p.locator('.pbs .pit .pn').nth(2).click(); await p.waitForTimeout(400);
      assert.equal(await p.locator('.pbs').count(), 1, 'stays open after a pick');
      assert.equal(await p.locator('.pbs .pit.cur').count(), 1, 'the picked row is marked');
      assert.match(await app(p, `$('vPre').textContent`), /^[^:]+: /);
      // Engine scope on a bass pad: replaces only the engine; a typed name (nmU 1) stays
      await app(p, `setEngine('bass'); V().name = 'KEEP'; V().nmU = 1; 0`); await p.waitForTimeout(700);
      await p.locator('.pscope .seg button', { hasText: 'Engine' }).click(); await p.waitForTimeout(300);
      assert.match(await p.locator('.pscl').first().textContent(), /Replaces only the Bass settings/);
      await p.locator('.pbs .pit .pn').nth(3).click(); await p.waitForTimeout(300);
      assert.equal(await app(p, `V().name`), 'KEEP'); assert.equal(await p.locator('.pbs').count(), 1);
      assert.match(await app(p, `$('vPre').textContent`), /^Bass: .+/);
      await p.keyboard.press('Escape'); await p.waitForTimeout(200);
      assert.equal(await p.locator('.pbs').count(), 0, 'Esc closes');
      const t0 = await app(p, `$('vPre').textContent`); await p.locator('.vprestep .engstep').nth(1).click(); await p.waitForTimeout(200);
      assert.notEqual(await app(p, `$('vPre').textContent`), t0, '▶ steps the engine preset');
      assert.equal(await app(p, `V().name`), 'KEEP');
      // a Layers pad: Engine is greyed, ◀ ▶ step the layer's presets
      await app(p, `setEngine('layers'); 0`); await p.waitForTimeout(500);
      const l0 = await app(p, `JSON.stringify(Lc().type)`); await p.locator('.vprestep .engstep').nth(1).click(); await p.waitForTimeout(300);
      assert.match(await app(p, `$('vPre').textContent`), /^[^:]+: /);
      await p.click('#vPre'); await p.waitForTimeout(400);
      assert.deepEqual(await p.$$eval('.pscope .seg button', bs => bs.map(b => b.disabled)), [false, true, false, false]);
      await p.locator('.pbs .pcat.open').first().waitFor();
      await p.locator('.pbs .pit .pn').nth(1).click(); await p.waitForTimeout(300);
      assert.equal(await p.locator('.pbs').count(), 1);
      await p.click('.pbs .phd button'); await p.waitForTimeout(200); assert.equal(await p.locator('.pbs').count(), 0, 'Close closes');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
