// H9: the driver's side of the Mac shell's sweep folder (see the SWEEP block in native/desktop/mac/main_mac.mm). One command file in, one answer file out, strictly in order.
import fs from 'fs'; import path from 'path'; import { spawnSync } from 'child_process';
const sleep = ms => new Promise(r => setTimeout(r, ms));
export class Link {
  // A shell that stops answering: on the CI Mac, `sample` its main thread and its web content processes (TPD_SHELL_PID), into the working folder, so the hang can be read afterwards.
  sample(op) {
    const pid = process.env.TPD_SHELL_PID; if (!pid || process.platform !== 'darwin' || this.sampled) return; this.sampled = true;
    const run = (cmd, args) => { const r = spawnSync(cmd, args, { encoding: 'utf8', timeout: 40000 }); console.log(`$ ${cmd} ${args.join(' ')} -> ${r.status} ${r.error ? r.error.message : ''}\n${String(r.stdout || '').slice(0, 1500)}${String(r.stderr || '').slice(0, 600)}`); };
    run('ps', ['-o', 'pid=,ppid=,stat=,%cpu=,%mem=,etime=,command=', '-p', pid]);
    run('bash', ['-c', 'for f in shell-*.txt; do echo "--- $f (tail)"; tail -30 "$f"; done; ls -t "$HOME"/Library/Logs/DiagnosticReports 2>/dev/null | head -5']);   // DIAG: what the shell logged
    run('bash', ['-c', 'ps -ax -o pid,ppid,stat,etime,command | grep -i "thunder\\|WebContent\\|WebKit" | grep -v grep | cut -c1-200']);   // DIAG: who is alive
    run('sudo', ['-n', 'sample', pid, '3', '-file', `hang-sample-shell-${process.pid}.txt`]);   // (sudo: the shell is ad-hoc signed with the hardened runtime, which refuses a plain sample)
    spawnSync('sudo', ['-n', 'chmod', 'a+r', `hang-sample-shell-${process.pid}.txt`]);
    const w = [];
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
      if (Date.now() - t0 > (this.sampled ? Math.min(timeout, 5000) : timeout)) {   // after a first miss the shell is taken as gone: later commands fail fast (a hung sweep otherwise waits 60 s per check)
        this.sample(op); throw new Error(`${op}: the shell did not answer in ${timeout} ms`); }
      await sleep(8);
    }
  }
}
