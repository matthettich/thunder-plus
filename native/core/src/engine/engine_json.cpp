#include "engine/engine_json.h"
#include "engine/layers.h"
#include "engine/padfx.h"
#include "engine/layer_pe.h"
#include "song/song.h"

#include <cmath>

namespace thunder {
namespace {
inline void num(Json j, std::string_view k, double& d) { Json v = j.get(k); if (v.isNum()) d = v.asNum(); }
// a saved `...L` number (index.html envLinesOf: `o[k + 'L'] != null ? +o[k + 'L'] || 0 : msLines(..)`): null / absent = the key is absent (NaN); a number as is; a boolean 0 / 1 (the JS's +x). Anything else (a string,
// an array of one number) the JS's `+x || 0`: a numeric string counts, anything non-numeric is 0.
inline double lnum(Json j, std::string_view k) { Json v = j.get(k); if (v.missing() || v.isNull()) return kEngNoLines; const double x = song_js_plus(v); return x != x ? 0 : x; }   // +x || 0
inline bool unitL(Json j, std::string_view k) { Json v = j.get(k); return v.isStr() && v.asStr() == "l"; }
}

// The chip layers' fields (index.html OPL_FIELDS / OPN_FIELDS / OPM_FIELDS, ymoEnsure / ymnEnsure / ymmEnsure). A key that is absent or null keeps the JS's default (NaN here); the few the JS reads as `+x` (ymInt: the chip
// pickers yoC / ynC / ymC, the OPZ waves m1W..m4W) read a saved null as 0, as `+null` is.
namespace {
inline void numPlus(Json j, std::string_view k, double& d) { Json v = j.get(k); if (v.missing()) return; if (v.isNull()) d = 0; else if (v.isNum()) d = v.asNum(); else if (v.isBool()) d = v.asBool() ? 1 : 0; }
}
void eng_layer_chip_from_json(EngLayer& L, Json j) {
  const LType t = L.type; EngChip& C = L.chip;
  if (t == LType::Nkopl || t == LType::Ymopl || t == LType::Ymopll) {   // the FM OPL operators (o1M..o4V, oAmD, oVbD) and the DAC / chip pickers
    static const char* const kK = "MWLKADSREQTV"; num(j, "oAmD", L.opl.oAmD); num(j, "oVbD", L.opl.oVbD);
    for (int k = 0; k < 4; k++) for (int i = 0; i < 12; i++) { const char key[4] = {'o', (char)('1' + k), kK[i], 0}; num(j, key, L.opl.op[k][i]); }
    num(j, "oDac", C.oDac); numPlus(j, "yoC", C.yoC);
  }
  if (t == LType::Nkopn2 || t == LType::Ymopn) {   // n1M..n4G (OPN_OPK), nLfo nAms nFms nDac, ynC ynD
    static const char* const kK = "MDLKARSEQTG"; num(j, "nLfo", C.nLfo); num(j, "nAms", C.nAms); num(j, "nFms", C.nFms); num(j, "nDac", C.nDac); numPlus(j, "ynC", C.ynC); num(j, "ynD", C.ynD);
    for (int k = 0; k < 4; k++) for (int i = 0; i < 11; i++) { const char key[4] = {'n', (char)('1' + k), kK[i], 0}; num(j, key, C.n[k][i]); }
  }
  if (t == LType::Nkopm || t == LType::Ymopm) {   // m1M..m4T (OPM_OPK), mChp mDac mLfr mLfw mPmd mAmd mPms mAms mNoi mNfq, ymC, m1W..m4W
    static const char* const kK = "MDELKARSYQT", *const kV[10] = {"mChp", "mDac", "mLfr", "mLfw", "mPmd", "mAmd", "mPms", "mAms", "mNoi", "mNfq"};
    for (int i = 0; i < 10; i++) num(j, kV[i], C.mv[i]);
    numPlus(j, "ymC", C.ymC);
    for (int k = 0; k < 4; k++) { for (int i = 0; i < 11; i++) { const char key[4] = {'m', (char)('1' + k), kK[i], 0}; num(j, key, C.m[k][i]); } const char w[4] = {'m', (char)('1' + k), 'W', 0}; numPlus(j, w, C.mW[k]); }
  }
}

void eng_layer_from_json(EngLayer& L, Json j) {
  Json t = j.get("type"); if (t.isStr()) { const std::string_view s = t.asStr(); L.type = eng_layer_type(s.data(), s.size()); }
  Json on = j.get("on"); if (on.isBool()) L.on = on.asBool();
  Json md = j.get("mode"); if (md.isStr()) L.adsr = md.asStr() == "ADSR";
  num(j, "a", L.a); num(j, "b", L.b); num(j, "level", L.level); num(j, "tune", L.tune); num(j, "fine", L.fine); num(j, "pAmt", L.pAmt); num(j, "pDec", L.pDec);
  num(j, "atk", L.atk); num(j, "hold", L.hold); num(j, "dec", L.dec); num(j, "sus", L.sus); num(j, "rel", L.rel);
  num(j, "lpCut", L.lpCut); num(j, "lpRes", L.lpRes); num(j, "lpEnv", L.lpEnv); num(j, "hpCut", L.hpCut); num(j, "hpRes", L.hpRes); num(j, "hpEnv", L.hpEnv);
  num(j, "fAtk", L.fAtk); num(j, "fDec", L.fDec); num(j, "delay", L.delay); num(j, "burst", L.burst); num(j, "spacing", L.spacing); num(j, "seed", L.seed);
  L.aLines = unitL(j, "aU"); L.fLines = unitL(j, "fU");   // web #259: times in lines (the ms above stay as saved)
  { static const char* const kA[4] = {"atkL", "holdL", "decL", "relL"}, *const kF[2] = {"fAtkL", "fDecL"}; for (int i = 0; i < 4; i++) L.aL[i] = lnum(j, kA[i]); for (int i = 0; i < 2; i++) L.fL[i] = lnum(j, kF[i]); }
  eng_layer_u23_from_json(L, j);
  eng_layer_chip_from_json(L, j);   // the chip layers (nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm)
  if (L.type == LType::Opl) {   // FM OPL: o1M..o4V, oAmD, oVbD (absent keeps the web default)
    static const char* const kK = "MWLKADSREQTV"; num(j, "oAmD", L.opl.oAmD); num(j, "oVbD", L.opl.oVbD);
    for (int k = 0; k < 4; k++) for (int i = 0; i < 12; i++) { const char key[4] = {'o', (char)('1' + k), kK[i], 0}; num(j, key, L.opl.op[k][i]); }
  }
  eng_layer_pe_from_json(L, j);   // U25 (a no-op without the library)
}

void eng_fx_from_json(EngFx& f, Json j) {
  const std::string_view t = j.str("type");
  f.kind = t == "degrade" ? EngFx::Kind::Degrade : t == "reson" ? EngFx::Kind::Reson : t == "pdelay" ? EngFx::Kind::PitchDelay : t == "preverb" ? EngFx::Kind::PitchReverb : EngFx::Kind::Other;
  pad_fx_parse(f, j);   // PFX: the library effects (Kind::Lib)
  f.on = j.boolean("on", true);
  num(j, "bits", f.bits); num(j, "rate", f.rate); num(j, "noise", f.noise); num(j, "color", f.color); num(j, "follow", f.follow); num(j, "dry", f.dry); num(j, "wet", f.wet);
  num(j, "note", f.note); num(j, "chord", f.chord); num(j, "decay", f.decay); num(j, "bright", f.bright); num(j, "mode", f.mode); num(j, "spread", f.spread); num(j, "mix", f.mix);
  num(j, "time", f.time); num(j, "fb", f.fb); num(j, "pitch", f.pitch); num(j, "pitch2", f.pitch2); num(j, "tone", f.tone); num(j, "size", f.size); num(j, "wow", f.wow);
  // JSON null is not undefined (hardening, 17 Nov; HARDENING-NOTES.md, B1-4): JSON.stringify writes null for a NaN, so a saved null reaches the JS as `null`, and `null` is 0 in every sum (3 + null * 4 = 3: a valid tail)
  // where undefined is NaN. A key that is absent stays NaN (undefined). For the pitch effects: time, fb, tone, mix and mode are only ever summed, multiplied, compared (<, >) or `| 0`'d in PitchFxCore / its tail, where null is
  // exactly 0, so they become 0. size is `f.size != null ? f.size : 0.6` for the core (null and undefined both give 0.6: NaN here already does) but 0 in the tail, so it keeps NaN and a flag. pitch keeps NaN: PitchFxCore
  // tests `p.pitch !== 0` in Time-Reverse mode, where null is not 0 (not made equal here: said in the notes).
  f.sizeNull = j.get("size").isNull();
  if (f.kind == EngFx::Kind::PitchDelay || f.kind == EngFx::Kind::PitchReverb) {
    if (j.get("time").isNull()) f.time = 0; if (j.get("fb").isNull()) f.fb = 0; if (j.get("tone").isNull()) f.tone = 0; if (j.get("mix").isNull()) f.mix = 0; if (j.get("mode").isNull()) f.mode = 0;
  }
}

bool eng_voice_from_json(EngVoice& V, Json v, Json layers, Json fx) {
  num(v, "level", V.level); num(v, "tune", V.tune); num(v, "drive", V.drive); num(v, "gate", V.gate); num(v, "len", V.len); num(v, "tail", V.tail);
  num(v, "gPAmt", V.gPAmt); num(v, "gPDec", V.gPDec); num(v, "gLpCut", V.gLpCut); num(v, "gLpRes", V.gLpRes); num(v, "gLpEnv", V.gLpEnv); num(v, "gFAtk", V.gFAtk); num(v, "gFDec", V.gFDec);
  Json ao = v.get("gAmpOn"); if (ao.isBool()) V.gAmpOn = ao.asBool(); else if (ao.isNum()) V.gAmpOn = ao.asNum() != 0;
  Json gm = v.get("gMode"); if (gm.isStr()) V.gAdsr = gm.asStr() == "ADSR";
  V.gLines = unitL(v, "gU"); { static const char* const kG[4] = {"gAtkL", "gHoldL", "gDecL", "gRelL"}; for (int i = 0; i < 4; i++) V.gL[i] = lnum(v, kG[i]); }   // web #259
  num(v, "gAtk", V.gAtk); num(v, "gHold", V.gHold); num(v, "gDec", V.gDec); num(v, "gSus", V.gSus); num(v, "gRel", V.gRel); num(v, "gAmpAmt", V.gAmpAmt);
  static const char* const kRate[3] = {"lfo1Rate", "lfo2Rate", "lfo3Rate"}, *const kShape[3] = {"lfo1Shape", "lfo2Shape", "lfo3Shape"}, *const kDepth[3] = {"lfo1Depth", "lfo2Depth", "lfo3Depth"}, *const kSync[3] = {"lfo1Sync", "lfo2Sync", "lfo3Sync"};
  static const char* const kA[3] = {"env1A", "env2A", "env3A"}, *const kD[3] = {"env1D", "env2D", "env3D"}, *const kS[3] = {"env1S", "env2S", "env3S"}, *const kR[3] = {"env1R", "env2R", "env3R"};
  for (int i = 0; i < 3; i++) { num(v, kRate[i], V.lfoRate[i]); num(v, kShape[i], V.lfoShape[i]); num(v, kDepth[i], V.lfoDepth[i]); num(v, kSync[i], V.lfoSync[i]);
    num(v, kA[i], V.envA[i]); num(v, kD[i], V.envD[i]); num(v, kS[i], V.envS[i]); num(v, kR[i], V.envR[i]); }
  num(v, "seqRate", V.seqRate); num(v, "seqDepth", V.seqDepth); num(v, "seqSync", V.seqSync);
  Json sq = v.arr("seq"); if (sq.isArr()) for (size_t i = 0; i < 32; i++) { Json e = sq.at(i); V.seq[i] = e.isNum() ? e.asNum() : 0; }
  static const char* const kDst[7] = {"r1dst", "r2dst", "r3dst", "r4dst", "r5dst", "r6dst", "r7dst"}, *const kAmt[7] = {"r1amt", "r2amt", "r3amt", "r4amt", "r5amt", "r6amt", "r7amt"};
  for (int i = 0; i < 7; i++) { num(v, kDst[i], V.rdst[i]); num(v, kAmt[i], V.ramt[i]); }
  if (layers.size() > (size_t)kEngLayers || fx.size() > (size_t)kEngFx) return false;
  for (size_t i = 0; i < layers.size(); i++) eng_layer_from_json(V.layers[i], layers.at(i));
  V.nFx = (int)fx.size();
  for (size_t i = 0; i < fx.size(); i++) eng_fx_from_json(V.fx[i], fx.at(i));
  return true;
}

}  // namespace thunder
