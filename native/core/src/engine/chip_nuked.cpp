// The Nuked chips behind ChipDev: dsp/nuked-opl3/nuked_wasm.c, dsp/nuked-opn2/nuked_wasm.c and dsp/nuked-opm/nuked_wasm.c, in C++ (the same statements; the page's wasm modules are the reference).
// The libraries (LGPL-2.1+, unmodified, third_party/nuked-*) are SHARED libraries: this file only calls their public C API (opl3.h, ym3438.h, opm.h).
#include <cstdint>
#include <cstring>
#include <mutex>
#include <new>

#include "engine/chip_dev.h"
extern "C" {
#include "opl3.h"
#include "ym3438.h"
#include "opm.h"
}

namespace thunder {
namespace {
// the floor-truncating floating-point DAC (YAC512 / YM3012): |x| < 512 exact; each doubling above drops one more LSB (shift 1 at 512, up to 6 at 16384); floor in two's complement
inline int dacq(int x) {
  const int a = x < 0 ? -x : x, s = a >= 16384 ? 6 : a >= 8192 ? 5 : a >= 4096 ? 4 : a >= 2048 ? 3 : a >= 1024 ? 2 : a >= 512 ? 1 : 0;
  return x & ~((1 << s) - 1);
}
inline int32_t clamp16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

// ---- Nuked OPL3 -------------------------------------------------------------------------------------------------------------------------------------------
// opl3.c fills its panpot table on the first OPL3_Reset (a static, no lock): the first resets are serialised so two threads do not write it at once.
std::mutex g_opl3Mu;
struct NukedOpl3 : ChipDev {
  opl3_chip chip; int dacmode = 1;
  explicit NukedOpl3(uint32_t rate) { std::lock_guard<std::mutex> g(g_opl3Mu); OPL3_Reset(&chip, rate); }
  void write(uint32_t reg, uint32_t v) override { OPL3_WriteReg(&chip, (uint16_t)reg, (uint8_t)v); }
  void dac(uint32_t mode) override { dacmode = (int)mode; }
  double rate() const override { return 14318180.0 / 288; }
  void frame(float* l, float* r) override {
    int16_t s[2]; OPL3_Generate(&chip, s);
    if (dacmode) { *l = (float)dacq(s[0]) * (1.0f / 32768.0f); *r = (float)dacq(s[1]) * (1.0f / 32768.0f); }
    else { *l = (float)s[0] * (1.0f / 32768.0f); *r = (float)s[1] * (1.0f / 32768.0f); }
  }
};

// ---- Nuked OPN2 -------------------------------------------------------------------------------------------------------------------------------------------
// ym3438.c keeps the chip type (YM2612 or YM3438) in a file-level static: every library call is made with it set for THIS chip, under one lock (the web module sets it before every frame as well).
std::mutex g_opn2Mu;
struct NukedOpn2 : ChipDev {
  ym3438_t chip; int dacmode = 0;
  float pend[512][2]; int pn = 0, pr = 0;   // frames made while registers were written (ring)
  float dcl = 0, dcr = 0;                   // Clean: the chip's constant offset: a slow average, taken out
  int clk = 0; int32_t accl = 0, accr = 0;  // clocks done inside write: part of a frame
  void applyType() { OPN2_SetChipType(dacmode == 0 ? ym3438_mode_ym2612 : 0); }
  NukedOpn2() { std::lock_guard<std::mutex> g(g_opn2Mu); applyType(); OPN2_Reset(&chip); }
  void conv(int32_t l, int32_t r, float* ol, float* orr) {
    float a = (float)l * (1.0f / 32768.0f), b = (float)r * (1.0f / 32768.0f);
    if (dacmode == 2) { dcl += (a - dcl) * 0.001f; dcr += (b - dcr) * 0.001f; a -= dcl; b -= dcr; }
    *ol = a; *orr = b;
  }
  void wclock() {
    Bit16s b[2]; applyType(); OPN2_Clock(&chip, b); accl += b[0]; accr += b[1];
    if (++clk == 24) {
      if (pn - pr < 512) { float l, r; conv(accl, accr, &l, &r); pend[pn & 511][0] = l; pend[pn & 511][1] = r; pn++; }
      clk = 0; accl = accr = 0;
    }
  }
  void write(uint32_t reg, uint32_t v) override {
    std::lock_guard<std::mutex> g(g_opn2Mu);
    const uint32_t p = (reg >> 8) & 1 ? 2 : 0;
    applyType(); OPN2_Write(&chip, p, (uint8_t)reg); wclock(); wclock();
    OPN2_Write(&chip, p + 1, (uint8_t)v); for (int i = 0; i < 32; i++) wclock();
  }
  void flush() override { pr = pn; }
  void dac(uint32_t mode) override { std::lock_guard<std::mutex> g(g_opn2Mu); dacmode = (int)(mode > 2 ? 0 : mode); applyType(); }
  double rate() const override { return 53693175.0 / 7 / 144; }
  void frame(float* l, float* r) override {
    if (pr < pn) { *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; }
    std::lock_guard<std::mutex> g(g_opn2Mu);
    if (clk) { while (clk) wclock(); if (pr < pn) { *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; } }
    int32_t sl = 0, sr = 0; Bit16s b[2];
    applyType();
    for (int i = 0; i < 24; i++) { OPN2_Clock(&chip, b); sl += b[0]; sr += b[1]; }
    conv(sl, sr, l, r);
  }
};

// ---- Nuked OPM --------------------------------------------------------------------------------------------------------------------------------------------
inline int32_t sext(int32_t v) { v &= 0x3ffff; if (v & 0x20000) v -= 0x40000; return v; }
struct NukedOpm : ChipDev {
  opm_t chip; int dacmode = 0;
  float pend[512][2]; int pn = 0, pr = 0;
  int32_t cl = 0, cr = 0;   // the mixer sums before the DAC, as the chip finishes them (left, right)
  int clk = 0;
  explicit NukedOpm(uint32_t type) { OPM_Reset(&chip, type ? opm_flags_ym2164 : opm_flags_none); }
  void tick() {   // one OPM_Clock; catch the finished mixer sums (right ends at cycle 13, left at 29: the sum is in mix2 afterwards)
    int32_t o[2]; OPM_Clock(&chip, o, nullptr, nullptr, nullptr);
    if (chip.cycles == 14) cr = clamp16(sext((int32_t)chip.mix2[1]));
    if (chip.cycles == 30) cl = clamp16(sext((int32_t)chip.mix2[0]));
  }
  void conv(int32_t* l, int32_t* r) { if (dacmode == 1) { *l = cl; *r = cr; } else { *l = chip.dac_output[0]; *r = chip.dac_output[1]; } }
  void wclock() {
    tick();
    if (++clk == 32) {
      if (pn - pr < 512) { int32_t l, r; conv(&l, &r); pend[pn & 511][0] = (float)l * (1.0f / 32768.0f); pend[pn & 511][1] = (float)r * (1.0f / 32768.0f); pn++; }
      clk = 0;
    }
  }
  void write(uint32_t reg, uint32_t v) override {
    OPM_Write(&chip, 0, (uint8_t)reg); wclock(); wclock();
    OPM_Write(&chip, 1, (uint8_t)v); for (int i = 0; i < 62; i++) wclock();   // 2 + 62 = 64 clocks: two whole frames, so the frame phase never drifts
  }
  void flush() override { pr = pn; }
  void dac(uint32_t mode) override { dacmode = mode ? 1 : 0; }
  double rate() const override { return 3579545.0 / 64; }
  void frame(float* l, float* r) override {
    if (pr < pn) { *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; }
    if (clk) { while (clk) wclock(); if (pr < pn) { *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; } }
    for (int i = 0; i < 32; i++) tick();
    int32_t a, b; conv(&a, &b); *l = (float)a * (1.0f / 32768.0f); *r = (float)b * (1.0f / 32768.0f);
  }
};
}  // namespace

ChipDev* chip_make_nuked_opl3(uint32_t rate) { return new (std::nothrow) NukedOpl3(rate); }
ChipDev* chip_make_nuked_opn2() { return new (std::nothrow) NukedOpn2(); }
ChipDev* chip_make_nuked_opm(uint32_t type) { return new (std::nothrow) NukedOpm(type); }
}  // namespace thunder
