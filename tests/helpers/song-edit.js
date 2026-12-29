// THE SONG'S EDITING FUNCTIONS, RUN ON A REAL SONG (code-quality plan, D1): everything that writes S.song / S.chains / S.phrases, taken by name from index.html with the song
// helpers they need. The rest of the page (draw, toasts, the sound, the panels) is a stub that counts or does nothing. saveSong, snap and the undo history are the real ones.
//
//   const p = page({uniq:true});  p.go('newBlock({x:1, y:4}, 0)')  →  what changed: cells, blocks, phrases, mutes, the cursor, the undo steps, what was said
'use strict';
const vm = require('vm'), crypto = require('crypto');
const { parse, free, extract } = require('./extract');
// The edit API as source text, for the tests that run one editing function in a vm of their own (they supply S, saveSong and draw)
const EDIT = extract('index.html', ['songSet', 'songEdN', 'songEdDraw', 'songEdArr', 'songEdit', 'arrInvalidate']) + '\n';

// Run for real. A name that is not in the page is left out, so a function may be split without this list being the reason a test breaks.
const REAL = `setCell songSet songEdit undoPush undoTake arrInvalidate setSongPhrase newBlock masterDrop makeUnique cloneHere copyPicks insertPaste pastePicks pasteClone dupPattern dupTrack cloneDown trackHolds sckTrack SCK_SEND NPAD
songRowInsert insRowBelow songRowRemove songDelete del rowOp copySel copyHere paste clearSel pasteMix mselApply sxApply drumPattern resetTrackData resetTrack purgePhrases placePending slotBlock toggleBlockMute
sxMuteCells undoStep undoReset editDouble bump snap insertAt after down1 saveSong niScan songVer
undo undoTrim undoHeld undoWant undoQuiet UNDO_MAX UNDO_BYTES NT MT NPH NI PROWS NCOL IC VC FX0 RW PK OFF ROOT TICKS TRIM_0 TRK_UNITY PERF_PARTS PLFO_MAX FXC FXSLOTS clone clamp int blankRow freshPhrase freshSect
freshFxSlots freshMix freshSong freshInst freshMst freshPerf getCell kindAt dims GRIDV blockMixed masterUniq uniqVac mstUniqIn blockOnMaster freeSect freePhrase freePair freeSectNear freePhraseNear phraseFree isEmptySect
isEmptyPhrase ensureSectPhrase phraseInSect firstPhrase songShown sectForPhrase onlyPhrase plen setBlockMute setMasterBlockMute masterBlockMuted bmu blockMuted smuteInsertRows smuteRemoveRows songRowsInsert
songRowsRemove songMu songCells sxCols sxU sxT sxDrop sxIn sxRect ntr polyFrom hp hx d2 rS stepDec hasNotes busTrack isBusT feedsBus busNo busNotesIn busNoteNo busRef busRefT busRefNotes busRefQ busRefFlush
rowBlank rowsArr sectRow sectRowEdit selRect patParts blockShared genOverSet genOverOf genOverN lastSongRow genCopies drumSet DRUM_STYLES DRUM_PARTS DRUM_P drumBar euclid clip selA tv cs cSect cPhrase cTrack cFxT cFxS cInst sxPicks sectPicked sectsOn loopArm
pendPlace last VNAME lastChord lastOff instPicked view onPset onMasterCell songFollowFrom fxMem plpbOf mselN arrSig dkFbSig recTake vtrk apReady apF noteS`.split(/\s+/);

const PRE = `var said = [], draws = 0, saves = 0, roll = null, BUS = new Set([3]), micro = [], late = [];
  var toast = m => { if (m) said.push(String(m)); }, toastErr = toast, toastBrief = (k, m) => { said.push(k + ': ' + m); };
  var draw = () => { draws++; }, markChange = () => { saves++; }, queueMicrotask = f => { micro.push(f); };
  var setTimeout = f => { late.push(f); return late.length; }, clearTimeout = i => { if (i > 0) late[i - 1] = null; };
  var busPlan = () => ({feeds:new Map([...BUS].map(t => [t, []])), targets:new Map()}), kit = {voices:[], name:''}, rt = null, ctx = null, tp = {}, core = {}, SX = {uniq:true, mouse:true}, NCON = () => false;
  var arrRows = () => 16, songRows = () => 16, edBlock = () => false, pasteKey = () => 'V', keyHint = k => k, MODK = 'Ctrl', inMode = 'keys', arrHandT = 0, askYes = () => ({then:f => f(true)}), instLabel = k => 'I' + k, trkKind = () => '';
  var genPanel = (a, b, c, d, k) => { roll = k.g; }, normSong = s => s, asongOn = () => false, mstPumpFresh = () => null, sxGet = () => true, document = {body:{classList:{toggle(){}}}}, console = {log(){}, warn(){}, error(){}}, performance = {now:() => 1e6};
  var localStorage = {getItem:() => null, setItem(){}}, addEventListener = () => {}, pvActive = () => false, defInst = () => 0, dkTrack = () => cTrack, perfLive = {}, modDel = () => {}, polyView = () => false, masterView = () => false;
  { let r = 12345; Math.random = () => { r = (r * 1103515245 + 12345) & 0x7fffffff; return r / 0x7fffffff; }; }
  function flush(){ for (let n = 0; n < 9 && (micro.length || late.length); n++){ while (micro.length) micro.shift()(); const L = late; late = []; for (const f of L) if (f) f(); } }`;

// The song every case starts from. Track 03 (0 based) is a bus. "n": a phrase with notes, "c": commands only.
const SONG = `{ const P = (kind, seed) => { const p = freshPhrase(); for (let y = 0; y < 16; y += 4){ if (kind === 'n'){ p[y][0] = 48 + seed; p[y][IC] = seed % 8; } else { p[y][FX0] = seed % 5; p[y][FX0 + 1] = seed; } } return p; };
  const B = (cid, ...ps) => { S.chains[cid] = freshSect(); ps.forEach(([p, kind], i) => { S.chains[cid][i][0] = p; if (!S.phrases[p]) S.phrases[p] = P(kind, p); S.plen[p] = 16; }); };
  S = freshSong(); for (const r of S.song) r.fill(-1); S.chains = S.chains.map(() => null); S.phrases = S.phrases.map(() => null);
  B(0, [0, 'n']); B(1, [1, 'n']); B(2, [2, 'n'], [3, 'n'], [2, 'n']); B(5, [5, 'c']); B(6, [6, 'c']); B(0x10, [0x10, 'n']); B(9, [0, 'n']); S.phrases[0x20] = P('n', 7); S.plen[0x20] = 32; S.plpb[0x10] = 8; S.plen[0x10] = 24;
  const at = (y, t, v, mu) => { S.song[y][t] = v; if (mu) setBlockMute(y, t, true); };
  at(0, 0, 0); at(1, 0, 0, 1); at(0, 1, 1, 1); at(2, 2, 2); at(3, 1, 0); at(5, 0, 0x10, 1); at(0, 3, 6); at(0, MT, 5, 1); at(2, MT, 5); at(6, 2, 9); at(1, 9, 1); at(7, MT, 6, 1); at(4, 4, 0x10);
  S.secs = [{y:0, n:'A'}, {y:4, n:'B'}]; S.rcol = {2:3, 5:1}; S.bcol = {0x10:2};
  view = 'tracker'; tv = 'song'; cTrack = 0; cs.song.x = 0; cs.song.y = 0; cs.song.top = 0; selA = null; sxPicks = []; clip = null; undoReset(); arrSig = 'x'; dkFbSig = 'x'; }`;

// more: {real:[names], pre:PRE => text} from a test that needs more of the page (tests/helpers/view-page.js: paging, FOLLOW, the Pattern view, the real draw)
const codes = new Map();
function build(more = {}) {
  const f = parse('index.html'), REAL2 = REAL.concat(more.real || []), PRE2 = more.pre ? more.pre(PRE) : PRE, want = new Set(REAL2.filter(n => f.decl.has(n))), used = new Set(), text = [];
  const pre = new Set([...PRE2.matchAll(/[\s,]([A-Za-z_$]\w*) = /g)].map(m => m[1])), plainInit = d => d.node.init && /^(Literal|ArrayExpression|UnaryExpression|BinaryExpression|TemplateLiteral)$/.test(d.node.init.type) && !/[(`]|=>/.test(d.text) && d.text.length < 4000;
  for (const n of want) { const L = f.decl.get(n); if (L.length > 1) throw new Error(n + ' is declared ' + L.length + ' times'); 
    for (const x of free(L[0].node)) { used.add(x); if (f.decl.has(x) && !pre.has(x) && f.decl.get(x).length === 1 && plainInit(f.decl.get(x)[0])) want.add(x); } }   // (plain numbers, texts and lists come along by themselves)
  for (const d of [...want].map(n => f.decl.get(n)[0]).sort((a, b) => a.at - b.at)) if (!text.includes(d.text)) text.push(d.text);
  const stubs = [...used].filter(n => f.decl.has(n) && !want.has(n) && !pre.has(n) && n !== 'S').map(n => `var ${n} = () => undefined;`).join('\n');
  // const → let / function → as written, so a test can set a value; the order in the file is the order here
  return PRE2 + '\nvar S = null;\n' + stubs + '\n' + text.join('\n');
}
const hash = o => crypto.createHash('sha1').update(JSON.stringify(o)).digest('hex').slice(0, 8);
const plain = o => (o === undefined ? undefined : JSON.parse(JSON.stringify(o)));
function page(o = {}) {
  if (!codes.has(o.more)) codes.set(o.more, new vm.Script(build(o.more), { filename: 'song-edit-page.js' }));
  const c = vm.createContext({}); codes.get(o.more).runInContext(c);
  const ev = s => vm.runInContext(s, c);
  ev(SONG); ev(`SX.uniq = ${o.uniq !== false}; sectsOn = ${!!o.sects};`); if (o.setup) ev(o.setup); ev('undoReset(); flush(); said = []; draws = 0; saves = 0;');
  const look = () => plain(ev(`({song:S.song, chains:S.chains, phrases:S.phrases, plen:S.plen, plpb:S.plpb, rest:{secs:S.secs || null, rcol:S.rcol || null, bcol:S.bcol || null}, tfx:S.tfx, mix:S.mix,
    mute:S.song.map((r, y) => r.map((v, t) => t).filter(t => bmu(y, t))), all:JSON.stringify(S)})`));
  return { ev, async go(run) {
    const a = look(); let ret, threw; try { ret = ev(run); } catch (e) { threw = String(e && e.message || e); } await new Promise(r => setImmediate(r)); ev('flush()');   // (a dialog's answer arrives a moment later)
    const b = look(), out = {}, set = (k, v) => { if (v != null && !(Array.isArray(v) && !v.length) && !(v && typeof v === 'object' && !Array.isArray(v) && !Object.keys(v).length)) out[k] = v; };
    set('ret', ret === null || /^(number|boolean|string)$/.test(typeof ret) ? ret : undefined); set('threw', threw);
    set('cells', b.song.flatMap((r, y) => r.map((v, t) => (v !== a.song[y][t] ? `${y}:${t} ${a.song[y][t]}>${v}` : null)).filter(Boolean)));
    set('blocks', Object.fromEntries(b.chains.map((v, i) => [i, hash(v) !== hash(a.chains[i]) ? (v ? v.map(r => r[0]).filter(x => x >= 0).join(',') || 'empty' : null) : undefined]).filter(x => x[1] !== undefined)));
    set('phrases', Object.fromEntries(b.phrases.map((v, i) => [i, hash([v, b.plen[i], b.plpb[i]]) !== hash([a.phrases[i], a.plen[i], a.plpb[i]]) ? (v ? hash(v) : null) + `/${b.plen[i]}/${b.plpb[i]}` : undefined]).filter(x => x[1] !== undefined)));
    set('mutes', b.mute.map((L, y) => (hash(L) !== hash(a.mute[y]) ? `${y}: ${a.mute[y].join(' ') || '-'} > ${L.join(' ') || '-'}` : null)).filter(Boolean));
    if (hash(a.rest) !== hash(b.rest)) out.rest = b.rest;
    if (hash([a.tfx, a.mix]) !== hash([b.tfx, b.mix])) out.mix = hash([b.tfx, b.mix]);
    out.at = ev('[tv, cs.song.x, cs.song.y, cs.song.top || 0, cTrack, cSect, cPhrase].join(" ")'); set('sel', plain(ev('selA'))); set('picks', plain(ev('sxPicks')));
    set('clip', hash(plain(ev('clip')) || null) !== hash(null) ? hash(plain(ev('clip'))) : undefined); set('loop', plain(ev('loopArm')) || undefined);
    set('said', plain(ev('said'))); out.drawn = ev('draws > 0'); out.saved = ev('saves > 0'); if (ev('arrSig !== "x"')) out.arr = true; if (ev('dkFbSig !== "x"')) out.dock = true;
    set('undo', plain(ev('undo.past.map(e => e.k)')).join(''));
    if (a.all !== b.all) { ev('undoStep(-1); flush();'); out.undoBack = ev('JSON.stringify(S)') === a.all; ev('undoStep(1); flush();'); out.redo = ev('JSON.stringify(S)') === b.all; }
    return out;
  } };
}
module.exports = { page, EDIT };
