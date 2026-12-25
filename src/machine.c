/* SPECS: the Spectrum around the Z80: memory, frames, interrupts, ports, and the Z80's rare instructions
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#include "specs.h"
#include <tos.h>
#include <stdio.h>
#include <string.h>

extern u8 szptab[256], page_rom[16], ulaout;
extern u16 beepn;
u8 opt_true;                    /* the user wants exact flags; else they are only for protected tapes */
u8 joy, last_7ffd, model128, have_48, have_128;
u16 scrq_buf[1600], *scrq = scrq_buf, *scrq_end = scrq_buf;
u8 beepv, ay[16], ay_sel, ay_dirty;
u8 *scr_mem, *scr_tag;
long frame_t = T_FRAME48, frames, frame_cut, frame_len = T_FRAME48;
static long over;               /* T-states the last frame took too many */
static u8 *mem64, *tag64;       /* 48K: Z80 0x8000-0xFFFF, then 0-0x7FFF. 128K: banks 5 and 2 */
static u8 *rom48, *rom128, *mem128, *tag128, *vols;
static short typing; static const u8 *typetext;

static u8 *grab(long n) { u8 *p = Malloc(n + 2); if (p) { p = (u8 *)(((long)p + 1) & ~1L); memset(p, 0, n); } return p; }

/* ---- memory for a C routine ---- */
int zpeek(u32 a) { return pg[a >> 14 & 3][a & 0x3fff]; }
void zpoke(u32 a, int v)
{
    int s = (int)(a >> 14 & 3); u8 *t;
    a &= 0x3fff; t = tg[s] + a;
    if (*t & TG_ROM) return;
    pg[s][a] = (u8)v;
    if (!*t) return;
    if (*t & TG_SCR)
    {
        u32 c = a >= 0x1800 ? a - 0x1800 : (a >> 3 & 0x300) | (a & 0xff); u8 *q = scr_tag + ((c & 0x300) << 3 | (c & 0xff)); int i;
        *scrq_end++ = (u16)c; scr_tag[0x1800 + c] &= 0xfe;
        for (i = 0; i < 8; i++) { *q &= 0xfe; q += 256; }
    }
    if (*t & TG_CODE) { code_write((u32)s << 14 | a); codehit = 1; }
}
u32 get_sp(void) { return ((u32)zr[8] - (u32)spbase) & 0xffff; }
void set_sp(u32 sp)
{
    u32 a = (sp - 1) & 0xffff;
    zr[8] = (long)(pg[a >> 14] + (a & 0x3fff) + 1); spbase = (u8 *)zr[8] - (sp & 0xffff);
}
static void push(u32 v) { u32 sp = get_sp(); zpoke((sp - 1) & 0xffff, (int)(v >> 8)); zpoke((sp - 2) & 0xffff, (int)(v & 255)); set_sp((sp - 2) & 0xffff); codehit = 0; }

/* ---- flags: the 68000's N Z V C to the Z80's S Z P C and back ---- */
int z80f(int c, int hn) { return (c & 1) | (c & 2) << 1 | (c & 4) << 4 | (c & 8) << 4 | hn; }
static int ccr(int f) { return (f & 1) | (f >> 1 & 2) | (f >> 4 & 4) | (f >> 4 & 8); }
void setf(int f) { rF = (u8)ccr(f); zhn = f & 0x3a; }

/* ---- instructions that are not worth compiling ----
   op: after ED, or 0x100 + a plain one. next: the address after it; acc: T-states of the block so far.
   Returns 0 to go on with the block, or 1 to go to zpc. Repeating instructions count their time themselves. */
long c_op(long op, long next, long acc)
{
    int v, r, d = op & 8 ? -1 : 1, f; u8 rn = (u8)(acc >> 10);
    acc &= 0x3ff;
    codehit = 0;
    switch ((int)op)
    {
    case 0x47: zi = rA; break;
    case 0x4f: zrcnt = rA; zrofs = (u8)(rA - (int)((slice_end - rT + acc) >> 2)); zr7 = rA & 0x80; break;
    case 0x57: case 0x5f:
        if (op == 0x57) v = zi; else if (opt_exact) v = (zrcnt & 0x7f) | zr7; else v = ((zrofs + (int)((slice_end - rT + acc) >> 2)) & 0x7f) | zr7;
        rA = (u8)v; rF = (u8)((rF & 1) | (v ? 0 : 4) | (v >> 4 & 8) | (iff2 ? 2 : 0)); zhn = 0; break;
    case 0x67: case 0x6f:
        v = zpeek(rHL); r = rA;
        if (op == 0x67) { f = (r & 15) << 4 | v >> 4; r = (r & 0xf0) | (v & 15); } else { f = (v & 15) << 4 | (r & 15); r = (r & 0xf0) | v >> 4; }
        rA = (u8)r; rF = (u8)((rF & 1) | (szptab[r] & 14)); zhn = 0; zpoke(rHL, f); break;
    case 0xa0: case 0xa8:
        v = zpeek(rHL); zpoke(rDE, v); rHL += d; rDE += d; rBC--; rF = (u8)((rF & 13) | (rBC ? 2 : 0)); zhn = 0; break;
    case 0xa1: case 0xa9: case 0xb1: case 0xb9:
        for (;;)
        {
            v = zpeek(rHL); r = (rA - v) & 0xff; rHL += d; rBC--;
            rF = (u8)((rF & 1) | (r ? 0 : 4) | (r >> 4 & 8) | (rBC ? 2 : 0)); zhn = ((rA ^ v ^ r) & 0x10) | 2;
            if (op < 0xb0) break;
            zrcnt += 2; if (acc) { rT -= (short)(acc - 16); acc = 0; }
            if (!r || !rBC) { rT -= 16; break; }
            rT -= 21; if (rT < 0) { zpc = (u16)(next - 2); return 1; }
        }
        break;
    case 0xa2: case 0xaa: case 0xb2: case 0xba: case 0xa3: case 0xab: case 0xb3: case 0xbb:
        for (;;)
        {
            if (op & 1) { v = zpeek(rHL); rB--; c_out(rBC, v, slice_end - rT + acc); }
            else { v = c_in(rBC, slice_end - rT + acc); zpoke(rHL, v); rB--; }
            rHL += d;
            r = rB; rF = (u8)((rF & 1) | (r ? 0 : 4) | (r >> 4 & 8)); zhn = v >> 6 & 2;
            if (op < 0xb0) break;
            zrcnt += 2; if (acc) { rT -= (short)(acc - 16); acc = 0; }
            if (!r) { rT -= 16; break; }
            rT -= 21; if (rT < 0 || codehit) { zpc = (u16)(next - 2); return 1; }
        }
        break;
    case 0x127:                                         /* DAA */
        v = r = rA; f = 0;
        if ((zhn & 0x10) || (v & 15) > 9) f = 6;
        if ((rF & 1) || v > 0x99) f |= 0x60;
        if (zhn & 2) { r -= f; d = ((zhn & 0x10) && (v & 15) < 6) ? 0x10 : 0; } else { r += f; d = (v & 15) > 9 ? 0x10 : 0; }
        r &= 0xff; rA = (u8)r; rF = (u8)(szptab[r] | (f & 0x60 ? 1 : 0)); zhn = (u8)((zhn & 2) | d); break;
    }
    if (codehit) { zrcnt += rn; zpc = (u16)next; rT -= (short)acc; return 1; }
    return 0;
}

/* ---- ports ---- */
int c_in(u32 port, long t)
{
    int v = 0xff, i;
    if (!(port & 1))
    {
        v = 0; for (i = 0; i < 8; i++) if (!(port >> (8 + i) & 1)) v |= keys[i];
        v = ~v & 0xbf; if (tape_playing) v |= tape_ear(t);
        return v;
    }
    if (m128 && (port & 0xc002) == 0xc000) return ay[ay_sel];
    if (!(port & 0x20)) return joy;
    return v;
}
void c_out(u32 port, int v, long t)
{
    if (!(port & 1))
    {
        if ((v ^ ulaout) & 0x10 && beepn < 1020) { beept[beepn >> 1] = (u16)(t >> 2); beepn += 2; }
        ulaout = (u8)v; border = v & 7;
    }
    if (m128)
    {
        if (!(port & 0x8002)) { if (!(last_7ffd & 0x20)) mach_page(v); }
        else if ((port & 0xc002) == 0xc000) ay_sel = v & 15;
        else if ((port & 0xc002) == 0x8000) { ay[ay_sel] = (u8)v; ay_dirty |= ay_sel == 13 ? 3 : 1; }
    }
}

/* ---- memory pages ---- */
static void where(int s, int page) { ppn[s] = (u16)page; pg[s] = page_mem[page]; tg[s] = page_tag[page]; page_rom[s * 4] = page >= 8; }
void scr_all(void)
{
    int i; u16 *q = scrq;
    for (i = 0; i < 0x1b00; i++) scr_tag[i] &= 0xfe;
    for (i = 0; i < 768; i++) *q++ = (u16)i;
    scrq_end = q;
}
static void screen(int page)
{
    int i;
    if (scr_mem == page_mem[page]) return;
    if (scr_tag) for (i = 0; i < 0x1b00; i++) scr_tag[i] &= 0xfe;
    scr_mem = page_mem[page]; scr_tag = page_tag[page]; scr_all();
}
void mach_pages(void)                                   /* after last_7ffd or the model has changed */
{
    u32 sp = get_sp();
    if (model128)
    {
        where(0, last_7ffd & 0x10 ? 9 : 8); where(1, 5); where(2, 2); where(3, last_7ffd & 7);
        screen(last_7ffd & 8 ? 7 : 5);
    }
    else { where(0, 8); where(1, 5); where(2, 2); where(3, 0); screen(5); }
    bankptr = pg[3]; romptr = pg[0];
    set_sp(sp);
}
void mach_page(int v)
{
    u32 sp; int old3 = ppn[3], old0 = ppn[0];
    if (((v ^ last_7ffd) & 0x1f) == 0) { last_7ffd = (u8)v; return; }
    sp = get_sp(); last_7ffd = (u8)v;
    where(0, v & 0x10 ? 9 : 8); where(3, v & 7); bankptr = pg[3]; romptr = pg[0];
    if (old3 != ppn[3] || old0 != ppn[0]) jit_hash2();
    if (sp - 1 >= 0xc000) set_sp(sp);
    screen(v & 8 ? 7 : 5);
}
int mach_init(void)
{
    int i, p;
    for (i = 0; i < 256; i++) { p = i; p ^= p >> 4; p ^= p >> 2; p ^= p >> 1; szptab[i] = (u8)((p & 1 ? 0 : 2) | (i ? 0 : 4) | (i >> 4 & 8)); }
    mem64 = grab(65536L); tag64 = grab(65536L); vols = grab(12288L);
    if (!mem64 || !tag64 || !vols) return 0;
    page_hit[5] = vols; page_vol[5] = vols + 2048; page_hit[2] = vols + 4096; page_vol[2] = vols + 6144; page_hit[0] = vols + 8192; page_vol[0] = vols + 10240;
    return 1;
}
/* 48K: 0x8000 is at the start of the 64K, so that one signed word reaches everything */
int mach_model(int is128)
{
    int i;
    if (is128)
    {
        if (!rom128) return 0;
        if (!mem128)
        {
            mem128 = grab(6 * 16384L); tag128 = grab(8 * 16384L);
            if (!mem128 || !tag128) { if (mem128) { Mfree(mem128); mem128 = 0; } return 0; }
        }
    }
    else if (!rom48) return 0;
    jit_forget();
    model128 = m128 = (u8)(is128 != 0); last_7ffd = 0; frame_t = is128 ? T_FRAME128 : T_FRAME48;
    scr_mem = 0; scr_tag = 0;
    memset(tag64, 0, 65536L);
    if (is128)
    {
        static const u8 bank[6] = { 0, 1, 3, 4, 6, 7 };
        memset(tag128, 0, 6 * 16384L); memset(tag128 + 6 * 16384L, TG_ROM, 2 * 16384L);
        for (i = 0; i < 6; i++) { page_mem[bank[i]] = mem128 + i * 16384L; page_tag[bank[i]] = tag128 + i * 16384L; }
        page_mem[5] = mem64; page_mem[2] = mem64 + 16384; page_tag[5] = tag64; page_tag[2] = tag64 + 16384;
        page_mem[8] = rom128; page_mem[9] = rom128 + 16384; page_tag[8] = tag128 + 6 * 16384L; page_tag[9] = tag128 + 7 * 16384L;
        mbase = mem64 + 32768L; tbase = tag64 + 32768L;
    }
    else
    {
        page_mem[2] = mem64; page_mem[0] = mem64 + 16384; page_mem[8] = mem64 + 32768L; page_mem[5] = mem64 + 49152L;
        page_tag[2] = tag64; page_tag[0] = tag64 + 16384; page_tag[8] = tag64 + 32768L; page_tag[5] = tag64 + 49152L;
        memcpy(page_mem[8], rom48, 16384); memset(page_tag[8], TG_ROM, 16384);
        mbase = mem64 + 32768L; tbase = tag64 + 32768L;
    }
    spbase = 0; zr[8] = 0;
    mach_reset();
    return 1;
}
void mach_reset(void)
{
    int i;
    for (i = 0; i < 8; i++) zr[i] = -1;
    last_7ffd = 0; zr[8] = (long)spbase; mach_pages();
    for (i = 0; i < 8; i++) if (page_mem[i] && (model128 || i == 5 || i == 2 || i == 0)) memset(page_mem[i], 0, 16384);
    jit_forget();
    set_sp(0xffff); zpc = 0; iff1 = iff2 = 0; zi = 0x3f; zim = 0; zhn = zhn_ = 0; rF = 0; rT = 0; over = 0; zexit = 0; zr7 = 0;
    ulaout = 0; border = 7; beepn = 0; memset(ay, 0, 16); ay[7] = 0x3f; ay_dirty = 3; typetext = 0;
    scr_all();
}
int rom_load(const char *dir)
{
    char n[200]; long z; u8 *p; int r = 0;
    sprintf(n, "%s48.ROM", dir); p = mload(n, &z);
    if (!p || z < 16384) { if (p) Mfree(p); sprintf(n, "%sSPECTRUM.ROM", dir); p = mload(n, &z); }
    if (p && z >= 16384) { rom48 = p; have_48 = 1; r |= 1; }
    sprintf(n, "%s128.ROM", dir); p = mload(n, &z);
    if (p && z >= 32768L) { rom128 = p; have_128 = 1; r |= 2; }
    else
    {
        u8 *q; if (p) Mfree(p);                         /* or in two files */
        sprintf(n, "%s128-0.ROM", dir); p = mload(n, &z); sprintf(n, "%s128-1.ROM", dir); q = z >= 16384 && p ? mload(n, &z) : 0;
        if (p && q && z >= 16384) { rom128 = Malloc(32768L); if (rom128) { memcpy(rom128, p, 16384); memcpy(rom128 + 16384, q, 16384); have_128 = 1; r |= 2; } }
        if (p) Mfree(p); if (q) Mfree(q);
    }
    if (!have_48 && have_128) { rom48 = rom128 + 16384; have_48 = 1; r |= 1; }
    return r;
}

/* one ROM file: 16K for the 48K, 32K for the 128K */
int rom_file(const char *path)
{
    long z; u8 *p = mload(path, &z);
    if (!p) return 0;
    if (z == 16384) { rom48 = p; have_48 = 1; return 1; }
    if (z == 32768L) { rom128 = p; have_128 = 1; if (!have_48) { rom48 = p + 16384; have_48 = 1; } return 1; }
    Mfree(p); return 0;
}

/* exact flags and R, or fast ones; between two frames */
void set_exact(int on)
{
    if (on == opt_exact) return;
    if (on) zrcnt = (u8)(zrofs - (rT >> 2)); else zrofs = (u8)(zrcnt + (rT >> 2));
    opt_exact = (u8)on; opt_stack = on ? 2 : 0; jit_flush();       /* protections decrypt themselves through the stack */
}
/* ---- running ---- */
static void interrupt(void)
{
    if (zexit == X_HALT) { zpc++; zexit = X_TIME; }
    iff1 = iff2 = 0; push(zpc); zrcnt++;
    if (zim == 2) { u32 a = (u32)zi << 8 | 0xff; zpc = (u16)(zpeek(a) | zpeek((a + 1) & 0xffff) << 8); rT -= 19; }
    else { zpc = 0x38; rT -= 13; }
}
/* types on the 48K's keyboard through the ROM's variables: LAST-K and bit 5 of FLAGS */
static void type_frame(void)
{
    if (!typetext) return;
    if (typing > 0) { typing--; return; }
    if (model128)                                       /* the menu's first line is the tape loader */
    {
        if (typing == 0) { keys[6] |= 1; typing = -1; } else if (typing-- < -6) { keys[6] &= ~1; typetext = 0; }
        return;
    }
    if (!*typetext) { typetext = 0; return; }
    if (!(zpeek(0x5c3b) & 0x20)) { zpoke(0x5c08, *typetext++); zpoke(0x5c3b, zpeek(0x5c3b) | 0x20); }
}
void auto_load(void) { static const u8 load[] = { 0xef, '"', '"', 13, 0 }; typetext = load; typing = model128 ? 130 : 100; }

static void key_table(void)
{
    static u32 k0 = 1, k1; static u8 t[256]; int i, b;
    if (((u32 *)keys)[0] == k0 && ((u32 *)keys)[1] == k1) return;
    k0 = ((u32 *)keys)[0]; k1 = ((u32 *)keys)[1];
    for (i = 1; i < 256; i++) { for (b = 0; !(i >> b & 1); b++) ; t[i] = t[i & (i - 1)] | keys[b]; }
    for (i = 0; i < 256; i++) keytab[i] = (u8)(~t[255 - i] & 0xbf);
}
void mach_frame(void)
{
    long t; int n;
    frame_len = frame_cut && !tape_playing && !tape_pending() ? frame_cut : frame_t;    /* a tape needs the real time */
    type_frame(); key_table(); set_exact(opt_true || tape_pending());
    beepn = 0; rT = (short)-over;
    if (iff1) interrupt();
    t = 0;                                              /* the time at which the slice began */
    while (t < frame_len)
    {
        n = (int)(frame_len - t > T_SLICE_MAX ? frame_len / 3 : frame_len - t);
        rT = (short)(rT + n); t += n; slice_end = t;
        if (zexit == X_HALT) { if (rT > 0) { zrcnt += (u8)(rT >> 2); rT = 0; } }
        else while (rT >= 0)
        {
            run_z80();
            if (zexit == X_TRAP) { tape_fast(); zexit = X_TIME; if (rT > 0) rT = 0; }
            else break;
        }
    }
    over = -rT;
    tape_frame(frame_len);
    frames++; zrofs += (u8)(frame_len >> 2);
    video_flash();
}
