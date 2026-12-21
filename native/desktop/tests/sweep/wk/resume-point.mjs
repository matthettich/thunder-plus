// Where a hung layout sweep should resume (node resume-point.mjs <sweep log> <file for the carried FAIL rows>).
// The Mac shell's web view sometimes stops answering partway through the long layout sweep (always right after a size's screens, never at the same size twice). A full re-run from the start can hit it again, so the retry resumes at the size that hung with a fresh shell
// (layout.mjs --from=<size>, or --skins), and the rows that failed BEFORE the hang are carried into the final log (the rows after it are the hang's fallout and are dropped).
// Prints the extra sweep argument, or nothing when the log has no hang row (then the caller re-runs the whole sweep).
import fs from 'fs';
const [log, carry] = process.argv.slice(2);
const rows = fs.readFileSync(log, 'utf8').replace(/\r/g, '').split('\n');
const re = /^\S*\s*\.\. FAIL\s+(\S+)\s+threw .*(did not answer|shell timed out)/;
const i = rows.findIndex(l => re.test(l));
if (i < 0) process.exit(0);
const name = re.exec(rows[i])[1];
const prior = rows.slice(0, i).filter(l => /\.\. FAIL\s/.test(l)).map(l => 'FAIL  ' + l.replace(/^\S*\s*\.\. FAIL\s+/, ''));
if (carry) fs.writeFileSync(carry, prior.join('\n') + (prior.length ? '\n' : ''));
console.log(name === 'skins' ? '--skins' : '--from=' + name);
