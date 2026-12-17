/* Thunder Plus wrapper around ymfm (Aaron Giles, BSD-3-Clause; src/ is vendored unchanged, see LICENSE and build.sh).
 * One WebAssembly module for every ymfm FM chip: the FM parts only (no ADPCM, PCM or SSG output: those engines are never clocked).
 * This file and the page code are Thunder Plus's.
 *
 * Chips (nk_init(chip), the clock each runs at and the rate ymfm reports through sample_rate(), which nk_rate() returns):
 *    0 YM3526 (OPL)    3579545 Hz  / 72   = 49715.9 Hz        6 YM2610 (OPNB)  8000000 Hz  / 144 = 55555.6 Hz
 *    1 YM3812 (OPL2)   3579545 Hz  / 72                       7 YM2612 (OPN2)  7670454 Hz  / 144 = 53267.1 Hz
 *    2 YMF262 (OPL3)   14318181 Hz / 288 = 49715.9 Hz         8 YM3438 (OPN2C) 7670454 Hz  / 144
 *    3 YM2413 (OPLL)   3579545 Hz  / 72                       9 YM2151 (OPM)   3579545 Hz  / 64  = 55930.4 Hz
 *    4 YM2203 (OPN)    3579545 Hz  / 72                      10 YM2414 (OPZ)   3579545 Hz  / 64
 *    5 YM2608 (OPNA)   7987200 Hz  / 144 = 55466 Hz
 * Each chip is clocked once per output frame at its native rate: the OPN family are run at their FM rate (not ymfm's SSG-friendly clock/4),
 * by clocking the FM engine directly, so no SSG or ADPCM time is spent. Then the DAC stage (nk_dac), then the shared windowed-sinc polyphase
 * resampler (dsp/chip-common/chip_resample.h) to the context's rate. Interface (names match the Nuked modules where the meaning is the same):
 *   nk_init(chip)       build and reset the chip (all state lives in a bump arena that this call empties), resampler history cleared
 *   nk_write(reg, v)    a register write; reg 0..0xFF is the chip's first port, 0x100..0x1FF its second (OPL3, OPNA, OPNB, OPN2): no clocks pass
 *   nk_flush()          nothing to drop (writes take no time here); kept so the page's key code is the same as for the Nuked modules
 *   nk_dac(mode)        0 = the chip's DAC model (the floor-truncating floating-point DAC, 10-bit mantissa + 3-bit exponent, for the chips that had one:
 *                       OPL, OPL2, OPL3, OPM, OPZ, OPN, OPNA, OPNB), 1 = clean (the chip's mixer output, 16-bit clamped); no effect on OPLL, OPN2, YM3438
 *   nk_dacq(x) / nk_ref(x)  the DAC function applied to one value / ymfm's own ymfm::roundtrip_fp (tests: they are the same function)
 *   nk_rate()           the chip's frame rate in Hz (double)
 *   nk_kernel / nk_step / nk_out / nk_rs_in / nk_rs_block: the shared resampler;  nk_render(n): n output frames, float32 interleaved L / R, 1.0 = 32768
 *   nk_chip(n)          n raw chip frames (no resampling, no DAC) into nk_chip_out() (int16 interleaved); for tests */
#include <stdint.h>
#include <stddef.h>

#define private public
#define protected public
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opz.h"
#undef private
#undef protected

/* ---- the little runtime ymfm wants: a bump arena for operator new (emptied by nk_init), no-op logging ---- */
static char arena[1280 * 1024] __attribute__((aligned(16)));
static size_t arena_top = 0;
void *operator new(size_t n){ n = (n + 15) & ~(size_t)15; if (arena_top + n > sizeof arena) return arena; void *p = arena + arena_top; arena_top += n; return p; }
void operator delete(void *) noexcept {}
void operator delete(void *, size_t) noexcept {}
inline void *operator new(size_t, void *p) noexcept { return p; }
extern "C" {
void *memcpy(void *d, const void *s, size_t n){ unsigned char *a = (unsigned char *)d; const unsigned char *b = (const unsigned char *)s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n){ unsigned char *a = (unsigned char *)d; const unsigned char *b = (const unsigned char *)s; if (a < b) while (n--) *a++ = *b++; else { a += n; b += n; while (n--) *--a = *--b; } return d; }
int printf(const char *, ...){ return 0; }
int snprintf(char *, __SIZE_TYPE__, const char *, ...){ return 0; }
FILE *fopen(const char *, const char *){ return 0; }
size_t fwrite(const void *, size_t, size_t, FILE *){ return 0; }
int fclose(FILE *){ return 0; }
int fseek(FILE *, long, int){ return 0; }
void __cxa_pure_virtual(void){ for (;;) {} }
int __cxa_atexit(void (*)(void *), void *, void *){ return 0; }
}

extern "C" {
#include "chip_resample.h"
}

using namespace ymfm;

/* ---- the DAC stage: |x| < 512 exact; each doubling above drops one more LSB (shift 1 at 512 up to 6 at 16384); floor in two's complement ---- */
static inline int dacq(int x){
    int a = x < 0 ? -x : x, s = a >= 16384 ? 6 : a >= 8192 ? 5 : a >= 4096 ? 4 : a >= 2048 ? 3 : a >= 1024 ? 2 : a >= 512 ? 1 : 0;
    return x & ~((1 << s) - 1);
}
static inline int32_t clamp16(int32_t v){ return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

/* ---- one object per chip family; frame() clocks the chip once and gives the pre-DAC left / right ---- */
struct Chip {
    bool twoPort = false, fp = true;   /* a second register port (reg >= 0x100); has a floating-point DAC to model */
    double clock = 0, rate = 0;
    virtual ~Chip() {}
    virtual void write(uint32_t off, uint8_t v) = 0;
    virtual void frame(int32_t *l, int32_t *r) = 0;
};
static ymfm_interface intf;

template<class C> struct Opl : Chip {   /* YM3526, YM3812: one mono output */
    C c;
    Opl(double clk) : c(intf) { fp = true; clock = clk; c.reset(); rate = c.sample_rate((uint32_t)clk); }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(C::fm_engine::ALL_CHANNELS);
        typename C::fm_engine::output_data o; c.m_fm.output(o.clear(), 1, 32767, C::fm_engine::ALL_CHANNELS);
        *l = *r = clamp16(o.data[0]);
    }
};
struct Opl3 : Chip {   /* YMF262: outputs A and B are left / right */
    ymf262 c;
    Opl3() : c(intf) { twoPort = true; fp = true; clock = 14318181; c.reset(); rate = c.sample_rate((uint32_t)clock); }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(ymf262::fm_engine::ALL_CHANNELS);
        ymf262::fm_engine::output_data o; c.m_fm.output(o.clear(), 0, 32767, ymf262::fm_engine::ALL_CHANNELS);
        *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
    }
};
struct Opll : Chip {   /* YM2413: built-in 9-bit DAC (ymfm's: 9 bits per channel, summed over the 9 time slots); no separate DAC to model */
    ym2413 c;
    Opll() : c(intf, nullptr) { fp = false; clock = 3579545; c.reset(); rate = c.sample_rate((uint32_t)clock); }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(ym2413::fm_engine::ALL_CHANNELS);
        ym2413::fm_engine::output_data o; c.m_fm.output(o.clear(), 5, 256, ym2413::fm_engine::ALL_CHANNELS);
        *l = (o.data[0] * 128) / 9; *r = (o.data[1] * 128) / 9;
    }
};
struct Opn : Chip {   /* YM2203: the FM engine only, one FM frame per call (ymfm's own 'fidelity' repeats it for the SSG: not used here); mono */
    ym2203 c;
    Opn() : c(intf) { fp = true; clock = 3579545; c.reset(); rate = clock / 72; }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(ym2203::fm_engine::ALL_CHANNELS);
        ym2203::fm_engine::output_data o; c.m_fm.output(o.clear(), 0, 32767, ym2203::fm_engine::ALL_CHANNELS);
        *l = *r = clamp16(o.data[0]);
    }
};
struct Opna : Chip {   /* YM2608: FM only (the ADPCM and rhythm engines are not clocked), stereo */
    ym2608 c;
    Opna() : c(intf) { twoPort = true; fp = true; clock = 7987200; c.reset(); rate = clock / 144; }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(ym2608::fm_engine::ALL_CHANNELS);
        ym2608::fm_engine::output_data o; c.m_fm.output(o.clear(), 1, 32767, ym2608::fm_engine::ALL_CHANNELS);
        *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
    }
};
struct Opnb : Chip {   /* YM2610: FM channels 1, 2, 4, 5 only (ymfm's default mask), no ADPCM; stereo */
    ym2610 c;
    Opnb() : c(intf) { twoPort = true; fp = true; clock = 8000000; c.reset(); rate = clock / 144; }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(c.m_fm_mask);
        ym2610::fm_engine::output_data o; c.m_fm.output(o.clear(), 1, 32767, c.m_fm_mask);
        *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
    }
};
template<class C> struct Opn2 : Chip {   /* YM2612 / YM3438: ymfm's own generate(): the chip's 9-bit DAC and (YM2612) its discontinuity are inside it; the DAC row does nothing */
    C c;
    Opn2() : c(intf) { twoPort = true; fp = false; clock = 7670454; c.reset(); rate = c.sample_rate((uint32_t)clock); }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override { typename C::output_data o; c.generate(&o); *l = o.data[0]; *r = o.data[1]; }
};
template<class C> struct Opm : Chip {   /* YM2151, YM2414: stereo, 14-bit sum */
    C c;
    Opm() : c(intf) { fp = true; clock = 3579545; c.reset(); rate = c.sample_rate((uint32_t)clock); }
    void write(uint32_t o, uint8_t v) override { c.write(o, v); }
    void frame(int32_t *l, int32_t *r) override {
        c.m_fm.clock(C::fm_engine::ALL_CHANNELS);
        typename C::fm_engine::output_data o; c.m_fm.output(o.clear(), 0, 32767, C::fm_engine::ALL_CHANNELS);
        *l = clamp16(o.data[0]); *r = clamp16(o.data[1]);
    }
};

static Chip *chip = nullptr;
static int dacmode = 0;
static int16_t cbuf[NK_MAX * 2];

static void next_frame(float *l, float *r){
    int32_t a = 0, b = 0;
    if (chip){ chip->frame(&a, &b); if (chip->fp && !dacmode){ a = dacq(a); b = dacq(b); } }
    *l = (float)a * (1.0f / 32768.0f); *r = (float)b * (1.0f / 32768.0f);
}
extern "C" {
void nk_init(uint32_t type){
    arena_top = 0; chip = nullptr;
    switch (type){
        case 0: chip = new Opl<ym3526>(3579545); break;
        case 1: chip = new Opl<ym3812>(3579545); break;
        case 2: chip = new Opl3(); break;
        case 3: chip = new Opll(); break;
        case 4: chip = new Opn(); break;
        case 5: chip = new Opna(); break;
        case 6: chip = new Opnb(); break;
        case 7: chip = new Opn2<ym2612>(); break;
        case 8: chip = new Opn2<ym3438>(); break;
        case 9: chip = new Opm<ym2151>(); break;
        case 10: chip = new Opm<ym2414>(); break;
        default: break;
    }
    rs_reset();
}
void nk_write(uint32_t reg, uint32_t v){
    if (!chip) return;
    uint32_t off = (reg >= 0x100 && chip->twoPort) ? 2 : 0;
    chip->write(off, (uint8_t)reg); chip->write(off + 1, (uint8_t)v);
}
void nk_flush(void){}
void nk_dac(uint32_t mode){ dacmode = mode ? 1 : 0; }
int32_t nk_dacq(int32_t x){ return dacq(x); }
int32_t nk_ref(int32_t x){ return ymfm::roundtrip_fp(x); }
double nk_rate(void){ return chip ? chip->rate : 0; }
double nk_clock(void){ return chip ? chip->clock : 0; }
int16_t *nk_chip_out(void){ return cbuf; }
void nk_chip(uint32_t n){ if (n > NK_MAX) n = NK_MAX; for (uint32_t i = 0; i < n; i++){ int32_t l = 0, r = 0; if (chip) chip->frame(&l, &r); cbuf[2 * i] = (int16_t)clamp16(l); cbuf[2 * i + 1] = (int16_t)clamp16(r); } }
void nk_render(uint32_t n){ RS_RENDER(n, next_frame); }
}
