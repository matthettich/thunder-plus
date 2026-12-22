// Copies the web app (one folder up) into ./app, so the desktop build always runs the same files as the site.
// It then checks that everything tools/ship-manifest.json flags for the shell made it in, and stops the build if something didn't.
const fs = require('fs'), path = require('path');
const src = path.join(__dirname, '..'), dst = path.join(__dirname, 'app');
// (pump/ holds the …pump effects' wasm, their parameter tables and, in pump/ui/, the pop-up windows: all copied, all checked below)
const PARTS = ['index.html', 'manifest.webmanifest', 'master-worklet.js', 'thunder-core-client.js', 'core', 'icons', 'fonts', 'waves', 'chains', 'pump', 'sounds', 'wavetables', 'nuked-opl3', 'nuked-opn2', 'nuked-opm', 'ymfm', 'chiplive', 'fm-import', 'THIRD_PARTY_NOTICES.md'];
fs.rmSync(dst, {recursive:true, force:true});
fs.mkdirSync(dst, {recursive:true});
for (const f of PARTS){
  const from = path.join(src, f);
  if (!fs.existsSync(from)){ console.error('Missing from the app: ' + f); process.exit(1); }
  fs.cpSync(from, path.join(dst, f), {recursive:true});
}
// BETA ICON: a desktop beta (THUNDER_BETA=1, set by desktop.yml for a pre-release or a -beta tag) swaps the two dogs' colours.
// It replaces only the 512 / 192 "any" icons inside ./app (the window icon, and electron-builder's .icns / .ico / AppImage icon
// read app/icons/plus-icon-512.png); the repo's icons/ folder and every stable build are untouched. Made by tools/make-beta-icon.py.
if (process.env.THUNDER_BETA === '1'){
  for (const f of ['plus-icon-512.png', 'plus-icon-192.png']){
    const from = path.join(__dirname, 'icons-beta', f);
    if (!fs.existsSync(from)){ console.error('Missing beta icon: ' + from); process.exit(1); }
    fs.copyFileSync(from, path.join(dst, 'icons', f));
  }
  console.log('Beta build: using the swapped-dogs icon');
}
// LXR ENGINES: lxr/ (the LXR-02 firmware's voices, GPL-3.0) when it is there, its source and licence included.
// Leave the folder out of the repo to build without it; the app then has no Firmware engines.
if (fs.existsSync(path.join(src, 'lxr'))) fs.cpSync(path.join(src, 'lxr'), path.join(dst, 'lxr'), {recursive:true});
// COMPLETE? Every file of every entry tools/ship-manifest.json flags for the shell is in ./app (tools/ship-check.mjs, run by
// npm test, checks that the manifest lists everything the pages load).
const walk = p => !fs.statSync(path.join(src, p)).isDirectory() ? [p]
  : fs.readdirSync(path.join(src, p)).filter(n => !n.startsWith('.') && n !== 'node_modules').flatMap(n => walk(p + '/' + n));
const { entries } = JSON.parse(fs.readFileSync(path.join(src, 'tools/ship-manifest.json'), 'utf8'));
let checked = 0; const missing = [];
for (const e of entries.filter(e => e.shell)){
  if (!fs.existsSync(path.join(src, e.path))){ if (!e.optional) missing.push(e.path); continue; }
  for (const f of walk(e.path)){ checked++; if (!fs.existsSync(path.join(dst, f))) missing.push(f); }
}
if (missing.length){ console.error('Files the app needs are not in it:\n  ' + missing.join('\n  ')); process.exit(1); }
console.log('Copied the app into electron/app (' + checked + ' files checked against tools/ship-manifest.json)');
