/* SPECS: snapshots, tapes and screens from and to files
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#include "specs.h"
#include <tos.h>
#include <string.h>

/* a whole file; Mfree it */
u8 *mload(const char *path, long *n)
{
    int h = (int)Fopen(path, 0); long z, r; u8 *p;
    *n = 0; if (h < 0) return 0;
    z = Fseek(0, h, 2); Fseek(0, h, 0);
    if (z <= 0 || !(p = Malloc(z + 4))) { Fclose(h); return 0; }
    r = Fread(h, z, p); Fclose(h);
    if (r != z) { Mfree(p); return 0; }
    p[z] = p[z + 1] = 0; *n = z; return p;
}
const char *file_error(int n)
{
    static const char *const t[] = { "", "The file cannot be read.", "This kind of file is not known.", "The file is damaged.",
        "The 128K ROM or the memory|for a 128K Spectrum is missing.", "The 48K ROM is missing.", "The file cannot be written." };
    return t[n];
}
#define LE(p) ((u32)((p)[0] | (p)[1] << 8))
static void setw(int i, u32 v) { zr[i] = (zr[i] & 0xffff0000L) | v; }
static void setw_(int i, u32 v) { zr[i] = (zr[i] & 0xffff) | v << 16; }
static int model(int m) { if (!mach_model(m)) return m ? 4 : 5; mach_reset(); return 0; }
/* Saved while it waited in a HALT, with PC still on that: it is in there already. A frame begins with the interrupt,
   and many routines come back without EI: in front of the HALT it would wait for ever */
static void ready(void) { jit_forget(); scr_all(); rT = 0; zexit = iff1 && zpeek(zpc) == 0x76 ? X_HALT : 0; }
static void bank(int b, const u8 *p) { if (page_mem[b]) memcpy(page_mem[b], p, 16384); }
static void af(int a, int f) { setf(f); rA = (u8)a; }
/* the other AF: through the first one */
static void af_(int a, int f) { af(a, f); rA_ = rA; rF_ = rF; zhn_ = zhn; }

static int sna(const u8 *p, long n)
{
    int e, i, b; const u8 *q;
    if (n < 49179L) return 3;
    if ((e = model(n > 49179L)) != 0) return e;
    zi = p[0]; af_(p[8], p[7]); af(p[22], p[21]);
    setw_(1, LE(p + 1)); setw_(3, LE(p + 3)); setw_(2, LE(p + 5)); setw(1, LE(p + 9)); setw(3, LE(p + 11)); setw(2, LE(p + 13));
    setw(7, LE(p + 15)); setw(6, LE(p + 17)); iff1 = iff2 = (u8)(p[19] >> 2 & 1); zr7 = p[20] & 0x80; zrofs = zrcnt = p[20]; zim = p[25] & 3; border = p[26] & 7;
    bank(5, p + 27); bank(2, p + 27 + 16384);
    if (n == 49179L)
    {
        u32 sp = LE(p + 23);
        bank(0, p + 27 + 32768L); set_sp((sp + 2) & 0xffff); zpc = (u16)(zpeek(sp) | zpeek((sp + 1) & 0xffff) << 8);
    }
    else
    {
        if (n < 131103L) return 3;
        q = p + 49179L; b = q[2] & 7; bank(b, p + 27 + 32768L); zpc = (u16)LE(q); last_7ffd = q[2]; q += 4;
        for (i = 0; i < 8; i++) if (i != 5 && i != 2 && i != b) { bank(i, q); q += 16384; }
        mach_pages(); set_sp(LE(p + 23));
    }
    ready(); return 0;
}
/* the .z80 format's run-length code: ED ED count byte */
static void unpack(const u8 *p, const u8 *e, u8 *to, long room)
{
    u8 *o = to, *oe = to + room;
    while (p < e && o < oe)
    {
        if (*p == 0xed && p + 3 < e && p[1] == 0xed) { int c = p[2], v = p[3]; p += 4; while (c-- && o < oe) *o++ = (u8)v; }
        else *o++ = *p++;
    }
}
static int z80(const u8 *p, long n)
{
    int e, h = 0, is128 = 0, f12, v3 = 0, i; u32 pc = LE(p + 6); const u8 *q, *end = p + n;
    if (n < 40) return 3;
    if (!pc) { h = (int)LE(p + 30); pc = LE(p + 32); v3 = h > 23; is128 = p[34] >= (v3 ? 4 : 3); }
    if ((e = model(is128)) != 0) return e;
    f12 = p[12]; if (f12 == 255) f12 = 1;
    af_(p[21], p[22]); af(p[0], p[1]);
    setw(2, LE(p + 2)); setw(1, LE(p + 4)); zi = p[10]; zrofs = zrcnt = p[11]; zr7 = f12 << 7 & 0x80; border = f12 >> 1 & 7;
    setw(3, LE(p + 13)); setw_(2, LE(p + 15)); setw_(3, LE(p + 17)); setw_(1, LE(p + 19)); setw(7, LE(p + 23)); setw(6, LE(p + 25));
    iff1 = p[27] != 0; iff2 = p[28] != 0; zim = p[29] & 3; zpc = (u16)pc;
    if (!h)
    {
        u8 *t = Malloc(49152L); if (!t) return 1;
        if (f12 & 0x20) unpack(p + 30, end, t, 49152L); else memcpy(t, p + 30, n - 30 < 49152L ? n - 30 : 49152L);
        bank(5, t); bank(2, t + 16384); bank(0, t + 32768L); Mfree(t);
    }
    else
    {
        for (q = p + 32 + h; q + 3 < end; )
        {
            long z = (long)LE(q); int pn = q[2], b = -1; q += 3;
            if (is128) { if (pn >= 3 && pn <= 10) b = pn - 3; } else { if (pn == 4) b = 2; if (pn == 5) b = 0; if (pn == 8) b = 5; }
            if (z == 65535L) { if (q + 16384 > end) break; if (b >= 0) bank(b, q); q += 16384; }
            else { if (b >= 0) unpack(q, q + z < end ? q + z : end, page_mem[b], 16384); q += z; }
        }
        if (is128) { last_7ffd = p[35]; ay_sel = p[38] & 15; for (i = 0; i < 16; i++) ay[i] = p[39 + i]; ay_dirty = 3; mach_pages(); }
    }
    set_sp(LE(p + 8)); ready(); return 0;
}
static int ext(const char *path, const char *x)
{
    int n = (int)strlen(path), i;
    if (n < 4 || path[n - 4] != '.') return 0;
    for (i = 0; i < 3; i++) { int c = path[n - 3 + i]; if (c >= 'a' && c <= 'z') c -= 32; if (c != x[i]) return 0; }
    return 1;
}
/* by what is in it; the name decides where that does not */
int file_open(const char *path)
{
    long n; int e = 2; u8 *p = mload(path, &n);
    if (!p) return 1;
    if (n > 10 && !memcmp(p, "ZXTape!", 7)) { tape_open(p, n, 1); mach_reset(); tape_rewind(); auto_load(); return 0; }
    if (ext(path, "TAP")) { if (n < 4) { Mfree(p); return 3; } tape_open(p, n, 0); mach_reset(); tape_rewind(); auto_load(); return 0; }
    if (ext(path, "SNA")) e = sna(p, n);
    else if (ext(path, "Z80")) e = z80(p, n);
    else if (ext(path, "SCR") || n == 6912) { if (n < 6912) e = 3; else { memcpy(scr_mem, p, 6912); jit_flush(); scr_all(); e = 0; } }
    else if (n == 49179L || n == 131103L || n == 147487L) e = sna(p, n);
    Mfree(p); return e;
}
static void put(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
int file_save(const char *path)
{
    u8 h[90]; int f, i, b, bad = 0, z = ext(path, "Z80"); u32 sp = get_sp(), at = zpc;
    if ((f = (int)Fcreate(path, 0)) < 0) return 6;
    if (ext(path, "SCR")) { bad = Fwrite(f, 6912, scr_mem) != 6912; Fclose(f); return bad ? 6 : 0; }
    memset(h, 0, 90);
    if (z)                                              /* version 3, not packed */
    {
        h[0] = rA; h[1] = (u8)z80f(rF & 15, zhn); put(h + 2, rBC); put(h + 4, rHL); put(h + 8, sp); h[10] = zi; h[11] = zrofs & 127; h[12] = (u8)(zr7 >> 7 | border << 1);
        put(h + 13, rDE); put(h + 15, rBC_); put(h + 17, rDE_); put(h + 19, rHL_); h[21] = rA_; h[22] = (u8)z80f(rF_ & 15, zhn_); put(h + 23, rIY); put(h + 25, rIX);
        h[27] = iff1; h[28] = iff2; h[29] = zim | 0x40; put(h + 30, 54); put(h + 32, at); h[34] = model128 ? 4 : 0; h[35] = last_7ffd; h[37] = 3; h[38] = ay_sel; memcpy(h + 39, ay, 16);
        bad |= Fwrite(f, 86, h) != 86;
        for (i = 0; i < 8; i++) if (model128 || i == 0 || i == 2 || i == 5)
        {
            put(h, 0xffff); h[2] = (u8)(model128 ? i + 3 : i == 0 ? 5 : i == 2 ? 4 : 8);
            bad |= Fwrite(f, 3, h) != 3; bad |= Fwrite(f, 16384, page_mem[i]) != 16384;
        }
        Fclose(f); return bad ? 6 : 0;
    }
    h[0] = zi; put(h + 1, rHL_); put(h + 3, rDE_); put(h + 5, rBC_); h[7] = (u8)z80f(rF_ & 15, zhn_); h[8] = rA_; put(h + 9, rHL); put(h + 11, rDE); put(h + 13, rBC);
    put(h + 15, rIY); put(h + 17, rIX); h[19] = iff2 ? 4 : 0; h[20] = (zrofs & 127) | zr7; h[21] = (u8)z80f(rF & 15, zhn); h[22] = rA; h[25] = zim; h[26] = border;
    if (!model128)                                      /* the address goes on the stack, as the format wants it */
    {
        int o1 = zpeek((sp - 1) & 0xffff), o2 = zpeek((sp - 2) & 0xffff);
        zpoke((sp - 1) & 0xffff, (int)(at >> 8)); zpoke((sp - 2) & 0xffff, (int)(at & 255)); put(h + 23, (sp - 2) & 0xffff);
        bad |= Fwrite(f, 27, h) != 27; bad |= Fwrite(f, 16384, page_mem[5]) != 16384; bad |= Fwrite(f, 16384, page_mem[2]) != 16384; bad |= Fwrite(f, 16384, page_mem[0]) != 16384;
        zpoke((sp - 1) & 0xffff, o1); zpoke((sp - 2) & 0xffff, o2); codehit = 0;
    }
    else
    {
        put(h + 23, sp); b = last_7ffd & 7;
        bad |= Fwrite(f, 27, h) != 27; bad |= Fwrite(f, 16384, page_mem[5]) != 16384; bad |= Fwrite(f, 16384, page_mem[2]) != 16384; bad |= Fwrite(f, 16384, page_mem[b]) != 16384;
        put(h, at); h[2] = last_7ffd; h[3] = 0; bad |= Fwrite(f, 4, h) != 4;
        for (i = 0; i < 8; i++) if (i != 5 && i != 2 && i != b) bad |= Fwrite(f, 16384, page_mem[i]) != 16384;
    }
    Fclose(f); return bad ? 6 : 0;
}
