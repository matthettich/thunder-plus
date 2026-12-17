/* Thunder Plus wrapper around Nuked OPL3 (opl3.c / opl3.h, unmodified, LGPL-2.1-or-later).
 * This file and the page code are Thunder Plus's; the library is replaceable: rebuild nuked-opl3.wasm from a changed opl3.c
 * with dsp/nuked-opl3/build.sh and the app uses it (same exports).
 *
 * The chip runs at its own rate (14.31818 MHz / 288 = 49715.9 Hz) with OPL3_Generate (never OPL3_GenerateResampled, which is
 * linear interpolation). Each chip sample goes through the DAC stage (YAC512 or clean), then a windowed-sinc polyphase
 * resampler (96 taps, 256 phases, linear between phases; the kernel table is designed by the page, see nkKernel in index.html)
 * to the context's rate. The resampler is generic (stereo, any ratio) and lives in dsp/chip-common/chip_resample.h, shared by every chip module.
 * Interface:
 *   nk_init(rate)         reset the chip (OPL3_Reset's argument) and the resampler's history
 *   nk_write(reg, v)      OPL3_WriteReg (reg 0..0x1FF: 0x100 and up is the second register set)
 *   nk_dac(mode)          0 = clean, 1 = YAC512 (the OPL3's floating-point DAC: 10-bit mantissa, 3-bit exponent)
 *   nk_kernel()           address of the kernel table: float[(256 + 1) * 64], phase-major; filled by the page
 *   nk_step(s)            input samples per output sample (chip rate / output rate)
 *   nk_render(n)          n output frames: chip -> DAC -> resampler, into nk_out() (float32, interleaved left / right, full scale 1.0 = 32768)
 *   nk_chip(n)            n raw chip frames (no DAC, no resampling) into nk_chip_out() (int16 interleaved); for tests
 *   nk_dacq(x)            the DAC applied to one int16 value (tests)
 *   nk_rs_in()            address of an input buffer, float[NK_MAX * 2] interleaved
 *   nk_rs_block(nin, nout) run the resampler alone: nin frames from nk_rs_in() (the history and phase carry on) into nk_out(); returns the frames written (tests) */
#include <stdint.h>
#include <stddef.h>
#include "opl3.h"
#include "chip_resample.h"   /* dsp/chip-common/: the shared resampler (nk_kernel, nk_step, nk_out, nk_rs_in, nk_rs_block) */

static opl3_chip chip;
static int16_t cbuf[NK_MAX * 2];
static int dacmode = 1;

static inline int dacq(int x){   /* YAC512: |x| < 512 exact; each doubling above drops one more LSB (shift 1 at 512, up to 6 at 16384); floor in two's complement */
    int a = x < 0 ? -x : x, s = a >= 16384 ? 6 : a >= 8192 ? 5 : a >= 4096 ? 4 : a >= 2048 ? 3 : a >= 1024 ? 2 : a >= 512 ? 1 : 0;
    return x & ~((1 << s) - 1);
}
static void next_frame(float *l, float *r){
    int16_t s[2]; OPL3_Generate(&chip, s);
    if (dacmode){ *l = (float)dacq(s[0]) * (1.0f / 32768.0f); *r = (float)dacq(s[1]) * (1.0f / 32768.0f); }
    else { *l = (float)s[0] * (1.0f / 32768.0f); *r = (float)s[1] * (1.0f / 32768.0f); }
}
void nk_init(uint32_t rate){ OPL3_Reset(&chip, rate); rs_reset(); }
void nk_write(uint32_t reg, uint32_t v){ OPL3_WriteReg(&chip, (uint16_t)reg, (uint8_t)v); }
void nk_dac(uint32_t mode){ dacmode = (int)mode; }
int16_t *nk_chip_out(void){ return cbuf; }
int32_t nk_dacq(int32_t x){ return dacq(x); }
void nk_chip(uint32_t n){ if (n > NK_MAX) n = NK_MAX; for (uint32_t i = 0; i < n; i++) OPL3_Generate(&chip, cbuf + 2 * i); }
void nk_render(uint32_t n){ RS_RENDER(n, next_frame); }
