/* Thunder Plus wrapper around Nuked OPM (opm.c / opm.h, unmodified, LGPL-2.1-or-later; YM2151 and YM2164 / OPP).
 * This file and the page code are Thunder Plus's; the library is replaceable: rebuild nuked-opm.wasm from a changed opm.c
 * with dsp/nuked-opm/build.sh and the app uses it (same exports).
 *
 * The chip runs at its own rate: OPM_Clock is called 32 times per output frame (one full slot cycle; Nuked's clock is the chip's phi1,
 * master / 2), so a frame is master 3579545 Hz / 64 = 55930.4 Hz. Each frame goes through the DAC stage (see nk_dac), then the shared
 * windowed-sinc polyphase resampler (dsp/chip-common/chip_resample.h) to the context's rate. Only the FM part is used (one channel;
 * no timers, no CSM). Interface (names match nuked-opl3 / nuked-opn2 where the meaning is the same):
 *   nk_init(chip)         OPM_Reset (chip 0 = YM2151, 1 = YM2164 / OPP), empty pending frames, resampler history cleared
 *   nk_write(reg, v)      a register write (reg 0..0xFF): address, 2 clocks, data, 62 clocks = two frames (the chip's busy time is 32 clocks and the slot cycle the
 *                         write waits for); the clocks' frames are kept and played first
 *   nk_flush()            drop the pending frames made by register writes (called once the patch is written, before key-on)
 *   nk_dac(mode)          0 = YM3012 (the chip's own YM3012 stage in Nuked: the 10-bit mantissa / 3-bit exponent floating-point DAC),
 *                         1 = Clean (the chip's 18-bit mixer sum before the DAC, clamped to 16 bits: no mantissa truncation)
 *   nk_dacq(x)            the floor-truncating float DAC (as OPL3's YAC512 stage) applied to one int value (tests)
 *   nk_kernel / nk_step / nk_out / nk_rs_in / nk_rs_block: the shared resampler (chip_resample.h)
 *   nk_render(n)          n output frames, float32 interleaved left / right, 1.0 = 32768
 *   nk_chip(n)            n raw chip frames (32 clocks each, no resampling) into nk_chip_out() (int16 interleaved); for tests */
#include <stdint.h>
#include <stddef.h>
#include "opm.h"
#include "chip_resample.h"

static opm_t chip;
static int16_t cbuf[NK_MAX * 2];
static int dacmode = 0, chiptype = 0;
static float pend[512][2]; static int pn = 0, pr = 0;   /* frames made while registers were written (ring) */
static int32_t cl = 0, cr = 0;   /* the mixer sums before the DAC, as the chip finishes them (left, right) */

static inline int dacq(int x){   /* the floor-truncating float DAC: |x| < 512 exact; each doubling above drops one more LSB (shift 1 at 512, up to 6 at 16384) */
    int a = x < 0 ? -x : x, s = a >= 16384 ? 6 : a >= 8192 ? 5 : a >= 4096 ? 4 : a >= 2048 ? 3 : a >= 1024 ? 2 : a >= 512 ? 1 : 0;
    return x & ~((1 << s) - 1);
}
static inline int32_t sext(int32_t v){ v &= 0x3ffff; if (v & 0x20000) v -= 0x40000; return v; }
static inline int32_t clamp16(int32_t v){ return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static void tick(void){   /* one OPM_Clock; catch the finished mixer sums (right ends at cycle 13, left at 29: the sum is in mix2 afterwards) */
    int32_t o[2]; OPM_Clock(&chip, o, NULL, NULL, NULL);
    if (chip.cycles == 14) cr = clamp16(sext(chip.mix2[1]));
    if (chip.cycles == 30) cl = clamp16(sext(chip.mix2[0]));
}
static inline void conv(int32_t *l, int32_t *r){   /* after 32 clocks */
    if (dacmode == 1){ *l = cl; *r = cr; }
    else { *l = chip.dac_output[0]; *r = chip.dac_output[1]; }
}
static int clk = 0;   /* clocks done inside nk_write: part of a frame */
static void wclock(void){
    tick();
    if (++clk == 32){
        if (pn - pr < 512){ int32_t l, r; conv(&l, &r); pend[pn & 511][0] = (float)l * (1.0f / 32768.0f); pend[pn & 511][1] = (float)r * (1.0f / 32768.0f); pn++; }
        clk = 0;
    }
}
static void next_frame(float *l, float *r){
    if (pr < pn){ *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; }
    if (clk){ while (clk) wclock(); if (pr < pn){ *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; } }
    for (int i = 0; i < 32; i++) tick();
    int32_t a, b; conv(&a, &b); *l = (float)a * (1.0f / 32768.0f); *r = (float)b * (1.0f / 32768.0f);
}
void nk_init(uint32_t type){ chiptype = type ? 1 : 0; OPM_Reset(&chip, chiptype ? opm_flags_ym2164 : opm_flags_none); rs_reset(); pn = pr = clk = 0; cl = cr = 0; }
void nk_write(uint32_t reg, uint32_t v){
    OPM_Write(&chip, 0, (uint8_t)reg); wclock(); wclock();
    OPM_Write(&chip, 1, (uint8_t)v); for (int i = 0; i < 62; i++) wclock();   /* 2 + 62 = 64 clocks: two whole frames, so the frame phase never drifts */
}
void nk_flush(void){ pr = pn; }
void nk_dac(uint32_t mode){ dacmode = mode ? 1 : 0; }
int32_t nk_dacq(int32_t x){ return dacq(x); }
int16_t *nk_chip_out(void){ return cbuf; }
void nk_chip(uint32_t n){ if (n > NK_MAX) n = NK_MAX; for (uint32_t i = 0; i < n; i++){ int32_t l, r; for (int k = 0; k < 32; k++) tick(); conv(&l, &r); cbuf[2 * i] = (int16_t)l; cbuf[2 * i + 1] = (int16_t)r; } }
void nk_render(uint32_t n){ RS_RENDER(n, next_frame); }
