/* Thunder Plus wrapper around Nuked OPL3 (opl3.c / opl3.h, unmodified, LGPL-2.1-or-later).
 * This file and the page code are Thunder Plus's; the library is replaceable: rebuild nuked-opl3.wasm from a changed opl3.c
 * with dsp/nuked-opl3/build.sh and the app uses it (same exports). Interface:
 *   nk_init(rate)      reset the chip (sample rate argument as OPL3_Reset takes it; the app passes 49716, the chip's own clock)
 *   nk_write(reg, v)   OPL3_WriteReg (reg 0..0x1FF: 0x100 and up is the second register set)
 *   nk_render(n)       n stereo frames (n <= 4096) into the buffer nk_out() points at (interleaved int16, left then right)
 *   nk_out()           the buffer's address in the module's memory */
#include <stdint.h>
#include <stddef.h>
#include "opl3.h"

void *memset(void *d, int c, size_t n){ unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }

#define NK_MAX 4096
static opl3_chip chip;
static int16_t buf[NK_MAX * 2];

void nk_init(uint32_t rate){ OPL3_Reset(&chip, rate); }
void nk_write(uint32_t reg, uint32_t v){ OPL3_WriteReg(&chip, (uint16_t)reg, (uint8_t)v); }
int16_t *nk_out(void){ return buf; }
void nk_render(uint32_t n){ if (n > NK_MAX) n = NK_MAX; for (uint32_t i = 0; i < n; i++) OPL3_Generate(&chip, buf + 2 * i); }
