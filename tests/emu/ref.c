/* A plain Z80 interpreter to compare the compiled code with: written for clarity, not from the compiler's tables.
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later */
#include "ref.h"
int zm1; Z80 z; uint8_t *zmem[4]; uint8_t zrom[4];
static uint8_t R1(int a) { a &= 0xffff; return zmem[a >> 14][a & 0x3fff]; }
static void W1(int a, int v) { a &= 0xffff; if (!zrom[a >> 14]) zmem[a >> 14][a & 0x3fff] = v; }
static int R2(int a) { return R1(a) | R1(a + 1) << 8; }
static void W2(int a, int v) { W1(a, v & 255); W1(a + 1, v >> 8 & 255); }
#define CF 1
#define NF 2
#define PF 4
#define HF 16
#define ZF 64
#define SF 128
static int par(int v) { v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return v & 1 ? 0 : PF; }
static int sz(int v) { return (v & 0x80) | (v & 255 ? 0 : ZF); }
static int pc1(void) { return R1(z.pc++); }
static int pc2(void) { int v = R2(z.pc); z.pc += 2; return v; }
#define BC (z.b << 8 | z.c)
#define DE (z.d << 8 | z.e)
static int ix;                  /* 0 HL, 1 IX, 2 IY */
static int hl(void) { return ix == 0 ? z.h << 8 | z.l : ix == 1 ? z.ix : z.iy; }
static void sethl(int v) { v &= 0xffff; if (ix == 0) { z.h = v >> 8; z.l = v; } else if (ix == 1) z.ix = v; else z.iy = v; }
static int get(int r) { switch (r) { case 0: return z.b; case 1: return z.c; case 2: return z.d; case 3: return z.e; case 4: return hl() >> 8; case 5: return hl() & 255; case 7: return z.a; } return 0; }
static void set(int r, int v) { v &= 255; switch (r) { case 0: z.b = v; break; case 1: z.c = v; break; case 2: z.d = v; break; case 3: z.e = v; break; case 4: sethl(v << 8 | (hl() & 255)); break; case 5: sethl((hl() & 0xff00) | v); break; case 7: z.a = v; } }
static int rp(int p) { return p == 0 ? BC : p == 1 ? DE : p == 2 ? hl() : z.sp; }
static void setrp(int p, int v) { if (p == 0) { z.b = v >> 8; z.c = v; } else if (p == 1) { z.d = v >> 8; z.e = v; } else if (p == 2) sethl(v); else z.sp = v; }
static void push(int v) { z.sp -= 2; W2(z.sp, v); }
static int pop(void) { int v = R2(z.sp); z.sp += 2; return v; }
static int cond(int y) { static const int m[] = { ZF, CF, PF, SF }; int s = !!(z.f & m[y >> 1]); return y & 1 ? s : !s; }
static void alu(int k, int v) {
    int c = z.f & 1, r, a = z.a;
    switch (k) {
    case 0: case 1: r = a + v + (k ? c : 0); z.f = sz(r) | ((a ^ v ^ r) & HF) | ((~(a ^ v) & (a ^ r) & 0x80) ? PF : 0) | (r >> 8 & 1); z.a = r; break;
    case 2: case 3: case 7: r = a - v - (k == 3 ? c : 0); z.f = sz(r) | ((a ^ v ^ r) & HF) | (((a ^ v) & (a ^ r) & 0x80) ? PF : 0) | NF | (r >> 8 & 1); if (k != 7) z.a = r; break;
    case 4: z.a &= v; z.f = sz(z.a) | par(z.a) | HF; break;
    case 5: z.a ^= v; z.f = sz(z.a) | par(z.a); break;
    case 6: z.a |= v; z.f = sz(z.a) | par(z.a); break;
    }
}
static int incd(int v, int d) { int r = (v + d) & 255; z.f = (z.f & CF) | sz(r) | ((v ^ d ^ r) & HF ? HF : 0) | (d < 0 ? NF : 0) | (d > 0 ? (r == 0x80 ? PF : 0) : (r == 0x7f ? PF : 0)); if (d < 0) z.f = (z.f & ~HF) | ((v & 15) == 0 ? HF : 0); return r; }
static int rot(int k, int v) {
    int c = z.f & 1, o; 
    switch (k) { case 0: o = v >> 7; v = v << 1 | o; break; case 1: o = v & 1; v = v >> 1 | o << 7; break; case 2: o = v >> 7; v = v << 1 | c; break; case 3: o = v & 1; v = v >> 1 | c << 7; break;
    case 4: o = v >> 7; v <<= 1; break; case 5: o = v & 1; v = v >> 1 | (v & 0x80); break; case 6: o = v >> 7; v = v << 1 | 1; break; default: o = v & 1; v >>= 1; }
    v &= 255; z.f = sz(v) | par(v) | o; return v;
}
static void cb(void) {
    int d = 0, o, v, y, a = 0; if (ix) { d = (int8_t)pc1(); a = hl() + d; } o = pc1(); y = o >> 3 & 7;
    int mem = ix || (o & 7) == 6, sx = ix; if (!ix) a = hl(); ix = 0; v = mem ? R1(a) : get(o & 7);
    z.t += sx ? 23 : mem ? 15 : 8;
    if (o >> 6 == 1) { if (mem) z.t -= 3; z.f = (z.f & CF) | HF | (v >> y & 1 ? 0 : ZF | PF) | (y == 7 && v & 0x80 ? SF : 0); return; }
    if (o >> 6 == 0) v = rot(y, v); else if (o >> 6 == 2) v &= ~(1 << y); else v |= 1 << y;
    if (mem) W1(a, v); if (!mem || (sx && (o & 7) != 6)) set(o & 7, v);
}
static void block(int o) {
    int d = o & 8 ? -1 : 1, H = z.h << 8 | z.l, D = DE, B = BC, v = 0, rep = 0; z.t += 16;
    switch (o & 3) {
    case 0: W1(D, R1(H)); H += d; D += d; B--; B &= 0xffff; z.f = (z.f & (CF | ZF | SF)) | (B ? PF : 0); rep = B; break;
    case 1: { int m = R1(H), r = (z.a - m) & 255; H += d; B = (B - 1) & 0xffff; z.f = (z.f & CF) | sz(r) | NF | ((z.a ^ m ^ r) & HF) | (B ? PF : 0); rep = B && r; break; }
    case 2: v = zin(B); W1(H, v); H += d; B = (B - 256) & 0xffff; z.f = (z.f & CF) | sz(B >> 8) | (v >> 6 & 2); rep = B >> 8; break;
    case 3: v = R1(H); B = (B - 256) & 0xffff; zout(B, v); H += d; z.f = (z.f & CF) | sz(B >> 8) | (v >> 6 & 2); rep = B >> 8; break;
    }
    z.h = H >> 8; z.l = H; z.d = D >> 8; z.e = D; z.b = B >> 8; z.c = B;
    if (o & 16 && rep) { z.pc -= 2; z.t += 5; }
}
static void ed(void) {
    int o = pc1(), y = o >> 3 & 7, p = y >> 1, r, v, a; ix = 0;
    if (o >> 6 == 2 && (o & 7) < 4 && y > 3) { block(o); return; }
    if (o >> 6 != 1) { z.t += 8; return; }
    switch (o & 7) {
    case 0: v = zin(BC); z.f = (z.f & CF) | sz(v) | par(v); if (y != 6) set(y, v); z.t += 12; break;
    case 1: zout(BC, y == 6 ? 0 : get(y)); z.t += 12; break;
    case 2: a = hl(); v = rp(p); if (y & 1) { r = a + v + (z.f & 1); z.f = (((a ^ r) & (v ^ r) & 0x8000) ? PF : 0); } else { r = a - v - (z.f & 1); z.f = NF | (((a ^ v) & (a ^ r) & 0x8000) ? PF : 0); }
        z.f |= (r >> 8 & 0x80) | (r & 0xffff ? 0 : ZF) | ((a ^ v ^ r) >> 8 & HF) | (r >> 16 & 1); sethl(r); z.t += 15; break;
    case 3: a = pc2(); if (y & 1) setrp(p, R2(a)); else W2(a, rp(p)); z.t += 20; break;
    case 4: v = z.a; z.a = 0; alu(2, v); z.t += 8; break;
    case 5: z.pc = pop(); z.iff1 = z.iff2; z.t += 14; break;
    case 6: z.im = (y & 3) < 2 ? 0 : (y & 3) - 1; z.t += 8; break;
    default:
        switch (y) {
        case 0: z.i = z.a; z.t += 9; break; case 1: z.t += 9; zsetr(z.a); break;
        case 2: z.a = z.i; z.f = (z.f & CF) | sz(z.a) | (z.iff2 ? PF : 0); z.t += 9; break;
        case 3: z.a = zr(); z.f = (z.f & CF) | sz(z.a) | (z.iff2 ? PF : 0); z.t += 9; break;
        case 4: v = R1(hl()); W1(hl(), (z.a & 15) << 4 | v >> 4); z.a = (z.a & 0xf0) | (v & 15); z.f = (z.f & CF) | sz(z.a) | par(z.a); z.t += 18; break;
        case 5: v = R1(hl()); W1(hl(), (v & 15) << 4 | (z.a & 15)); z.a = (z.a & 0xf0) | v >> 4; z.f = (z.f & CF) | sz(z.a) | par(z.a); z.t += 18; break;
        default: z.t += 8;
        }
    }
}
#define SWP(x, y) { uint8_t t = x; x = y; y = t; }
void zstep(void) {
    int o = pc1(), x, y, q, k, p, v, a, r, m; ix = 0; zm1++; if (o == 0xcb || o == 0xed) zm1++; else if (o == 0xdd || o == 0xfd) { int n = R1(z.pc); if (n != 0xdd && n != 0xfd && n != 0xed) zm1++; }
    if (o == 0xdd || o == 0xfd) { int n = R1(z.pc); z.t += 4; if (n == 0xdd || n == 0xfd || n == 0xed) return; ix = o == 0xdd ? 1 : 2; o = pc1(); if (o == 0xcb) { z.t -= 4; cb(); return; } }
    if (o == 0xcb) { cb(); return; } if (o == 0xed) { ed(); return; }
    x = o >> 6; y = o >> 3 & 7; k = o & 7; p = y >> 1; q = y & 1;
#define MEM (a = hl() + (ix ? (z.t += 8, (int8_t)pc1()) : 0))
    if (x == 1) {
        if (o == 0x76) { z.pc--; z.halted = 1; z.t += 4; return; }
        if (k == 6) { MEM; v = R1(a); ix = 0; set(y, v); z.t += 7; } else if (y == 6) { MEM; ix = 0; W1(a, get(k)); z.t += 7; } else { set(y, get(k)); z.t += 4; }
        return;
    }
    if (x == 2) { if (k == 6) { MEM; v = R1(a); z.t += 7; } else { v = get(k); z.t += 4; } alu(y, v); return; }
    if (x == 0) switch (k) {
    case 0: if (y == 0) z.t += 4; else if (y == 1) { SWP(z.a, z.a_); SWP(z.f, z.f_); z.t += 4; } else { v = (int8_t)pc1(); if (y == 2) { z.t += 8; if (--z.b) { z.pc += v; z.t += 5; } } else if (y == 3) { z.pc += v; z.t += 12; } else { z.t += 7; if (cond(y - 4)) { z.pc += v; z.t += 5; } } } break;
    case 1: if (q) { a = hl(); v = rp(p); r = a + v; z.f = (z.f & (SF | ZF | PF)) | ((a ^ v ^ r) >> 8 & HF) | (r >> 16); sethl(r); z.t += 11; } else { setrp(p, pc2()); z.t += 10; } break;
    case 2: switch (y) { case 0: W1(BC, z.a); z.t += 7; break; case 1: z.a = R1(BC); z.t += 7; break; case 2: W1(DE, z.a); z.t += 7; break; case 3: z.a = R1(DE); z.t += 7; break; case 4: W2(pc2(), hl()); z.t += 16; break; case 5: sethl(R2(pc2())); z.t += 16; break; case 6: W1(pc2(), z.a); z.t += 13; break; default: z.a = R1(pc2()); z.t += 13; } break;
    case 3: setrp(p, rp(p) + (q ? -1 : 1)); z.t += 6; break;
    case 4: case 5: m = k == 4 ? 1 : -1; if (y == 6) { MEM; W1(a, incd(R1(a), m)); z.t += 11; } else { set(y, incd(get(y), m)); z.t += 4; } break;
    case 6: if (y == 6) { if (ix) { a = hl() + (int8_t)pc1(); z.t += 5; } else a = hl(); W1(a, pc1()); z.t += 10; } else { set(y, pc1()); z.t += 7; } break;
    default: z.t += 4; switch (y) {
        case 0: case 1: case 2: case 3: v = z.f; z.a = rot(y, z.a); z.f = (z.f & CF) | (v & (SF | ZF | PF)); break;
        case 4: v = z.a; r = 0; if (z.f & HF || (v & 15) > 9) r = 6; if (z.f & CF || v > 0x99) r |= 0x60; a = z.f & NF ? v - r : v + r; z.f = (z.f & NF) | (r & 0x60 ? CF : 0) | ((v ^ a) & HF) | sz(a) | par(a & 255); z.a = a; break;
        case 5: z.a = ~z.a; z.f |= HF | NF; break; case 6: z.f = (z.f & (SF | ZF | PF)) | CF; break; case 7: z.f = (z.f & (SF | ZF | PF)) | (z.f & CF ? HF : CF); } }
    else switch (k) {
    case 0: z.t += 5; if (cond(y)) { z.pc = pop(); z.t += 6; } break;
    case 1: if (!q) { z.t += 10; v = pop(); if (p == 3) { z.a = v >> 8; z.f = v; } else setrp(p, v); } else if (p == 0) { z.pc = pop(); z.t += 10; } else if (p == 1) { SWP(z.b, z.b_); SWP(z.c, z.c_); SWP(z.d, z.d_); SWP(z.e, z.e_); SWP(z.h, z.h_); SWP(z.l, z.l_); z.t += 4; } else if (p == 2) { z.pc = hl(); z.t += 4; } else { z.sp = hl(); z.t += 6; } break;
    case 2: a = pc2(); z.t += 10; if (cond(y)) z.pc = a; break;
    case 3: switch (y) { case 0: z.pc = pc2(); z.t += 10; break; case 2: a = pc1(); zout(z.a << 8 | a, z.a); z.t += 11; break; case 3: a = pc1(); z.a = zin(z.a << 8 | a); z.t += 11; break; case 4: v = R2(z.sp); W2(z.sp, hl()); sethl(v); z.t += 19; break; case 5: SWP(z.d, z.h); SWP(z.e, z.l); z.t += 4; break; default: z.iff1 = z.iff2 = y == 7; z.t += 4; } break;
    case 4: a = pc2(); z.t += 10; if (cond(y)) { push(z.pc); z.pc = a; z.t += 7; } break;
    case 5: if (!q) { z.t += 11; push(p == 3 ? z.a << 8 | z.f : rp(p)); } else { a = pc2(); push(z.pc); z.pc = a; z.t += 17; } break;
    case 6: alu(y, pc1()); z.t += 7; break;
    default: push(z.pc); z.pc = y << 3; z.t += 11;
    }
}
void zint(void) {
    if (z.halted) { z.halted = 0; z.pc++; }
    zm1++; z.iff1 = z.iff2 = 0; push(z.pc);
    if (z.im == 2) { z.pc = R2(z.i << 8 | 255); z.t += 19; } else { z.pc = 0x38; z.t += 13; }
}
