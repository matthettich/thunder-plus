// Thunder Plus as a desktop app: one window running the same index.html as the website.
const { app, BrowserWindow, session, shell, Menu, protocol, net, ipcMain, dialog, powerSaveBlocker, utilityProcess, MessageChannelMain, systemPreferences, powerMonitor } = require('electron');
const path = require('path');
const fs = require('fs'), fsp = fs.promises;
const { pathToFileURL } = require('url');
const { setupUpdates } = require('./updater');
const { linkSession } = require('./link-session');
const { createRestartGate } = require('./io-helper');
const { createAllowList, isProj, isAppUrl, isWebUrl } = require('./path-allow');
/* ABLETON LINK (3 Nov; desktop only, off until the page turns it on): the native addon in ./link (built from the repo's link/
   folder, GPL-2.0-or-later, see link/NOTICE.md) is OPTIONAL. A build without it, or one whose file won't load on this
   computer, runs as before and the page says Link is not available in this build. Packaged, a .node file is read from
   app.asar.unpacked (asarUnpack in package.json): the system can't load a library from inside the archive. */
let LINK_ADDON = null, LINK_WHY = '';
try { LINK_ADDON = require(path.join(__dirname, 'link', 'thunder_link.node').replace('app.asar' + path.sep, 'app.asar.unpacked' + path.sep)); }
catch (e) { LINK_WHY = String((e && e.code) || (e && e.message) || e); }
const link = LINK_ADDON ? linkSession(LINK_ADDON, (ch, m) => { if (win && !win.isDestroyed()) win.webContents.send(ch, m); }) : null;

/* NATIVE I/O HELPER (plan: docs/NATIVE-IO-HELPER-PLAN.md): the addon (electron/io/thunder_io.node) lives in a utility process
   (io-helper.js), forked the first time the page asks (thunder:io-start) so a session that never records never runs it. Same
   unpacked-path rule as Link's. */
const ioAddonPath = () => path.join(__dirname, 'io', 'thunder_io.node').replace('app.asar' + path.sep, 'app.asar.unpacked' + path.sep);
let ioChild = null, ioMidi = false, ioBye = null; const ioGate = createRestartGate(), IO_BYE_MS = 200;   // ioMidi: the helper has a MIDI output open; ioBye: it is letting go of the notes

// The app is served from app://thunder/ rather than opened as plain files. Plain files can't fetch each
// other, load audio worklets or talk across frames, which the waves and chains editors (frames inside
// the app) and the mastering and bass engines need.
const ROOT = path.join(__dirname, 'app');
protocol.registerSchemesAsPrivileged([{ scheme:'app', privileges:{ standard:true, secure:true, supportFetchAPI:true, corsEnabled:true, stream:true } }]);

// Audio can start without a click first (the tracker's play button still works the same).
app.commandLine.appendSwitch('autoplay-policy', 'no-user-gesture-required');
// PLAYBACK IN THE BACKGROUND (owner, 31 Oct: stutters and hangs when the app isn't in front): besides backgroundThrottling
// (below), Chromium lowers a hidden or covered window's renderer priority and slows its timers; these keep it running as
// in front, so the sequencer (main thread) keeps feeding the audio on time.
app.commandLine.appendSwitch('disable-renderer-backgrounding');
app.commandLine.appendSwitch('disable-background-timer-throttling');
app.commandLine.appendSwitch('disable-backgrounding-occluded-windows');
// APP NAP (owner, 5 Nov: stutters on an M4 with the app in the background, FLX rows especially): the switches above are
// Chromium's own; macOS's App Nap is a level below them and still slows a hidden app's timers (the page's 25 ms pump and the
// rows it books ahead: live engines, pump FXV, MIDI out) and lowers its threads' priority. While the song plays the page
// asks for 'prevent-app-suspension' (thunder:playing), and lets it go on STOP so an idle app can still nap.
let napBlock = -1;
function setPlaying(on){
  if (on && napBlock < 0){ try { napBlock = powerSaveBlocker.start('prevent-app-suspension'); } catch (e) { napBlock = -1; } }
  else if (!on && napBlock >= 0){ try { powerSaveBlocker.stop(napBlock); } catch (e) {} napBlock = -1; }
}

// Web MIDI, the save/open dialogs, the output device list and audio are allowed; nothing else is asked for.
const ALLOW = new Set(['midi', 'midiSysex', 'fileSystem', 'clipboard-sanitized-write', 'speaker-selection']);   // no 'clipboard-read' (audit S-3: the page only ever writes text to the clipboard; a paste into a field needs no grant)
// RECORD INTO A PAD (5 Nov): the sampler's recorder needs an audio input, so 'media' is allowed for audio only (never the camera)
const audioOnly = d => !!d && ((Array.isArray(d.mediaTypes) && d.mediaTypes.length > 0 && d.mediaTypes.every(t => t === 'audio')) || d.mediaType === 'audio');

/* CONTENT SECURITY POLICY, report-only (so nothing can break): the console lists what it WOULD block, to read before it is ever
   enforced. Everything the app loads is its own (app://thunder/), so there are no outside origins to allow. What it can't do
   yet: the app is inline <script> blocks, so 'unsafe-inline' has to stay until they are moved out or given nonces; until then
   this stops pulling in a script, frame, image or connection from another site and locks object / base / form, not injected
   inline script. 'wasm-unsafe-eval': the effects and engines are WebAssembly; blob: is how worklets and workers are made.
   A <meta> tag can't carry Report-Only, which is why this is a header, set here for the pages the app:// handler serves. */
const CSP = [
  "default-src 'self'",
  "script-src 'self' 'unsafe-inline' 'wasm-unsafe-eval' blob:",
  "worker-src 'self' blob:",
  "style-src 'self' 'unsafe-inline'",
  "font-src 'self'",
  "img-src 'self' data: blob:",
  "media-src 'self' blob: data:",
  "connect-src 'self' blob:",
  "frame-src 'self'",
  "object-src 'none'",
  "base-uri 'none'",
  "form-action 'none'",
].join('; ');
const withCsp = res => { const h = new Headers(res.headers); h.set('Content-Security-Policy-Report-Only', CSP); return new Response(res.body, { status: res.status, statusText: res.statusText, headers: h }); };

// One copy at a time: opening it again brings the open window to the front (two copies would fight over
// the same saved songs and kit).
if (!app.requestSingleInstanceLock()){ app.quit(); return; }   // return: or whenReady below would still open a second window
let win = null;

/* FILE SAFETY (21 Oct): project files by path, a .thunder file opened from the desktop, and "Save changes?" on close.
   A .thunder file double-clicked (Windows / Linux: in argv; a second launch: second-instance; Mac: open-file) waits
   until the page says it's ready, then goes to it. Closing the window asks the page first (it answers at once, then
   shows its own Save / Don't save / Cancel when the song has unsaved changes); a page that doesn't answer in 3 s, or
   one that crashed, doesn't stop the window closing. */
/* WHICH FILES THE PAGE MAY TOUCH (S-1, 26 Nov; the same rule as the native shell): the page is untrusted (a script in a shared .thunder
   file would run in it), so file-read / file-save / out-write / out-show only take a path the person chose in a dialog this session,
   a path the shell handed the page (opened from the desktop, a second launch, open-file, a file dropped on the window), or one of the
   last 64 such paths kept in userData/allowed-paths.txt (so Open recent works across runs). Anything else gets {error:'not allowed: ...'}.
   The page's autosave, recovery copy, sample folders and kits live in its own browser storage, not behind these channels. */
const allow = createAllowList({ file: path.join(app.getPath('userData'), 'allowed-paths.txt') });
// only the app's own top frame (app://thunder) may call the file channels (the preload is only in that frame, so this is belt and braces)
const fromApp = e => { try { const f = e.senderFrame; return !!f && f === e.sender.mainFrame && isAppUrl(f.url); } catch (_) { return false; } };
const NOT_APP = 'not allowed: not called from the app page';
const argPath = argv => (argv || []).slice(1).find(a => /\.thunder$/i.test(a) && fs.existsSync(a)) || null;
let pendingPath = allow.allow(argPath(process.argv)) || null, pageReady = false, closeOk = false, quitting = false, ackT = null, closeAsk = false, pingT = null, afterClose = null;
const PING_MS = 5000;
function endAsk(){ closeAsk = false; afterClose = null; clearTimeout(ackT); clearTimeout(pingT); pingT = null; }
function forceClose(){
  const go = afterClose; closeOk = true; endAsk();
  // an update's Restart now: the installer quits the app itself. Should it fail to start, the next close asks again.
  if (go){ go(); setTimeout(() => { closeOk = false; }, 10000); return; }
  if (win) win.close(); if (quitting) app.quit();   // the timeout path quits too when this was Cmd-Q (audit L-3)
}
// RESTART NOW for an update (updater.js): the same question as closing the window, before the installer starts.
function restartAsk(go){ if (!win || win.isDestroyed() || !pageReady) return go(); afterClose = go; win.close(); }
// CLOSE AGAIN while the question is up (owner, 28 Dec): the dialog stays, however long it has been. Only a page that has stopped
// responding (no answer to a ping within PING_MS) is forced shut; a repeated press doesn't restart that wait.
function pingPage(){
  if (win.isMinimized()) win.restore(); win.focus();
  if (pingT) return;
  pingT = setTimeout(forceClose, PING_MS); win.webContents.send('thunder:close-ping');
}
const sendPath = p => { allow.allow(p); if (pageReady && win) win.webContents.send('thunder:open-path', p); else pendingPath = p; };
// (audit E7: the Mac app runs on with no window: one is made, and gets the file when its page is ready. Before ready, whenReady makes it)
app.on('open-file', (e, p) => { e.preventDefault(); sendPath(p); if (win){ if (win.isMinimized()) win.restore(); win.focus(); } else if (app.isReady()) createWindow(); });
app.on('before-quit', () => { quitting = true; });
async function readProj(p){
  if (!isProj(p)) return { error: 'that isn’t a .thunder or .json file' };
  const { at, bad } = allow.pick(p, 'proj'); if (bad) return { error: bad };   // fs gets `at`, never `p`; the page keeps its own spelling
  try { return { path: p, name: path.basename(p), text: await fsp.readFile(at, 'utf8') }; }
  catch (e) { return { error: e.code === 'ENOENT' ? 'it isn’t there any more' : e.message }; }
}
// Written next to the file first, then renamed over it, so a crash mid-save never leaves half a project.
async function writeProj(p, text){
  if (!isProj(p) || typeof text !== 'string') return { error: 'not a project file' };
  const { at, bad } = allow.pick(p, 'proj'); if (bad) return { error: bad };
  const tmp = at + '.saving';
  try { await fsp.writeFile(tmp, text, 'utf8'); await fsp.rename(tmp, at); return { ok: true, path: p }; }
  catch (e) { try { await fsp.unlink(tmp); } catch (_) {} return { error: e.message }; }
}
const PROJ_FILTERS = [{ name: 'Thunder Plus project', extensions: ['thunder', 'json'] }];

function createWindow(){
  win = new BrowserWindow({
    width: 1400, height: 900, minWidth: 380, minHeight: 500,
    backgroundColor: '#f0e6f4', title: 'Thunder Plus',
    icon: path.join(ROOT, 'icons', 'plus-icon-512.png'),
    autoHideMenuBar: true,
    // preload.js: the page's only bridge to the shell (the updater: version, check now, get it).
    webPreferences: { contextIsolation: true, sandbox: true, backgroundThrottling: false, preload: path.join(__dirname, 'preload.js') }   // keep playing when the window is in the back
  });
  closeOk = false; pageReady = false;
  // KEYS BACK AFTER ANOTHER APP (14 Dec, owner, Windows: after switching to another window and back, Space and other keys were often ignored): the window getting focus does not always give the page's
  // webContents the keyboard focus, so it is handed over here (the page lets go of a focused select as well: keysBack in index.html).
  win.on('focus', () => { try { if (win && !win.isDestroyed() && !win.webContents.isDestroyed()) win.webContents.focus(); } catch(e){} });
  win.loadURL('app://thunder/index.html');
  // a reload: wait for the page again. ABLETON LINK goes off with the page (a reload turns it on again from its own setting)
  // SLEEP BLOCKER (audit L-2): the new page after a reload, or a crashed one, never sends "stopped": let go here (a main-frame
  // navigation only: the chains / waves editors are frames and their loads must not drop it).
  // (not did-start-loading: it fires for any frame, so opening Waves / Chains (iframes) left pageReady false for good: no close prompt, no queued file, no Link.
  // Nor did-start-navigation: it fires before will-navigate, so a navigation cancelled below still switched the close prompt off. did-navigate: main frame, gone through.)
  win.webContents.on('did-navigate', () => { pageReady = false; if (link) link.off(); setPlaying(false); endAsk(); });
  win.webContents.on('render-process-gone', () => { pageReady = false; endAsk(); setPlaying(false); if (link) link.off(); });
  // CLOSE (audit L-1, L-3): the page is asked first (unsaved work). No ack in 3 s: it is wedged, close anyway. An ack means a dialog may
  // be up (a person can take their time), so no timer runs after it; closing again only checks the page still answers (pingPage).
  win.on('close', e => {
    if (closeOk || !pageReady) return;
    e.preventDefault();
    if (closeAsk) return pingPage();   // already asked: the dialog is up
    closeAsk = true;
    win.webContents.send('thunder:close-ask');
    clearTimeout(ackT); ackT = setTimeout(forceClose, 3000);
  });
  // Links (help, licences) open in the normal browser rather than inside the app.
  // Never opens a window of its own (a new window would have no guard): http(s) goes to the browser, everything else is dropped.
  win.webContents.setWindowOpenHandler(({ url }) => { if (isWebUrl(url)) shell.openExternal(url); return { action: 'deny' }; });
  // The window only ever shows the app: a dropped file (file://) or anything else must not navigate it away.
  win.webContents.on('will-navigate', (e, url) => { e.preventDefault(); if (isWebUrl(url)) shell.openExternal(url); });
  // ... and neither may a frame inside it (the chains / waves editors are app:// frames): only the app's own pages load there.
  win.webContents.on('will-frame-navigate', (e, url) => { if (e.isMainFrame) return; if (!isAppUrl(url) && url !== 'about:blank') { e.preventDefault(); if (isWebUrl(url)) shell.openExternal(url); } });
  win.on('closed', () => { win = null; endAsk(); setPlaying(false); if (link) link.off(); ioStop(); });
}

app.on('second-instance', (e, argv) => { if (win){ if (win.isMinimized()) win.restore(); win.focus(); } const p = argPath(argv); if (p) sendPath(p); });

app.whenReady().then(() => {
  protocol.handle('app', req => {
    let p; try { p = decodeURIComponent(new URL(req.url).pathname); } catch (_) { return new Response('Not found', { status:404 }); }   // malformed %-encoding (audit S-7)
    if (p === '' || p.endsWith('/')) p += 'index.html';
    const file = path.normalize(path.join(ROOT, p));
    if (!file.startsWith(ROOT + path.sep)) return new Response('Not found', { status:404 });
    return net.fetch(pathToFileURL(file).toString()).then(res => /\.html?$/i.test(file) ? withCsp(res) : res);
  });
  // ONLY THE APP ASKS (review P3-1): a permission is granted to app://thunder pages, never to another origin a frame might load.
  session.defaultSession.setPermissionRequestHandler((wc, perm, cb, d) => cb(isAppUrl((d && d.requestingUrl) || (wc && wc.getURL())) && (ALLOW.has(perm) || (perm === 'media' && audioOnly(d)))));
  session.defaultSession.setPermissionCheckHandler((wc, perm, origin, d) => isAppUrl(origin || (d && d.requestingUrl) || (wc && wc.getURL())) && (ALLOW.has(perm) || (perm === 'media' && audioOnly(d))));
  if (process.platform !== 'darwin') Menu.setApplicationMenu(null);   // the Mac keeps its menu so ⌘C / ⌘V / ⌘Q work
  createWindow();
  // DEVICE RECOVERY (10 Nov): the computer woke from sleep / the screen was unlocked: the page checks its audio output again (thunder:power).
  try { for (const ev of ['resume', 'unlock-screen']) powerMonitor.on(ev, () => { if (win && !win.isDestroyed()) win.webContents.send('thunder:power', ev); }); } catch (e) {}
  // New versions come from the GitHub Releases page (see updater.js). The page asks through preload.js.
  const updates = setupUpdates({ name: 'Thunder Plus', page: 'https://github.com/matthettich/thunder-plus/releases/latest', repo: 'matthettich/thunder-plus', beforeRestart: restartAsk });
  ipcMain.handle('thunder:upd-state', e => fromApp(e) ? updates.state() : null);
  ipcMain.handle('thunder:upd-check', e => fromApp(e) ? updates.check() : false);
  ipcMain.handle('thunder:upd-act', e => fromApp(e) ? updates.act() : false);
  // FILE SAFETY: the page's project files and the close / open hand-off.
  ipcMain.handle('thunder:file-read', (e, p) => fromApp(e) ? readProj(p) : { error: NOT_APP });
  ipcMain.handle('thunder:file-save', (e, p, text) => fromApp(e) ? writeProj(p, text) : { error: NOT_APP });
  ipcMain.handle('thunder:file-open', async e => {
    if (!fromApp(e)) return { error: NOT_APP };
    const r = await dialog.showOpenDialog(win, { properties: ['openFile'], filters: PROJ_FILTERS });
    if (r.canceled || !r.filePaths[0]) return null;
    allow.allow(r.filePaths[0]);   // chosen in the dialog
    return readProj(r.filePaths[0]);
  });
  // a file dropped on the window: the preload reads its path (webUtils.getPathForFile, which only a real dropped / picked File gives) and says so here
  ipcMain.on('thunder:path-drop', (e, p) => { if (fromApp(e) && isProj(p)) allow.allow(p); });
  ipcMain.handle('thunder:file-saveas', async (e, name, text, near) => {
    if (!fromApp(e)) return { error: NOT_APP };
    const base = String(name || 'Song.thunder').replace(/[\\/:*?"<>|]/g, '_');
    const dir = isProj(near) && fs.existsSync(path.dirname(near)) ? path.dirname(near) : app.getPath('documents');
    const r = await dialog.showSaveDialog(win, { defaultPath: path.join(dir, base), filters: [{ name: 'Thunder Plus project', extensions: ['thunder'] }] });
    if (r.canceled || !r.filePath) return null;
    const out = isProj(r.filePath) ? r.filePath : r.filePath + '.thunder';
    allow.allow(out);   // chosen in the dialog
    return writeProj(out, text);
  });
  // RENDER TO (owner, 31 Oct: "I don't have any clue where render renders a file to"): renders and exports ask where to go
  // first, with the system Save dialog (starting where the last one went, else the project's folder, else Music), then the
  // page writes the file there and can show it in its folder. Only .wav, .zip and .mid files are written this way.
  let lastOut = '';
  const OUT_EXT = { wav: 'WAV audio', zip: 'Zip archive', mid: 'MIDI file' };
  ipcMain.handle('thunder:out-pick', async (e, name, near) => {
    if (!fromApp(e)) return null;
    const base = String(name || 'Render.wav').replace(/[\\/:*?"<>|]/g, '_'), ext = (base.match(/\.(\w+)$/) || [])[1] || 'wav';
    if (!OUT_EXT[ext.toLowerCase()]) return null;
    const dir = lastOut && fs.existsSync(lastOut) ? lastOut : isProj(near) && fs.existsSync(path.dirname(near)) ? path.dirname(near) : app.getPath('music');
    const r = await dialog.showSaveDialog(win, { defaultPath: path.join(dir, base), filters: [{ name: OUT_EXT[ext.toLowerCase()], extensions: [ext.toLowerCase()] }] });
    if (r.canceled || !r.filePath) return null;
    let f = r.filePath; if (!f.toLowerCase().endsWith('.' + ext.toLowerCase())) f += '.' + ext.toLowerCase();
    lastOut = path.dirname(f); allow.allow(f);   // chosen in the dialog
    return f;
  });
  ipcMain.handle('thunder:out-write', async (e, f, data) => {
    try {
      if (!fromApp(e)) return { error: NOT_APP };
      const { at, bad } = allow.pick(f, 'out'); if (bad) return { error: bad };
      await fs.promises.writeFile(at, Buffer.from(data instanceof ArrayBuffer ? new Uint8Array(data) : data));
      return { ok: true, path: f };
    } catch (err) { return { error: String((err && err.message) || err) }; }
  });
  ipcMain.handle('thunder:out-show', (e, f) => { const at = fromApp(e) && allow.has(f) && allow.resolve(f); if (at && fs.existsSync(at)) shell.showItemInFolder(at); return true; });
  // ABLETON LINK: the session (link-session.js) and the page's calls. Every handler answers safely without the addon.
  ipcMain.on('thunder:link-avail', e => { e.returnValue = !fromApp(e) ? { available: false, why: NOT_APP } : { available: !!link, why: link ? '' : LINK_WHY || 'not built' }; });
  ipcMain.handle('thunder:link-enable', (e, on, bpm) => fromApp(e) && link ? link.enable(on, bpm) : false);
  ipcMain.handle('thunder:link-sync', (e, on) => fromApp(e) && link ? link.sync(on) : false);
  ipcMain.handle('thunder:link-tempo', (e, bpm) => fromApp(e) && link ? link.setTempo(bpm) : false);
  ipcMain.handle('thunder:link-start', (e, at, sync) => fromApp(e) && link ? link.start(at, sync) : 0);
  ipcMain.handle('thunder:link-stop', e => fromApp(e) && link ? link.stop() : false);
  ipcMain.handle('thunder:link-now', e => fromApp(e) && LINK_ADDON ? LINK_ADDON.now() : 0);   // Link's clock now (µs): the page's clock ping
  app.on('will-quit', e => { if (link) link.off(); ioStop(); if (ioBye){ e.preventDefault(); ioBye.then(() => app.quit()); } });   // STUCK NOTES (E6): a moment for the note-offs
  // NATIVE I/O HELPER: fork on the first start; every start (also a page reload) hands both ends a fresh MessagePort. One restart
  // if it died, then {ok:false}. The helper's own hello (available or not, and why) comes to the page over the port.
  // ONE MICROPHONE ASK (owner, 7 Nov: "enable the microphone 28 times"): the app asks macOS once (thunder:io-mic, below), before
  // the helper opens an interface (the helper is the app's child, so it shares the answer).
  ipcMain.handle('thunder:io-start', async e => {
    try {
      if (!fromApp(e)) return { ok: false, why: NOT_APP };
      if (!win || win.isDestroyed()) return { ok: false, why: 'no window' };
      if (!ioChild) {
        if (!ioGate.canStart()) return { ok: false, why: 'helper stopped', deaths: ioGate.deaths() };
        const child = utilityProcess.fork(path.join(__dirname, 'io-helper.js'), [ioAddonPath()], { serviceName: 'thunder-io' });
        ioChild = child; ioMidi = false;
        child.on('message', m => { if (ioChild === child && m && m.op === 'midiOpen') ioMidi = !!m.on; });
        // (audit E2: the page's port says nothing when its other end dies, so the page is told here)
        child.once('exit', () => { if (ioChild !== child) return; ioChild = null; ioGate.died();   // ioStop's kills aren't deaths
          if (win && !win.isDestroyed()) win.webContents.send('thunder:io-gone'); });
      }
      const { port1, port2 } = new MessageChannelMain();
      ioChild.postMessage({ op: 'port' }, [port1]);
      win.webContents.postMessage('thunder:io-port', null, [port2]);
      return { ok: true };
    } catch (err) { return { ok: false, why: String((err && err.message) || err) }; }
  });
  // RESET (review P2-6): Settings → Audio → Reset audio engine gives a helper that died twice another go; the next start forks it again.
  ipcMain.handle('thunder:io-reset', async e => { if (!fromApp(e)) return { ok: false, why: NOT_APP }; const was = ioGate.deaths(); ioGate.reset(); return { ok: true, deaths: was }; });
  // THE MICROPHONE (phase B): asked for when the recorder opens an input, not when the helper starts (it also runs for MIDI)
  ipcMain.handle('thunder:io-mic', async e => {
    try {
      if (!fromApp(e)) return { ok: false, why: NOT_APP };
      if (process.platform === 'darwin' && systemPreferences.getMediaAccessStatus('microphone') !== 'granted') {
        if (!(await systemPreferences.askForMediaAccess('microphone'))) return { ok: false, why: 'microphone access is off for Thunder Plus (System Settings › Privacy & Security › Microphone)' };
      }
      return { ok: true };
    } catch (err) { return { ok: false, why: String((err && err.message) || err) }; }
  });
  // WHEEL DIRECTION (owner, 7 Nov: Arrange went up while the Mixer went down): macOS Natural scrolling flips the wheel's deltaY.
  // Scrolled content follows it already; the page flips its cursor and value wheels to match. No key = Natural (macOS default).
  ipcMain.handle('thunder:natural-scroll', e => !fromApp(e) || process.platform !== 'darwin' ? false : new Promise(res =>
    require('child_process').execFile('defaults', ['read', '-g', 'com.apple.swipescrolldirection'], { timeout: 2000 }, (err, out) => res(err ? true : String(out).trim() !== '0'))));
  // "Apply (reload) did nothing" (8 Nov): the page's location.reload() raises will-navigate, which createWindow() preventDefaults for every
  // URL (so a dropped file can't replace the app). The shell reloads the sender's own window instead; webContents.reload() doesn't go through it.
  ipcMain.on('thunder:reload', e => { try { if (fromApp(e) && !e.sender.isDestroyed()) e.sender.reload(); } catch (_) {} });
  ipcMain.on('thunder:playing', (e, on) => { if (fromApp(e)) setPlaying(!!on); });   // APP NAP: held while the song plays
  ipcMain.on('thunder:page-ready', e => { if (!fromApp(e)) return; pageReady = true; if (pendingPath && win){ const p = pendingPath; pendingPath = null; win.webContents.send('thunder:open-path', p); } });
  ipcMain.on('thunder:close-ack', e => { if (!fromApp(e)) return; clearTimeout(ackT); });
  ipcMain.on('thunder:close-pong', e => { if (!fromApp(e)) return; clearTimeout(pingT); pingT = null; });
  ipcMain.on('thunder:close-reply', (e, ok) => { if (!fromApp(e)) return; if (!ok){ endAsk(); quitting = false; return; } forceClose(); });
  app.on('activate', () => { if (!BrowserWindow.getAllWindows().length) createWindow(); });
});
// With a MIDI output open the helper is asked to go (it sends the note-offs, then exits) and killed only if it takes longer than IO_BYE_MS.
function ioStop(){
  const c = ioChild; ioChild = null; if (!c) return;
  const kill = () => { try { c.kill(); } catch (e) {} };
  if (!ioMidi) return kill();
  ioMidi = false;
  ioBye = new Promise(res => {
    const done = () => { clearTimeout(t); ioBye = null; res(); }, t = setTimeout(() => { kill(); done(); }, IO_BYE_MS);
    c.once('exit', done);
    try { c.postMessage({ op: 'bye' }); } catch (e) { kill(); done(); }
  });
}
app.on('window-all-closed', () => { if (process.platform !== 'darwin') app.quit(); });
