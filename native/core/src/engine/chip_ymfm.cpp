// ymfm (Aaron Giles, BSD-3-Clause; third_party/ymfm/src unchanged) behind ChipDev: dsp/ymfm/ymfm_wasm.cpp's chip classes, statement for statement (the page's ymfm.wasm is the reference).
// FM parts only (the ADPCM / SSG engines are never clocked). The wrapper reaches the chips' private FM engine through `#define private public` around ymfm's own headers, as the wasm wrapper does, so it can
// clock the FM engine without ymfm's DAC step. The standard headers ymfm includes come first, so the define reaches ymfm's classes only.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#define private public
#define protected public
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opz.h"
#undef private
#undef protected

#include "engine/chip_dev.h"

using namespace ymfm;

namespace thunder {
namespace {
inline int dacq(int x) {   // |x| < 512 exact; each doubling above drops one more LSB (shift 1 at 512 up to 6 at 16384); floor in two's complement
  const int a = x < 0 ? -x : x, s = a >= 16384 ? 6 : a >= 8192 ? 5 : a >= 4096 ? 4 : a >= 2048 ? 3 : a >= 1024 ? 2 : a >= 512 ? 1 : 0;
  return x & ~((1 << s) - 1);
}
inline int32_t clamp16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

ymfm_interface g_intf;   // the default interface (no ADPCM / PCM memory, no timers used)

// one object per chip family; frame() clocks the chip once and gives the pre-DAC left / right
struct YChip : ChipDev {
  bool twoPort = false, fp = true;   // a second register port (reg >= 0x100); has a floating-point DAC to model
  double clock = 0, rate_ = 0; int dacmode = 0;
  virtual void wr(uint32_t off, uint8_t v) = 0;
  virtual void fr(int32_t* l, int32_t* r) = 0;
  void write(uint32_t reg, uint32_t v) override { const uint32_t off = (reg >= 0x100 && twoPort) ? 2 : 0; wr(off, (uint8_t)reg); wr(off + 1, (uint8_t)v); }
  void dac(uint32_t mode) override { dacmode = mode ? 1 : 0; }
  double rate() const override { return rate_; }
  void frame(float* l, float* r) override {
    int32_t a = 0, b = 0;
    fr(&a, &b); if (fp && !dacmode) { a = dacq(a); b = dacq(b); }
    *l = (float)a * (1.0f / 32768.0f); *r = (float)b * (1.0f / 32768.0f);
  }
};

template <class C> struct Opl : YChip {   // YM3526, YM3812: one mono output
  C c;
  explicit Opl(double clk) : c(g_intf) { fp = true; clock = clk; c.reset(); rate_ = c.sample_rate((uint32_t)clk); }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(C::fm_engine::ALL_CHANNELS);
    typename C::fm_engine::output_data o; c.m_fm.output(o.clear(), 1, 32767, C::fm_engine::ALL_CHANNELS);
    *l = *r = clamp16(o.data[0]);
  }
};
struct Opl3 : YChip {   // YMF262: outputs A and B are left / right
  ymf262 c;
  Opl3() : c(g_intf) { twoPort = true; fp = true; clock = 14318181; c.reset(); rate_ = c.sample_rate((uint32_t)clock); }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(ymf262::fm_engine::ALL_CHANNELS);
    ymf262::fm_engine::output_data o; c.m_fm.output(o.clear(), 0, 32767, ymf262::fm_engine::ALL_CHANNELS);
    *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
  }
};
struct Opll : YChip {   // YM2413: built-in 9-bit DAC (9 bits per channel, summed over the 9 time slots); no separate DAC to model
  ym2413 c;
  Opll() : c(g_intf, nullptr) { fp = false; clock = 3579545; c.reset(); rate_ = c.sample_rate((uint32_t)clock); }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(ym2413::fm_engine::ALL_CHANNELS);
    ym2413::fm_engine::output_data o; c.m_fm.output(o.clear(), 5, 256, ym2413::fm_engine::ALL_CHANNELS);
    *l = (o.data[0] * 128) / 9; *r = (o.data[1] * 128) / 9;
  }
};
struct Opn : YChip {   // YM2203: the FM engine only, one FM frame per call; mono
  ym2203 c;
  Opn() : c(g_intf) { fp = true; clock = 3579545; c.reset(); rate_ = clock / 72; }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(ym2203::fm_engine::ALL_CHANNELS);
    ym2203::fm_engine::output_data o; c.m_fm.output(o.clear(), 0, 32767, ym2203::fm_engine::ALL_CHANNELS);
    *l = *r = clamp16(o.data[0]);
  }
};
struct Opna : YChip {   // YM2608: FM only, stereo
  ym2608 c;
  Opna() : c(g_intf) { twoPort = true; fp = true; clock = 7987200; c.reset(); rate_ = clock / 144; }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(ym2608::fm_engine::ALL_CHANNELS);
    ym2608::fm_engine::output_data o; c.m_fm.output(o.clear(), 1, 32767, ym2608::fm_engine::ALL_CHANNELS);
    *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
  }
};
struct Opnb : YChip {   // YM2610: FM channels 1, 2, 4, 5 only (ymfm's default mask), no ADPCM; stereo
  ym2610 c;
  Opnb() : c(g_intf) { twoPort = true; fp = true; clock = 8000000; c.reset(); rate_ = clock / 144; }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(c.m_fm_mask);
    ym2610::fm_engine::output_data o; c.m_fm.output(o.clear(), 1, 32767, c.m_fm_mask);
    *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
  }
};
template <class C> struct Opn2 : YChip {   // YM2612 / YM3438: ymfm's own generate(): the chip's 9-bit DAC and (YM2612) its discontinuity are inside it; the DAC row does nothing
  C c;
  Opn2() : c(g_intf) { twoPort = true; fp = false; clock = 7670454; c.reset(); rate_ = c.sample_rate((uint32_t)clock); }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override { typename C::output_data o; c.generate(&o); *l = o.data[0]; *r = o.data[1]; }
};
template <class C> struct Opm : YChip {   // YM2151, YM2414: stereo, 14-bit sum
  C c;
  Opm() : c(g_intf) { fp = true; clock = 3579545; c.reset(); rate_ = c.sample_rate((uint32_t)clock); }
  void wr(uint32_t o, uint8_t v) override { c.write(o, v); }
  void fr(int32_t* l, int32_t* r) override {
    c.m_fm.clock(C::fm_engine::ALL_CHANNELS);
    typename C::fm_engine::output_data o; c.m_fm.output(o.clear(), 0, 32767, C::fm_engine::ALL_CHANNELS);
    *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
  }
};
}  // namespace

ChipDev* chip_make_ymfm(uint32_t id) {
  switch (id) {
    case 0: return new (std::nothrow) Opl<ym3526>(3579545);
    case 1: return new (std::nothrow) Opl<ym3812>(3579545);
    case 2: return new (std::nothrow) Opl3();
    case 3: return new (std::nothrow) Opll();
    case 4: return new (std::nothrow) Opn();
    case 5: return new (std::nothrow) Opna();
    case 6: return new (std::nothrow) Opnb();
    case 7: return new (std::nothrow) Opn2<ym2612>();
    case 8: return new (std::nothrow) Opn2<ym3438>();
    case 9: return new (std::nothrow) Opm<ym2151>();
    case 10: return new (std::nothrow) Opm<ym2414>();
    default: return nullptr;
  }
}
}  // namespace thunder
