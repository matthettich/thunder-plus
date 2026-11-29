// H9: the driver's side of the Mac shell's sweep folder (see the SWEEP block in native/desktop/mac/main_mac.mm). One command file in, one answer file out, strictly in order.
import fs from 'fs'; import path from 'path'; import { spawnSync } from 'child_process';
const sleep = ms => new Promise(r => setTimeout(r, ms));
export class Link {
  // A shell that stops answering: on the CI Mac, `sample` its main thread and its web content processes (TPD_SHELL_PID), into the working folder, so the hang can be read afterwards.
  sample(op) {
    const pid = process.env.TPD_SHELL_PID; if (!pid || process.platform !== 'darwin' || this.sampled) return; this.sampled = true;
    spawnSync('sample', [pid, '3', '-file', `hang-sample-shell-${process.pid}.txt`], { timeout: 30000 });
    const w = spawnSync('pgrep', ['-f', 'com.apple.WebKit.WebContent'], { encoding: 'utf8' }).stdout.split('\n').filter(Boolean).slice(0, 3);
    for (const p of w) spawnSync('sample', [p, '3', '-file', `hang-sample-web-${p}-${process.pid}.txt`], { timeout: 30000 });
    console.log(`HANG in '${op}': sampled the shell (${pid}) and web content processes ${w.join(',')}`);
    for (const f of fs.readdirSync('.').filter(n => n.startsWith('hang-sample-') && n.endsWith(`-${process.pid}.txt`))) {   // the busiest part of each sample into the log (the files go to the artifact)
      const t = fs.readFileSync(f, 'utf8').split('\n'), i = t.findIndex(l => l.includes('Call graph')); console.log(`--- ${f}`); console.log(t.slice(i < 0 ? 0 : i, (i < 0 ? 0 : i) + 45).join('\n')); }
  }
  constructor(dir = process.env.TPD_SWEEP_DIR) {
    if (!dir) throw new Error('TPD_SWEEP_DIR is not set (the folder the shell was started with: --sweep-dir)');
    this.dir = dir; this.n = 0;
  }
  // Send one command and wait for its answer. Throws on an `err` answer, or when the shell does not answer in `timeout` ms.
  async call(op, args = {}, timeout = 60000) {
    const id = ++this.n;
    const tmp = path.join(this.dir, `cmd-${id}.tmp`), fin = path.join(this.dir, `cmd-${id}.json`), res = path.join(this.dir, `res-${id}.json`);
    fs.writeFileSync(tmp, JSON.stringify({ op, ...args })); fs.renameSync(tmp, fin);
    const t0 = Date.now();
    for (;;) {
      if (fs.existsSync(res)) {
        let a; try { a = JSON.parse(fs.readFileSync(res, 'utf8')); } catch (e) { await sleep(5); continue; }
        fs.unlinkSync(res);
        if (a.err) throw new Error(`${op}: ${a.err}`);
        return a.r;
      }
      if (Date.now() - t0 > timeout) { this.sample(op); throw new Error(`${op}: the shell did not answer in ${timeout} ms`); }
      await sleep(8);
    }
  }
}
