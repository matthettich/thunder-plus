// H9: ui-lib.mjs with boot() attached to the running Mac shell (WKWebView; --sweep-dir <TPD_SWEEP_DIR> --null-audio) instead of launching Chrome. Everything else of ui-lib (Table, takeErrors, app, dismissTour, ROOT, OUT) is the sweep's own.
// Chosen by the resolve hook (hooks.mjs) with TPD_SWEEP_SHIM=wk, so tests/sweep/layout.mjs and keys.mjs run UNEDITED against the shell's own WKWebView and its app://thunder/index.html?seqtest=1.
import { Link } from './link.mjs';
import { WkPage, INJECT } from './page.mjs';
export * from '../../../../../tests/sweep/ui-lib.mjs';
import { dismissTour, Table as BaseTable } from '../../../../../tests/sweep/ui-lib.mjs';

// A row measured at a window size the Mac could not give (a screen smaller than the size asked, a minimum size) is not a PASS: it becomes a NOTE that says so.
let sizeNote = '';
export class Table extends BaseTable {
  add(item, ok, note = '') { if (this.name !== 'layout') return super.add(item, ok, note); if (sizeNote && ok === true) { ok = 'NOTE'; note = `[${sizeNote}] ${note}`; } else if (sizeNote && ok === false) note = `[${sizeNote}] ${note}`; super.add(item, ok, note); }
}

let link = null, injected = false;
export async function boot({ width = 1600, height = 1000, query = '?seqtest=1', storage = null, mobile = false } = {}) {
  link = link || new Link();
  const page = new WkPage(link), errors = [];
  if (!injected) { await link.call('inject', { js: INJECT }); injected = true; }
  page.on('pageerror', e => errors.push('pageerror: ' + e.message));
  page.on('console', m => { if ((m.type() === 'error' || m.type() === 'warning') && !/^\[thunder\] native core client/.test(m.text())) errors.push(m.type() + ': ' + m.text()); });   // (the page tells its log with console.warn when the native engine answers: not an error)
  const got = await page.setViewportSize({ width, height });
  sizeNote = Math.abs(got.w - width) > 1 || Math.abs(got.h - height) > 1 ? `window is ${Math.round(got.w)}x${Math.round(got.h)}, not ${width}x${height}` : '';   // (a phone's touch / mobile UA is not emulated: only its size and the page's own Mobile setup)
  const url = 'app://thunder/index.html' + query;
  if (storage) { await page.goto(url); await page.evaluate(s => { for (const k in s) localStorage.setItem(k, s[k]); }, storage); }
  await page.goto(url);
  await page.waitForFunction(() => document.readyState === 'complete', null, { timeout: 30000 });
  await page.waitForTimeout(1500);
  await dismissTour(page);
  const close = async () => {};   // the shell stays up for the next boot(); the step that started it ends it (quit.mjs)
  return { page, ctx: null, browser: null, errors, close, url, port: 0 };
}
