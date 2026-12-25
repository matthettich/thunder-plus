// The STEM track effect (StemCore of index.html, "STEM (phase 5 stage S2)", type 'stem', id 104): LOW CUT, HIGH CUT (each a 12 dB/oct Butterworth TPT state-variable
// filter blended in by a wet share), then the level. Every value ramps linearly over 5 ms; the first block takes its values at once; at gain 1 with both cuts off and
// nothing ramping the block is not touched (bit for bit). THE JS IS THE SPECIFICATION (the rules of clkcores.h: doubles in the JS's order, float32 only for the block).
// No latency, no tail, no allocation at all.
#ifndef THUNDER_FX_STEMCORE_H
#define THUNDER_FX_STEMCORE_H

namespace thunder {

struct StemDp { double gain = 1, lc = 0, hc = 0; };   // the mapped parameters: linear gain, the cuts' Hz (0: off)

class StemCore {
 public:
  explicit StemCore(double sr);
  StemCore(const StemCore&) = delete; StemCore& operator=(const StemCore&) = delete;
  void process(float* L, float* R, int n, const StemDp& p);
  void feed() { for (auto& c : z_) for (double& v : c) v = 0; }   // the slot is off: the filters forget
 private:
  struct Ramp { double a, b; int i; };
  double at(const Ramp& r, int i) const { return i >= n_ ? r.b : r.a + (r.b - r.a) * ((double)i / n_); }
  void to(Ramp& r, double v);
  void snap(Ramp& r, double v) { r.a = r.b = v; r.i = n_; }
  void cut(Ramp& g, Ramp& mix, double hz);
  double sr_;
  int n_;
  bool first_ = true;
  Ramp gain_, hpG_, hpMix_, lpG_, lpMix_;
  double z_[2][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}};   // per channel: high pass ic1, ic2, low pass ic1, ic2
};

}  // namespace thunder
#endif
