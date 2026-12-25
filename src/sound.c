/* SPECS: the beeper and the 128K's sound chip.
   The AY chip is nearly the ST's own YM2149: its registers are copied, with the pitch corrected for the clock.
   The beeper: exact samples by DMA (STE, TT, Falcon) while the emulation keeps up; otherwise a tone of the same pitch.
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#include "specs.h"
#include "app.h"
#include <tos.h>
#include <string.h>

#define RATE 250                /* samples a frame at 12517 Hz */
#define RING 16                 /* frames in the buffer */
static u8 last[16]; static u8 quiet = 1, dma_on, level;
static u8 *ring; static long wpos;
int has_dma;

static void reg(int r, int v) { if (last[r] == (u8)v && r != 13) return; last[r] = (u8)v; if (in_full) ym_out(r, v); else Giaccess(v, r | 128); }
/* a period for 1.7734 MHz as one for 2 MHz */
static int per(int p, int max) { long v = ((long)p * 1155 + 512) >> 10; return v > max ? max : (int)v; }

static void ay_out(void)
{
    int i, p, m;
    for (i = 0; i < 3; i++) { p = per(ay[i * 2] | (ay[i * 2 + 1] & 15) << 8, 4095); reg(i * 2, p & 255); reg(i * 2 + 1, p >> 8); reg(8 + i, ay[8 + i] & 31); }
    reg(6, per(ay[6] & 31, 31));
    p = per(ay[11] | ay[12] << 8, 65535); reg(11, p & 255); reg(12, p >> 8);
    m = (ay[7] & 63) | 0xc0; reg(7, m);                 /* the ports stay outputs: the floppy and the printer hang on them */
    if (ay_dirty & 2) reg(13, ay[13] & 15);
    ay_dirty = 0;
}
static u8 *dma_at(void)
{
    volatile u8 *d = (volatile u8 *)0xffff8900L; u8 *a, *b;
    do { a = (u8 *)((long)d[9] << 16 | (long)d[11] << 8 | d[13]); b = (u8 *)((long)d[9] << 16 | (long)d[11] << 8 | d[13]); } while ((long)b - (long)a > 64 || b < a);
    return b;
}
static void dma_addr(int r, long a) { volatile u8 *d = (volatile u8 *)0xffff8900L; d[r] = (u8)(a >> 16); d[r + 2] = (u8)(a >> 8); d[r + 4] = (u8)a; }
static long dma_start(void)
{
    volatile u8 *d = (volatile u8 *)0xffff8900L;
    memset(ring, 0, RATE * RING); d[1] = 0; dma_addr(3, (long)ring); dma_addr(0x0f, (long)ring + RATE * RING);
    d[0x21] = 0x81;                                     /* mono, 12517 Hz */
    d[1] = 3; return 0;
}
static long dma_stop(void) { *(volatile u8 *)0xffff8901L = 0; return 0; }
/* this frame's movements of the beeper as samples, two to three frames ahead of what is heard */
static long dma_frame(void)
{
    long at, gap; int i, k = 0, n = beepn >> 1; long t, step = (frame_len << 6) / RATE;
    if (!(*(volatile u8 *)0xffff8901L & 1)) { dma_start(); wpos = RATE * 3; }   /* off: another program or workspace had it */
    at = dma_at() - ring; gap = wpos - at;
    if (gap < 0) gap += RATE * RING;
    if (gap < RATE / 2 || gap > RATE * 6) wpos = (at + RATE * 2) % (RATE * RING);
    for (i = 0, t = 0; i < RATE; i++, t += step)
    {
        while (k < n && beept[k] <= (u16)(t >> 8)) { level = level ? 0 : 1; k++; }
        ring[wpos] = level ? 40 : (u8)-40; if (++wpos == RATE * RING) wpos = 0;
    }
    for (; k < n; k++) level = level ? 0 : 1;
    if (!n) { for (i = 0; i < RATE; i++) { if (wpos == 0) wpos = RATE * RING; ring[--wpos] = 0; } wpos = (wpos + RATE) % (RATE * RING); }
    return 0;
}
static long call(long (*f)(void)) { return in_full ? f() : Supexec(f); }

void sound_init(void)
{
    memset(last, 255, 16);
    if (has_dma && !ring) ring = Mxalloc(RATE * RING, 0);
    if ((long)ring <= 0) { ring = Sversion() < 0 ? 0 : Malloc(RATE * RING); if (!ring) has_dma = 0; }
}
void sound_off(void)
{
    if (dma_on) { call(dma_stop); dma_on = 0; }
    if (!quiet) { reg(8, 0); reg(9, 0); reg(10, 0); reg(7, 0xff); quiet = 1; }
    memset(last, 255, 16); ay_dirty = 3;
}
void sound_frame(void)
{
    int n = beepn >> 1, tone = 0; long p;
    if (!opt_sound) return;
    if (model128 && ay_dirty) { ay_out(); quiet = 0; }
    if (has_dma && speed >= 97 && opt_limit)
    {
        if (!dma_on) { call(dma_start); dma_on = 1; wpos = RATE * 3; reg(10, model128 ? ay[10] & 31 : 0); }
        call(dma_frame); return;
    }
    if (dma_on) { call(dma_stop); dma_on = 0; }
    if (model128 && !(ay[7] & 4) && (ay[10] & 31)) return;      /* its third voice is busy */
    if (n > 2) { p = (long)(beept[n - 1] - beept[0]) * 4 / (n - 1); tone = (int)(p / 14); if (tone > 4095) tone = 4095; }
    if (tone > 3) { reg(4, tone & 255); reg(5, tone >> 8); reg(10, 11); reg(7, ((model128 ? ay[7] : 63) & 0x3b) | 0xe0); quiet = 0; }
    else if (!quiet) { reg(10, model128 ? ay[10] & 31 : 0); if (!model128) quiet = 1; else reg(7, (ay[7] & 63) | 0xc0); }
}
