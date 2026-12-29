// 10 Nov retest fixes: a pad press holds Arrange's paging, a pad key never fires twice, the view switch keeps its words.
const test = require('node:test'), assert = require('node:assert'), fs = require('fs'), path = require('path');
const src = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');

test('a pad press sets arrActT (holds Arrange paging) as well as workT', () => {
  assert.match(src, /grid\.contains\(e\.target\)\)\) workT = performance\.now\(\); if \(q && e\.target\.closest\('#tPad'\)\) arrActT = workT;/);
  // the keyboard rule is unchanged and the grid / Arrange presses still do not set arrActT
  assert.match(src, /arrActT = workT = performance\.now\(\); \}, true\);/);
});
test('a pad key click that follows its own pointerdown never fires again', () => {
  assert.match(src, /k\.addEventListener\('click', \(\) => \{ const pd = k\._pd; k\._pd = false; if \(pd\) return;/);
  assert.doesNotMatch(src, /if \(pd && b === 'save'\) return;/);
  assert.match(src, /k\.addEventListener\('pointercancel', e => \{ k\._pd = false; [^\n]*up\(e\); \}\)/);   // (U5: a cancel also marks a held key used, so it does not tap)
});
test('the two-button view switch does not shrink on a phone (build 715: it has its own full row, each tab half)', () => {
  assert.match(src, /body\.mob \.top #segView:has\(button:first-child\)\{flex:1 1 100%; min-width:0; overflow:visible\}/);
  assert.match(src, /@media \(max-width:599px\)\{ body\.mob \.top #segView:not\(:has\(button:nth-child\(3\)\)\) button\{flex:1 1 0\} \}/);
});
