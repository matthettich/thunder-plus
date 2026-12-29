// THE PAGE'S CURSOR, PAGING AND FOLLOW, RUN FOR REAL (code-quality plan, D2): the real draw(), Arrange's paging, FOLLOW, the ALT moves, Alt+A and the Pattern view, on the small song of
// song-edit.js with a stand-in screen. Arrange is a grid of 20 px rows (ROWS of them fit), its scroll position is a number; every other element takes anything and answers nothing.
//
//   const p = viewPage({beside:true, pattern:true});  p.do('move(0, 1)');  p.at()  →  {tv, x, y, top, pg, scroll, track, phrase, keys, shown}
'use strict';
const acorn = require('acorn');
const { page } = require('./song-edit');
const REAL = `draw keyCoDraw viewSync arrV move moveFx pCols songEndKey songToTop songJump songViewRows optDir phraseGrid shiftAltArrow songGridDir otherPatStep PATSTEP_V padArrStep followPhraseBlock phraseBlockAt phShown phShownGo
playhead litRows gridLit arrHostSync arrHostSeen focusT asongOn followPlay posLive posNow noteStep fpHome fpMem curKey arrFollowPage arrPageTop arrAheadFor arrAhead ARR_KEEP arrWrapRow handsOn markHands FOLLOW_HOLD ARR_IDLE
arrHandT arrActT arrTouchT workT navT arrKeepOff arrLastY arrLookY arrKeepRow apTop apFocus apFollow apKey apAsSong apRun apBack apArrOk apStripOk apOk apAfterDraw apOn apPin apSel apSong apIn apWent apLastKey apHost apHold apDirty apReady apF
arrBack arrSnap arrSnapPut arrBackLive arrBackGo arrKeyToggle arrAlign arrRowAt arrRowTop arrRowH arrRows arrIgnore arrUserT arrCursorMoved arrCurToPlay pvArrToPlay curToPlay stopToPlayhead saveCur loadCur resetCursors CUK VIEWS MID midV
pvLines pvLinesIn pvLineRow pvShowSync pvAlign pvHas pvPend pvSectRow pvPhraseIn pvBlock pvUses pvUsesLast pvNotes pvSongNotes pvColsOf pvW pvNear pvOrder pvSongUsed pvUsedMemo pvNextTrack pvMoveX pvTab pvGo pvRow pvFollow pvLay pvMap pvLit pvPlayMark
pvSp pvLnEls pvRows pvFold pvFx pvTk pvFitS pvCell h2 h3 d2 stepDec h2x songGrid rowCol trackWin winTrk phraseToCursor phraseInfo PK songShown VNAME dims rsel songFollowFrom trkTip trkSub trkLab trkKind tName tCol hKey gridHTML gridLines psetHTML
gridTopRaf layoutSig arrSoon arrFast arrMark patNavOn stopArrOn stopCurOn patRow patCur loopPat loopSel followMode followOn last PV_RH_MIN`.split(/\s+/);

const VR = 16;
// (song-edit.js's stand-ins, less the ones that are real or set again here)
const PRE = base => {
  const drop = new Set(REAL.concat('arrRows performance document localStorage pvActive dkTrack isMobile'.split(' '))), out = [];
  for (const st of acorn.parse(base, { ecmaVersion: 'latest' }).body) {
    if (st.type !== 'VariableDeclaration') { out.push(base.slice(st.start, st.end)); continue; }
    const L = st.declarations.filter(d => !drop.has(d.id.name)).map(d => base.slice(d.start, d.end)); if (L.length) out.push('var ' + L.join(', ') + ';'); }
  return out.join('\n') + `
  var T = 1e6, performance = {now:() => T}, store = {}, localStorage = {getItem:k => k in store ? store[k] : null, setItem(k, v){ store[k] = String(v); }}, dkTrack = () => focusT();
  // An element that takes anything: every property is another one, a call answers one, a number is 0
  var any = () => { const o = {}, p = new Proxy(function(){}, {get:(t, k) => k === Symbol.toPrimitive ? () => 0 : k === Symbol.iterator ? function*(){} : k in o ? o[k] : k === 'children' || k === 'childNodes' ? [] : k === 'length' ? 0
      : k === 'querySelectorAll' ? () => [] : k === 'querySelector' || k === 'closest' || k === 'nextElementSibling' ? () => null : k === 'textContent' || k === 'innerHTML' ? '' : /^(client|offset|scroll)(Width|Height|Top|Left)$/.test(k) ? 400 : (o[k] = any()), set:(t, k, v) => { o[k] = v; return true; },
      has:() => true, apply:() => any()}); return p; };
  var els = {}, $ = id => els[id] || (els[id] = any()), document = any(), scr = any(), grid = any(), arrEl = any(), innerWidth = 1600, innerHeight = 1000, el = () => any(), CSS = any(), rafs = [], requestAnimationFrame = f => rafs.push(f), cancelAnimationFrame = i => { if (i > 0) rafs[i - 1] = null; };
  var ARRVR = ${VR}, beside = true, pattern = false, arrGrid = {classList:any(), style:any(), closest:() => null, querySelector:() => null, querySelectorAll:() => [], scrollTop:0, clientHeight:ARRVR * 20 + 3, scrollHeight:256 * 20, offsetParent:{}, children:Array.from({length:256}, (_, i) => ({classList:{contains:() => true, add(){}, remove(){}}, querySelector:() => null, getBoundingClientRect:() => ({top:i * 20 - arrGrid.scrollTop, height:20}), offsetTop:i * 20}))};
  var apPanel = () => beside, pvActive = () => pattern && view === 'tracker' && tv === 'phrase', arrSideMaster = () => true, isMobile = () => false, drawArr = () => { draws++; try { arrAlign(); } catch(e){ said.push('arrAlign: ' + e.message); } }, rowsOf = () => [], arrMode = 1;
  var apPinB = any(), apTagEl = any(), apStripEl = any(), pvB = any();
  var setView = v => { view = v; }, setArr = m => { arrMode = m; }, go = v => { tv = v; draw(); }, info = () => '', fitCheck = () => false, groupBoxes = () => {}, HINT = {}, HINTK = {}, HINT_OLD = {}, hintFit = () => {}, pvInfo = () => '', pvHint = () => '', pvVR = () => 16, ppActive = () => false, ufActive = () => false;
  var esc = String, setText = () => {}, bpmTxt = String, ico = () => '', fxCount = () => 0, chainsTracks = () => [], playKeySwap = () => true, fmtLen = () => '', COARSE = false, COARSE_PT = false, playDraw = false, sdrag = null, drag = null, scrAdd = () => {}, patFit = () => {}, sxLaneDraw = () => {}, nbOn = false, sckUsesOf = () => [], chnTx = () => '--', fxShort = () => '', fxList = () => '', mstOn = () => false, isPolyT = t => t >= 8 && t < NT;`;
};
const MORE = { real: REAL, pre: PRE };
const mores = new Map();   // (o.real: more of the page run for real, for one test file)
const more = names => { if (!names) return MORE; const k = names.join(' '); if (!mores.has(k)) mores.set(k, { real: REAL.concat(names), pre: PRE }); return mores.get(k); };

function viewPage(o = {}) {
  const p = page({ more: more(o.real) });
  p.ev(`busPlan.m = {on:false, v:null}; apReady = true; beside = ${o.beside !== false}; pattern = ${!!o.pattern}; followMode = ${o.follow == null ? 0 : o.follow}; apF = null; apSel = null; arrBack = null; workT = arrActT = arrHandT = arrTouchT = navT = -1e9; T = 1e6;
    for (let y = 8; y < 120; y++) S.song[y][y % 3] = [0, 1, 0x10][y % 3];`);   // (a song long enough to page: rows 8 to 119, one block each)
  p.ev(o.setup || `tv = '${o.tv || 'phrase'}'; cTrack = 0; cPhrase = 0; cSect = 0; draw(); flush();`);
  p.ev('undoReset(); said = [];');
  p.do = s => { const r = p.ev(s); p.ev('flush(); { const L = rafs; rafs = []; for (const f of L) if (f) f(); }'); return r; };
  p.at = () => JSON.parse(p.ev(`JSON.stringify({tv, x:cs.song.x, y:cs.song.y, top:cs.song.top, pg:!!cs.song.pg, scroll:arrGrid.scrollTop / 20, track:cTrack, phrase:cPhrase, keys:apF, shown:pvActive() && pvLay ? pvLay.y : null,
    marks:pvActive() ? [...pvLit.keys()].map(k => 't' + ((k & 0xfffff) >> 9) + (k >> 20 ? ' dim' : ' lit')).sort() : []})`));
  // The same as one line: "phrase 1,29 top 22 t1 p1 keys arr shows 28" (x,y the song cursor, "paged": the playhead turned the page, "shows": the song row the Pattern view draws)
  p.line = () => { const a = p.at(); return `${a.tv} ${a.x},${a.y} top ${a.top}${a.pg ? ' paged' : ''}${a.scroll !== a.top ? ' scrolled ' + a.scroll : ''} t${a.track} p${a.phrase}${a.keys ? ' keys ' + a.keys : ''}${a.shown != null ? ' shows ' + a.shown : ''}${a.marks.length ? ' ' + a.marks.join(' ') : ''}`; };
  // The song playing: every track at its last block at or above the row (as the sequencer reports it), then what a frame does with it
  p.play = (row, step = 0) => { p.ev(`tp.on = true; tp.mode = 'song'; tp.pos = []; { const row = ${row}; for (let t = 0; t <= MT; t++){ const c = S.song[row] ? S.song[row][t] : -1; if (c >= 0){ const f = firstPhrase(c); tp.pos[t] = {row, sect:c, phrase:f, step:${step}, cr:0}; } } }`); p.do('followPlay(); draw();'); return p.at(); };
  p.wait = ms => p.ev(`T += ${ms}`);
  return p;
}
module.exports = { viewPage, VR };
