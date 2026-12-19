// KEYS BACK AFTER ANOTHER APP (14 Dec 2026, owner, Windows desktop app: after switching to another window and back, Space and other keys were often ignored).
// Two causes handled: (1) a <select> / picker button focused before leaving keeps its own keys (typing()), so Space did nothing: keysBack() lets it go when the window is focused again;
// (2) the Electron window getting focus does not always focus its webContents: main.js hands it over on BrowserWindow 'focus'.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html'), main = H.read('electron/main.js');

test('source: the page lets go of a focused select / picker on window focus and when it becomes visible; text fields, dialogs and frames are left alone', () => {
  const f = src.match(/function keysBack\(\)\{[\s\S]*?\n\}\n/)[0];
  assert.ok(f.includes("a.matches('select, .pickbtn')") && f.includes('a.blur()'));
  assert.ok(f.includes('sxMenuEl || askOpen || pbOpen') && f.includes('[role=dialog]:not(#gset)'), 'open menus and dialogs keep their focus');
  assert.ok(!/input|textarea|contenteditable/.test(f.replace(/\/\*[\s\S]*?\*\//g, '')), 'a text field is never let go');
  assert.ok(src.includes("window.addEventListener('focus', keysBack);") && src.includes("if (!document.hidden) keysBack(); });"));
});
test('source: the Electron shell hands the keyboard to the page when its window gets focus', () => {
  assert.ok(/win\.on\('focus', \(\) => \{ try \{ if \(win && !win\.isDestroyed\(\) && !win\.webContents\.isDestroyed\(\)\) win\.webContents\.focus\(\); \} catch\(e\)\{\} \}\);/.test(main));
  assert.ok(main.indexOf("win.on('focus'") < main.indexOf("win.loadURL('app://thunder/index.html')"));
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: a focused select is let go on window focus, then Space plays and stops; a focused text field keeps its focus', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1400, height: 900 });
  try {
    await app(B.page, `setView('tracker'); go('phrase'); draw(); 0`); await B.page.waitForTimeout(300);
    const sel = await app(B.page, `(() => { const s = document.createElement('select'); s.id = 'zzSel'; s.style.cssText = 'position:fixed;left:0;top:0;z-index:99999'; s.innerHTML = '<option>a</option><option>b</option>'; document.body.append(s); s.focus(); return document.activeElement === s; })()`);
    assert.equal(sel, true, 'a select took focus');
    await app(B.page, `window.dispatchEvent(new Event('focus')); 0`);
    assert.equal(await app(B.page, `document.activeElement === document.body`), true, 'the select was let go');
    await B.page.keyboard.press('Space'); await B.page.waitForTimeout(300);
    assert.equal(await app(B.page, 'tp.on'), true, 'Space plays'); await B.page.keyboard.press('Space'); await B.page.waitForTimeout(300);
    assert.equal(await app(B.page, 'tp.on'), false, 'Space stops');
    const txt = await app(B.page, `(() => { const i = document.createElement('input'); i.type = 'text'; i.id = 'zzTxt'; document.body.append(i); i.focus(); window.dispatchEvent(new Event('focus')); return document.activeElement === i; })()`);
    assert.equal(txt, true, 'a text field keeps its focus');
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
