// The chip devices of the chip layers (nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm; see layer_chips.h): one object per layer, one chip each, with the interface the web's wasm modules export
// (dsp/nuked-opl3, nuked-opn2, nuked-opm, ymfm: nk_write / nk_flush / nk_dac / nk_rate / the next chip-rate frame). The wrappers are the wasm wrappers' code (nuked_wasm.c, ymfm_wasm.cpp) line for line,
// on the same unchanged chip sources; the shared resampler and the layer's stream are in layer_chips.cpp.
#ifndef THUNDER_ENGINE_CHIP_DEV_H
#define THUNDER_ENGINE_CHIP_DEV_H
#include <cstdint>

namespace thunder {
struct ChipDev {
  virtual ~ChipDev() {}
  virtual void write(uint32_t reg, uint32_t v) = 0;   // nk_write
  virtual void flush() {}                              // nk_flush
  virtual void dac(uint32_t mode) = 0;                 // nk_dac
  virtual double rate() const = 0;                     // nk_rate (the chip's frame rate in Hz)
  virtual void frame(float* l, float* r) = 0;          // next_frame: one chip-rate frame (float, 1.0 = 32768)
};
// Nuked OPL3 / OPN2 / OPM (LGPL-2.1+, the shared libraries nuked_opl3 / nuked_opn2 / nuked_opm). nullptr: out of memory.
ChipDev* chip_make_nuked_opl3(uint32_t rate);   // nk_init(rate)
ChipDev* chip_make_nuked_opn2();                // nk_init()
ChipDev* chip_make_nuked_opm(uint32_t type);    // nk_init(chip): 0 YM2151, 1 YM2164
// ymfm (BSD-3-Clause, static): nk_init(id): 0 OPL 1 OPL2 2 OPL3 3 OPLL 4 OPN 5 OPNA 6 OPNB 7 OPN2 8 OPN2C 9 OPM 10 OPZ
ChipDev* chip_make_ymfm(uint32_t id);
}  // namespace thunder
#endif
