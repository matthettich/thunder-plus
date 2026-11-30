// H9: waits until the Mac shell (started with --sweep-dir $TPD_SWEEP_DIR --null-audio) answers, and until the page it loaded has its app and bridge (node ready.mjs).
import { Link } from './link.mjs';
import { INJECT } from './page.mjs';
const link = new Link(), t0 = Date.now(); let last = '';
for (;;) {
  try {
    const i = JSON.parse(await link.call('info', {}, 5000)); last = JSON.stringify(i);
    await link.call('inject', { js: INJECT }, 5000);
    const r = JSON.parse(await link.call('eval', { js: `return JSON.stringify({ rs: document.readyState, app: !!window.__seqTest, core: !!window.thunderCore, desk: !!window.thunderDesktop });` }, 5000));
    if (r.rs === 'complete' && r.app && r.core && r.desk) { console.log('shell ready: ' + last); process.exit(0); }
    last += ' ' + JSON.stringify(r);
  } catch (e) { last = e.message; }
  if (Date.now() - t0 > 120000) { console.log('the shell did not become ready in 120 s: ' + last); process.exit(2); }
  await new Promise(r => setTimeout(r, 1000));
}
