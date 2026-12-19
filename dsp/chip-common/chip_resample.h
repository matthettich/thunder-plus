/* Thunder Plus chip engines: the resampler shared by every chip module (Nuked OPL3, Nuked OPN2, later OPM / OPNB ...).
 * Thunder Plus's own code (not part of any LGPL library). Each chip module's wrapper #includes this file, so every module
 * has its own copy compiled in and stays a separate replaceable .wasm. Windowed-sinc polyphase resampler: 96 taps, 256 phases,
 * linear between phases; the kernel table is designed by the page (nkKernel in index.html) for the chip rate and the output
 * rate. Generic: stereo, any ratio. A wrapper defines NK_NEXT(l, r) = produce one chip-rate frame (float, 1.0 = 32768), then
 * calls rs_render(n) from its nk_render. Exports defined here: nk_kernel, nk_step, nk_out, nk_rs_in, nk_rs_block. */
#include <stdint.h>
#include <stddef.h>

void *memset(void *d, int c, size_t n){ unsigned char *p = (unsigned char *)d; while (n--) *p++ = (unsigned char)c; return d; }

#define NK_MAX 2048
#define TAPS 96   /* window length; the history ring is 128 long (a power of two), written twice */
#define RING 128
#define PH 256
static float obuf[NK_MAX * 2], ibuf[NK_MAX * 2];
static float tab[(PH + 1) * TAPS];
static float hist[2][RING * 2];   /* each channel's recent inputs, written twice (at w and w + RING) so a window is contiguous */
static int w;
static double pos, step = 1.0;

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
static void rs_reset(void){ memset(hist, 0, sizeof hist); w = 0; pos = 0; }
float *nk_kernel(void){ return tab; }
void nk_step(double s){ step = s; }
float *nk_out(void){ return obuf; }
float *nk_rs_in(void){ return ibuf; }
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
/* n output frames: NK_NEXT(l, r) supplies chip frames as they are needed, then the resampler */
#define RS_RENDER(n, NEXT) do { uint32_t n_ = (n); if (n_ > NK_MAX) n_ = NK_MAX; \
    for (uint32_t i_ = 0; i_ < n_; i_++){ \
        while (pos >= 1.0){ float l_, r_; NEXT(&l_, &r_); push(l_, r_); pos -= 1.0; } \
        pull(obuf + 2 * i_); pos += step; } } while (0)
