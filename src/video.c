/* SPECS: the Spectrum's screen as a picture of 320 x 200 in the machine's own planes.
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#include "specs.h"

u8 *vbuf; u16 vborder; long vtab[256][2], vexp[256]; u16 vofs[768];
short vx0, vy0, vx1, vy1;
int vplanes = 4; long vline = 160;      /* planes and bytes a line: 4 and 160 for ST low */
u32 vpixel[16];                 /* more than 8 bits a pixel: the colours */
static u8 vpen[17]; static u8 phase;

static long spread(int p) { return (p & 1 ? 0xff000000L : 0) | (p & 2 ? 0xff0000L : 0) | (p & 4 ? 0xff00L : 0) | (p & 8 ? 0xffL : 0); }
static void table(void)
{
    int a, i, p;
    for (a = 0; a < 256; a++)
    {
        i = (a & 7) | (a >> 3 & 8); p = (a >> 3 & 7) | (a >> 3 & 8);
        if (a & phase) { int t = i; i = p; p = t; }
        vtab[a][0] = spread(vpen[p]); vtab[a][1] = vtab[a][0] ^ spread(vpen[i]);
    }
}
void video_pens(const u8 *pen) { int i; for (i = 0; i < 17; i++) vpen[i] = pen[i]; table(); }
/* 16 bits a pixel: RRRRRGGG GG0BBBBB; 32: 00 RR GG BB. The Falcon's and SpriNTtoMac's. r, g, b: 0-31 */
static u32 bits(int r, int g, int b)
{
    if (vplanes == 16) return (u32)r << 11 | (u32)g << 6 | (u32)b;
    return (u32)(r << 3 | r >> 2) << 16 | (u32)(g << 3 | g >> 2) << 8 | (u32)(b << 3 | b >> 2);
}
void video_init(void)
{
    long i; int r, c;
    for (i = 0; i < 16; i++) { int v = i & 8 ? 31 : 24; vpixel[i] = bits(i & 2 ? v : 0, i & 4 ? v : 0, i & 1 ? v : 0); }
    for (i = 0; i < 256; i++) vexp[i] = i << 24 | i << 16 | i << 8 | i;
    for (r = 0; r < 24; r++) for (c = 0; c < 32; c++)
        vofs[r * 32 + c] = (u16)((4 + r * 8) * vline + (long)((c + 4) >> 1) * 2 * vplanes + (c & 1));
}
/* any number of planes: for screens that are not ST low */
static void draw_any(u16 *q, u16 *e)
{
    for (; q < e; q++)
    {
        int c = *q, a = scr_mem[0x1800 + c], i, p, n, o = (c & 0x300) << 3 | (c & 0xff), b; u8 *s = scr_mem + o, *g = scr_tag + o, *d = vbuf + (4 + (c >> 5) * 8) * vline;
        i = (a & 7) | (a >> 3 & 8); p = (a >> 3 & 7) | (a >> 3 & 8);
        if (a & phase) { n = i; i = p; p = n; }
        c &= 31; d += vplanes > 8 ? (c + 4) * vplanes : ((c + 4) >> 1) * 2 * vplanes + (c & 1); c = *q;
        if (vplanes == 1 && vpen[i] == vpen[p] && (i & 7) != (p & 7)) { n = (i & 7) > (p & 7); p = vpen[n ? 0 : 7]; i = vpen[n ? 7 : 0]; }      /* black and white: never invisible */
        else if (vplanes <= 8) { i = vpen[i]; p = vpen[p]; }
        scr_tag[0x1800 + c] |= 1;
        for (n = 0; n < 8; n++)
        {
            u8 *t = d; int k; b = *s; *g |= 1;
            if (vplanes == 16) { u16 *w = (u16 *)d; for (k = 128; k; k >>= 1) *w++ = (u16)vpixel[b & k ? i : p]; }
            else if (vplanes == 32) { u32 *w = (u32 *)d; for (k = 128; k; k >>= 1) *w++ = vpixel[b & k ? i : p]; }
            else for (k = 0; k < vplanes; k++) { *t = (u8)((i >> k & 1 ? b : 0) | (p >> k & 1 ? ~b : 0)); t += 2; }
            s += 256; g += 256; d += vline;
        }
    }
}
int video_draw(void)
{
    u16 *q = scrq, *e = scrq_end;
    if (q == e) return 0;
    scrq_end = scrq;
    if (vplanes == 4 && vline == 160) draw_cells(q, e); else draw_any(q, e);
    return 1;
}
/* the area that is about to be drawn, in cells */
int video_area(void)
{
    u16 *q = scrq, *e = scrq_end; int x0 = 32, y0 = 24, x1 = 0, y1 = 0;
    if (q == e) return 0;
    for (; q < e; q++) { int x = *q & 31, y = *q >> 5; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    vx0 = (short)x0; vy0 = (short)y0; vx1 = (short)x1; vy1 = (short)y1; return 1;
}
void video_flash(void)
{
    int i; const u8 *a; u8 *t;
    if (frames & 15) return;
    a = scr_mem + 0x1800; t = scr_tag + 0x1800;
    phase ^= 128;
    for (i = 0; i < 768; i++) if (a[i] & 128) break;
    if (i == 768) return;
    table();
    for (; i < 768; i++) if (a[i] & 128 && t[i] & 1)
    {
        u8 *g = scr_tag + ((i & 0x300) << 3 | (i & 0xff)); int k;
        *scrq_end++ = (u16)i; t[i] &= 0xfe; for (k = 0; k < 8; k++) { *g &= 0xfe; g += 256; }
    }
}
