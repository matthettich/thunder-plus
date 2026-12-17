// U23: the freshLayer fields of the layer types click, wavetable, pd, chip, supersaw, pwm, sample (with its loop and the vintage modes) and grains. Included by engine.h (EngLayer::u23).
// click, pd, chip and supersaw read only a / b; the rest of the fields are the wavetable's (wt*), the sample's (vint*, lp*) and the sample itself. THE SAMPLE IS THE CALLER'S: a layer
// points at float data it does not own (the JS layer's `sample.data`, a Float32Array, and `sample.sr`); nothing here copies or frees it. A null / empty sample is a layer that is silent
// (sample, grains) or plays the built-in cymbal (pwm), as in the JS.
#ifndef THUNDER_ENGINE_LAYER_PARAMS_H
#define THUNDER_ENGINE_LAYER_PARAMS_H
#include <cstddef>

namespace thunder {
struct EngU23 {
  double wtBend = 0, wtUni = 1, wtSpread = 0.3, wtSub = 0, wtNoise = 0;       // wavetable
  double vint = 0, vintF = 0.5;                                                  // sample: the vintage sampler mode (0 = clean) and its colour
  double lpMode = 0, lpS = 0, lpE = 1, lpX = 0.05;                               // sample: loop mode (0 none, 1 forward with crossfade, else ping-pong), start, end, crossfade
  const float* smp = nullptr; size_t smpLen = 0; double smpSr = 48000;          // L.sample.data / .sr (not owned)
};
// FM OPL (web build 837, index.html OPL_FIELDS / OPL_OPD): the layer fields o1M..o4V (12 per operator, in the order M W L K A D S R E Q T V) and oAmD / oVbD. An absent field keeps the web default (what
// the JS's `fld` reads for a null / undefined / NaN one).
struct EngOpl {
  double oAmD = 0, oVbD = 0;
  double op[4][12] = {{2, 0, 22, 0, 15, 5, 4, 6, 0, 0, 0, 0}, {1, 0, 0, 0, 15, 4, 3, 6, 0, 0, 0, 0}, {1, 0, 20, 0, 15, 5, 4, 6, 0, 0, 0, 0}, {1, 0, 0, 0, 15, 4, 3, 6, 0, 0, 0, 0}};
};
// The chip layers (web builds 846-851: nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm; layer_chips.h). NaN = the key is absent: the JS then reads its default (OPN_OPD / OPM_OPD / OPM_VOICE / the chip default).
// The OPL operators of nkopl / ymopl / ymopll are EngOpl's (o1M..o4V). oDac / yoC are read as the JS reads them (`L.oDac | 0`, ymInt(L.yoC, 0, 2, 2)); n* / m* are the OPN / OPM layers' fields.
struct EngChip {
  double oDac = NAN, yoC = NAN;                 // nkopl / ymopl: DAC (0 = the chip's, 1 = clean), the ymfm chip 0 OPL / 1 OPL2 / 2 OPL3
  double n[4][11], nLfo = NAN, nAms = NAN, nFms = NAN, nDac = NAN, ynC = NAN, ynD = NAN;   // n1M..n4G (OPN_OPK: M D L K A R S E Q T G), nkopn2 / ymopn
  double m[4][11], mv[10], ymC = NAN, mW[4];    // m1M..m4T (OPM_OPK: M D E L K A R S Y Q T), mChp mDac mLfr mLfw mPmd mAmd mPms mAms mNoi mNfq (mv, in that order), ymC, m1W..m4W; nkopm / ymopm
  EngChip() { for (auto& r : n) for (double& x : r) x = NAN; for (auto& r : m) for (double& x : r) x = NAN; for (double& x : mv) x = NAN; for (double& x : mW) x = NAN; }
};
}  // namespace thunder
#endif
