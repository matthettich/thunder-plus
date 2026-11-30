// H9: the pass / fail of one sweep log (node gate.mjs <sweep log> [known-fails file]). A sweep prints "-- N checks, M FAIL" and a table of rows; the gate passes when the sweep ran to its end and every FAIL row is a KNOWN one.
// known-fails.txt: one per line, `<start of the check's name>  # why`. A known failure is a check that fails the same way in the sweep's own headless Chrome (an app or sweep issue, not WKWebView's) or one the shell cannot do (reason on the line).
// A known failure that now passes is reported ("fixed") but does not fail the gate.
import fs from 'fs';
const [log, knownFile = new URL('./known-fails.txt', import.meta.url).pathname] = process.argv.slice(2);
const txt = fs.readFileSync(log, 'utf8').replace(/\r/g, '');
const known = fs.readFileSync(knownFile, 'utf8').split('\n').map(l => l.replace(/#.*/, '').trim()).filter(Boolean);
const tail = txt.slice(txt.lastIndexOf('\n== ') >= 0 ? txt.lastIndexOf('\n== ') : 0);   // the final table (the rows printed live come first)
const done = /-- (\d+) checks, (\d+) FAIL/.exec(tail);
if (!done) { console.log('GATE FAIL: the sweep did not reach its summary line (it crashed or hung): ' + log); process.exit(1); }
const fails = tail.split('\n').filter(l => /^FAIL\s/.test(l)).map(l => l.slice(5).replace(/\s{2,}.*/, '').trim());
const unknown = fails.filter(n => !known.some(k => n.startsWith(k.slice(0, 60)) || k.startsWith(n)));
const fixed = known.filter(k => !fails.some(n => n.startsWith(k.slice(0, 60)) || k.startsWith(n)));
console.log(`GATE ${unknown.length ? 'FAIL' : 'PASS'}: ${done[1]} checks, ${fails.length} FAIL (${fails.length - unknown.length} known)` + (unknown.length ? '\n  not known: ' + unknown.join('\n  not known: ') : ''));
if (fixed.length) console.log('  known failures that did not fail this time: ' + fixed.length);
process.exit(unknown.length ? 1 : 0);
