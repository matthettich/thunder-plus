// Audit N7: the Windows installer and uninstaller did not check that the app was running (locked files were silently left behind, or an upgrade mixed old and new files).
// Source-level: the script is read, not run (NSIS builds it in CI).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const fs = require('fs'), path = require('path');
const nsi = 'native/desktop/win/installer/thunder-plus.nsi', main = 'native/desktop/win/main_win.cpp';
const here = fs.existsSync(path.join(__dirname, '..', nsi)), opt = { skip: !here && 'no native/ folder in this tree' };
const rd = f => here ? H.read(f).replace(/\r\n/g, '\n') : '';
const s = rd(nsi);
const section = name => { const i = s.indexOf('Section "' + name + '"'); assert.ok(i >= 0); return s.slice(i, s.indexOf('SectionEnd', i)); };
const macro = () => { const m = /!macro CheckAppClosed\n([\s\S]*?)\n!macroend/.exec(s); assert.ok(m, 'no CheckAppClosed macro'); return m[1]; };

test('it looks for the mutex the app really creates', opt, () => {
  const name = /kMutexName\[\] = L"([^"]+)"/.exec(rd(main))[1].replace(/\\\\/g, '\\');
  assert.ok(s.includes('!define APPMUTEX "' + name + '"'), name);
  assert.match(macro(), /OpenMutexW\([^)]*"\$\{APPMUTEX\}"\)/);
});
test('running: Retry or Cancel; a silent run gives up and never loops', opt, () => {
  assert.match(macro(), /MessageBox MB_RETRYCANCEL[^\n]*\/SD IDCANCEL IDRETRY/);
  assert.match(macro(), /\n\s*Abort\b/);
});
test('both sections check before they touch a file', opt, () => {
  for (const [name, first] of [['Install', 'SetOutPath'], ['Uninstall', 'ExecWait']]) {
    const b = section(name), at = b.indexOf('!insertmacro CheckAppClosed');
    assert.ok(at >= 0 && at < b.indexOf(first), name);
  }
});
