/* Thunder Plus wrapper around Nuked OPL3 (opl3.c / opl3.h, unmodified, LGPL-2.1-or-later).
 * This file and the page code are Thunder Plus's; the library is replaceable: rebuild nuked-opl3.wasm from a changed opl3.c
 * with dsp/nuked-opl3/build.sh and the app uses it (same exports).
 *
 * The chip runs at its own rate (14.31818 MHz / 288 = 49715.9 Hz) with OPL3_Generate (never OPL3_GenerateResampled, which is
 * linear interpolation). Each chip sample goes through the DAC stage (YAC512 or clean), then a windowed-sinc polyphase
 * resampler (96 taps, 256 phases, linear between phases; the kernel table is designed by the page, see nkKernel in index.html)
 * to the context's rate. The resampler is generic (stereo, any ratio) so later chip engines can use it.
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

void *memset(void *d, int c, size_t n){ unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }

#define NK_MAX 2048
#define TAPS 96   /* window length; the history ring is 128 long (a power of two), written twice */
#define RING 128
#define PH 256
static opl3_chip chip;
static int16_t cbuf[NK_MAX * 2];
static float obuf[NK_MAX * 2], ibuf[NK_MAX * 2];
static float tab[(PH + 1) * TAPS];
static float hist[2][RING * 2];   /* each channel's recent inputs, written twice (at w and w + RING) so a window is contiguous */
static int w;
static double pos, step = 1.0;
static int dacmode = 1;

static inline int dacq(int x){   /* YAC512: |x| < 512 exact; each doubling above drops one more LSB (shift 1 at 512, up to 6 at 16384); floor in two's complement */
    int a = x < 0 ? -x : x, s = a >= 16384 ? 6 : a >= 8192 ? 5 : a >= 4096 ? 4 : a >= 2048 ? 3 : a >= 1024 ? 2 : a >= 512 ? 1 : 0;
    return x & ~((1 << s) - 1);
}
static inline void push(float l, float r){
    w = (w + 1) & (RING - 1);
    hist[0][w] = hist[0][w + RING] = l; hist[1][w] = hist[1][w + RING] = r;
}
static inline void pull(float *o){   /* output between the window's two middle taps, `pos` past the first of them */
    float f = (float)(pos * PH);
    int p = (int)f; float fr = f - (float)p;
    const float *a = tab + p * TAPS, *b = a + TAPS;
    for (int c = 0; c < 2; c++){
        const float *h = &hist[c][w + RING - TAPS + 1]; float s = 0;
        for (int k = 0; k < TAPS; k++) s += h[k] * (a[k] + (b[k] - a[k]) * fr);
        o[c] = s;
    }
}

void nk_init(uint32_t rate){ OPL3_Reset(&chip, rate); memset(hist, 0, sizeof hist); w = 0; pos = 0; }
void nk_write(uint32_t reg, uint32_t v){ OPL3_WriteReg(&chip, (uint16_t)reg, (uint8_t)v); }
void nk_dac(uint32_t mode){ dacmode = (int)mode; }
float *nk_kernel(void){ return tab; }
void nk_step(double s){ step = s; }
float *nk_out(void){ return obuf; }
int16_t *nk_chip_out(void){ return cbuf; }
float *nk_rs_in(void){ return ibuf; }
int32_t nk_dacq(int32_t x){ return dacq(x); }
void nk_chip(uint32_t n){ if (n > NK_MAX) n = NK_MAX; for (uint32_t i = 0; i < n; i++) OPL3_Generate(&chip, cbuf + 2 * i); }
void nk_render(uint32_t n){
    if (n > NK_MAX) n = NK_MAX;
    for (uint32_t i = 0; i < n; i++){
        while (pos >= 1.0){
            int16_t s[2]; OPL3_Generate(&chip, s);
            if (dacmode) push((float)dacq(s[0]) * (1.0f / 32768.0f), (float)dacq(s[1]) * (1.0f / 32768.0f));
            else push((float)s[0] * (1.0f / 32768.0f), (float)s[1] * (1.0f / 32768.0f));
            pos -= 1.0;
        }
        pull(obuf + 2 * i);
        pos += step;
    }
}
uint32_t nk_rs_block(uint32_t nin, uint32_t nout){
    if (nin > NK_MAX) nin = NK_MAX; if (nout > NK_MAX) nout = NK_MAX;
    uint32_t ii = 0, i = 0;
    for (; i < nout; i++){
        while (pos >= 1.0){ if (ii >= nin) return i; push(ibuf[2 * ii], ibuf[2 * ii + 1]); ii++; pos -= 1.0; }
        pull(obuf + 2 * i);
        pos += step;
    }
    return i;
}
