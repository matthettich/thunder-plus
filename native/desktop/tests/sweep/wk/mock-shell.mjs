// H9: a stand-in for the Mac shell's sweep folder, for testing the DRIVER on a machine with no Mac: it answers the same commands (main_mac.mm, "SWEEP") with headless Chrome over the repo served on loopback.
//   node mock-shell.mjs <dir>        then, in another terminal:  TPD_SWEEP_DIR=<dir> TPD_SWEEP_SHIM=wk node --import ../register.mjs ../../../../../tests/sweep/keys.mjs
// It proves the driver's page API (evaluate, locator, keys, navigation, snapshots), not WKWebView. Not used in CI.
import fs from 'fs'; import path from 'path'; import { pathToFileURL } from 'url';
import { serveDir, listenLoopback, ROOT } from '../../../../../tests/sweep/ui-lib.mjs';
const dir = process.argv[2]; fs.mkdirSync(dir, { recursive: true });
const PW = ['/opt/npm-tools/node_modules/playwright/index.mjs', path.join(ROOT, 'node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
const { chromium } = await import(pathToFileURL(PW).href);
const srv = serveDir(ROOT); await listenLoopback(srv); const base = `http://127.0.0.1:${srv.address().port}/`;
const browser = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--autoplay-policy=no-user-gesture-required'] });
const page = await (await browser.newContext({ viewport: { width: 1280, height: 800 } })).newPage();
const tr = u => u.replace(/^app:\/\/thunder\//, base);
const done = new Set();
for (;;) {
  const f = fs.readdirSync(dir).filter(n => /^cmd-\d+\.json$/.test(n)).sort((a, b) => parseInt(a.slice(4)) - parseInt(b.slice(4)))[0];
  if (!f) { await new Promise(r => setTimeout(r, 10)); continue; }
  const id = parseInt(f.slice(4)), c = JSON.parse(fs.readFileSync(path.join(dir, f), 'utf8')); fs.unlinkSync(path.join(dir, f));
  let a;
  try {
    if (c.op === 'eval') a = { r: await page.evaluate(`(async () => { ${c.js} })()`) };
    else if (c.op === 'inject') { await page.addInitScript(c.js); await page.evaluate(c.js); a = { r: 'ok' }; }
    else if (c.op === 'nav') { await page.goto(tr(c.url)); a = { r: 'ok' }; }
    else if (c.op === 'reload') { await page.reload(); a = { r: 'ok' }; }
    else if (c.op === 'size') { await page.setViewportSize({ width: c.w, height: c.h }); await page.waitForTimeout(200); a = { r: JSON.stringify({ w: c.w, h: c.h }) }; }
    else if (c.op === 'snapshot') { await page.screenshot({ path: c.path }); a = { r: 'ok' }; }
    else if (c.op === 'quit') { fs.writeFileSync(path.join(dir, `res-${id}.json`), JSON.stringify({ r: 'bye' })); process.exit(0); }
    else a = { err: 'mock: unknown op ' + c.op };
  } catch (e) { a = { err: String(e.message).split('\n')[0] }; }
  fs.writeFileSync(path.join(dir, `res-${id}.tmp`), JSON.stringify(a)); fs.renameSync(path.join(dir, `res-${id}.tmp`), path.join(dir, `res-${id}.json`));
}
