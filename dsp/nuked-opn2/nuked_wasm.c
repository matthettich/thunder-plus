/* Thunder Plus wrapper around Nuked OPN2 (ym3438.c / ym3438.h, unmodified, LGPL-2.1-or-later).
 * This file and the page code are Thunder Plus's; the library is replaceable: rebuild nuked-opn2.wasm from a changed ym3438.c
 * with dsp/nuked-opn2/build.sh and the app uses it (same exports).
 *
 * The chip runs at its own rate: OPN2_Clock is called 24 times per output frame (one full slot cycle) and the 24 outputs are
 * summed, as Nuked's own users do, so the frame rate is the NTSC Mega Drive's master clock 53693175 Hz / 7 / 144 = 53267.04 Hz.
 * Each frame goes through the DAC stage (see nk_dac), then the shared windowed-sinc polyphase resampler (dsp/chip-common/
 * chip_resample.h) to the context's rate. Only the FM part is used (channel 1 of port 0; no PCM, no timers, no CSM).
 * Interface (names match nuked-opl3's where the meaning is the same):
 *   nk_init()             OPN2_Reset, the DAC mode's chip type, empty pending frames, resampler history cleared
 *   nk_write(reg, v)      a register write on port 0 (reg 0..0xFF) or port 1 (0x100..0x1FF): address, 2 clocks, data, 32 clocks (the chip's busy time
 *                         and the slot cycle the write has to wait for); the clocks' frames are kept and played first
 *   nk_flush()            drop the pending frames made by register writes (called once the patch is written, before key-on)
 *   nk_dac(mode)          0 = YM2612 (Nuked chip type ym3438_mode_ym2612: the ladder / crossover distortion and its x3 output stage), 1 = YM3438
 *                         (the clean CMOS DAC: no ladder), 2 = Clean (as the YM3438, and the chip's constant offset taken out again at the chip rate)
 *   nk_kernel / nk_step / nk_out / nk_rs_in / nk_rs_block: the shared resampler (chip_resample.h)
 *   nk_render(n)          n output frames, float32 interleaved left / right, 1.0 = 32768 (a full-scale single channel is about +-768 / 32768)
 *   nk_chip(n)            n raw chip frames (the 24-clock sums, no resampling) into nk_chip_out() (int16 interleaved); for tests */
#include <stdint.h>
#include <stddef.h>
#include "ym3438.h"
#include "chip_resample.h"

static ym3438_t chip;
static int16_t cbuf[NK_MAX * 2];
static int dacmode = 0, started = 0;
static float pend[512][2]; static int pn = 0, pr = 0;   /* frames made while registers were written (ring) */
static float dcl = 0, dcr = 0;   /* Clean: the chip's constant offset: a slow average, taken out */

static void apply_type(void){ OPN2_SetChipType(dacmode == 0 ? ym3438_mode_ym2612 : 0); }
static void frame(int32_t *l, int32_t *r){   /* 24 clocks = one frame */
    int32_t sl = 0, sr = 0; Bit16s b[2];
    apply_type();   /* the chip type is global in the library: set it before every frame (several module instances do not share one) */
    for (int i = 0; i < 24; i++){ OPN2_Clock(&chip, b); sl += b[0]; sr += b[1]; }
    *l = sl; *r = sr;
}
static inline void conv(int32_t l, int32_t r, float *ol, float *or_){
    float a = (float)l * (1.0f / 32768.0f), b = (float)r * (1.0f / 32768.0f);
    if (dacmode == 2){ dcl += (a - dcl) * 0.001f; dcr += (b - dcr) * 0.001f; a -= dcl; b -= dcr; }
    *ol = a; *or_ = b;
}
static int clk = 0; static int32_t accl = 0, accr = 0;   /* clocks done inside nk_write: part of a frame */
static void wclock(void){
    Bit16s b[2]; apply_type(); OPN2_Clock(&chip, b); accl += b[0]; accr += b[1];
    if (++clk == 24){
        if (pn - pr < 512){ float l, r; conv(accl, accr, &l, &r); pend[pn & 511][0] = l; pend[pn & 511][1] = r; pn++; }
        clk = 0; accl = accr = 0;
    }
}
static void next_frame(float *l, float *r){
    if (pr < pn){ *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; }
    if (clk){ while (clk) wclock(); if (pr < pn){ *l = pend[pr & 511][0]; *r = pend[pr & 511][1]; pr++; return; } }
    int32_t a, b; frame(&a, &b); conv(a, b, l, r);
}
void nk_init(void){ apply_type(); OPN2_Reset(&chip); rs_reset(); pn = pr = clk = 0; accl = accr = 0; dcl = dcr = 0; started = 1; }
void nk_write(uint32_t reg, uint32_t v){
    uint32_t p = (reg >> 8) & 1 ? 2 : 0;
    OPN2_Write(&chip, p, (uint8_t)reg); wclock(); wclock();
    OPN2_Write(&chip, p + 1, (uint8_t)v); for (int i = 0; i < 32; i++) wclock();
}
void nk_flush(void){ pr = pn; }   /* drop the frames the register writes made (the page does this once the patch is in, before key-on, so the note starts at once) */
void nk_dac(uint32_t mode){ dacmode = (int)(mode > 2 ? 0 : mode); apply_type(); }
int16_t *nk_chip_out(void){ return cbuf; }
void nk_chip(uint32_t n){ if (n > NK_MAX) n = NK_MAX; for (uint32_t i = 0; i < n; i++){ int32_t l, r; frame(&l, &r); cbuf[2 * i] = (int16_t)l; cbuf[2 * i + 1] = (int16_t)r; } }
void nk_render(uint32_t n){ RS_RENDER(n, next_frame); }
