/* Runs TESTER.TOS on the host and compares the compiled code with the interpreter in ref.c.
   host [-c 1|2] [-shot n file.ppm] [-prof] program arguments...   -c 1: each frame; 2: also each time a block is looked up
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later */
#include "cpu.h"
#include "ref.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <strings.h>
uint32_t io_rd(uint32_t a, int n) { (void)a; (void)n; return 0; } void io_wr(uint32_t a, uint32_t v, int n) { (void)a; (void)v; (void)n; }
extern uint32_t *prof;
static uint32_t brk_, base; static int running = 1, check, shot, frame, retcode; static const char *shotname;
static struct { char n[24]; uint32_t a; } sy[4000]; static int nsy;
static uint32_t S(const char *n) { for (int i = 0; i < nsy; i++) if (!strcmp(sy[i].n, n)) return sy[i].a; fprintf(stderr, "no symbol %s\n", n); exit(2); }
void fault(int v, const char *w) { fprintf(stderr, "68000 exception %d at %x (%s) frame %d\n", v, pc - base, w ? w : "", frame); for (int i = 0; i < 16; i++) fprintf(stderr, "%x%c", R[i], i % 8 == 7 ? '\n' : ' '); int b = 0; for (int i = 1; i < nsy; i++) if (sy[i].a <= pc && (sy[b].a > pc || sy[i].a > sy[b].a)) b = i; fprintf(stderr, "in %s+%x\n", sy[b].n, pc - sy[b].a); exit(3); }
static char *gs(uint32_t a) { return (char *)mem + a; }
static FILE *fh[20];
static char *host(const char *g) { static char o[600]; if (strchr(g, '/')) return strcpy(o, g); DIR *d = opendir("."); struct dirent *e; strcpy(o, g); while (d && (e = readdir(d))) if (!strcasecmp(e->d_name, g)) strcpy(o, e->d_name); if (d) closedir(d); return o; }
void trap_hook(int n) {
    uint32_t sp = R[15]; int f = rd(sp, 2); uint32_t r = 0;
#define A2(o) rd(sp + o, 2)
#define A4(o) rd(sp + o, 4)
    if (n == 1) switch (f) {
        case 0: running = 0; break; case 0x4c: running = 0; retcode = A2(2); break;
        case 2: putchar(A2(2)); break; case 9: fputs(gs(A4(2)), stdout); break; case 0x4a: break;
        case 0x48: { uint32_t k = A4(2); if (k == 0xffffffff) { r = memsize - 65536 - brk_; break; } r = brk_; brk_ = (brk_ + k + 15) & ~15u; if (brk_ > memsize - 65536) { brk_ = r; r = 0; } break; }
        case 0x49: break; case 0x3d: case 0x3c: { int h = 6; while (fh[h]) h++; fh[h] = fopen(host(gs(A4(2))), f == 0x3d ? "rb" : "wb"); r = fh[h] ? h : -33; break; }
        case 0x3e: if (A2(2) > 5) { fclose(fh[A2(2)]); fh[A2(2)] = 0; } break; case 0x3f: r = fread(gs(A4(8)), 1, A4(4), fh[A2(2)]); break;
        case 0x40: r = fwrite(gs(A4(8)), 1, A4(4), A2(2) < 6 ? stdout : fh[A2(2)]); break; case 0x42: fseek(fh[A2(6)], (int32_t)A4(2), A2(8)); r = ftell(fh[A2(6)]); break;
        default: r = -32;
    } else r = 0;
    R[0] = r;
}
/* ---- the comparison ---- */
static uint8_t *mine[10]; static uint8_t zofs, r7, ulast; static uint32_t s_zr, s_hn, s_slice, s_keys, s_pages; static int m128_, last7, aysel; static uint8_t ay_[16]; static long ft; static int full;
static uint8_t inq[1 << 20]; static uint32_t iw, ir; static double inp[1 << 20], tin; static int useq;
int zin(int p) {
    if (useq) { if (ir == iw) { printf("the reference reads a port more often\n"); return 255; } return inq[ir++ & 0xfffff]; }
    if (!(p & 1)) { int v = 0; for (int i = 0; i < 8; i++) if (!(p >> (8 + i) & 1)) v |= mem[s_keys + i]; return ~v & 0xbf; }
    if (m128_ && (p & 0xc002) == 0xc000) return ay_[aysel]; if (!(p & 0x20)) return mem[S("_joy")]; return 255;
}
static void pages(void) { zmem[1] = mine[5]; zmem[2] = mine[2]; if (m128_) { zmem[0] = mine[last7 & 16 ? 9 : 8]; zmem[3] = mine[last7 & 7]; } else { zmem[0] = mine[8]; zmem[3] = mine[0]; } zrom[0] = 1; }
void zout(int p, int v) { if (m128_) { if (!(p & 1)) ; if (!(p & 0x8002)) { if (!(last7 & 32)) { last7 = v; pages(); } } else if ((p & 0xc002) == 0xc000) aysel = v & 15; else if ((p & 0xc002) == 0x8000) ay_[aysel] = v; } }
static int xr; int zr(void) { if (xr) return (zm1 & 0x7f) | r7; return ((zofs + ((z.t + 9) >> 2)) & 0x7f) | r7; }
void zsetr(int v) { zm1 = v; zofs = v - (int)(z.t >> 2); r7 = v & 0x80; }
static int ccrz(int c) { return (c & 1) | (c & 2) << 1 | (c & 4) << 4 | (c & 8) << 4; }
static uint32_t Q(int i) { return rd(s_zr + 4 * i, 4); }
static void sync_(void) {
    m128_ = mem[S("_m128")]; ft = rd(S("_frame_t"), 4); last7 = mem[S("_last_7ffd")]; zofs = mem[S("_zrofs")]; zm1 = mem[S("_zrcnt")]; xr = mem[S("_opt_exact")]; r7 = mem[S("_zr7")];
    for (int i = 0; i < 10; i++) { uint32_t a = rd(s_pages + 4 * i, 4); if (!mine[i]) mine[i] = malloc(16384); if (a) memcpy(mine[i], mem + a, 16384); }
    uint32_t a = Q(0), h = Q(1), b = Q(2), d = Q(3), f = Q(4);
    z.a = a; z.a_ = a >> 16; z.h = h >> 8; z.l = h; z.h_ = h >> 24; z.l_ = h >> 16; z.b = b >> 8; z.c = b; z.b_ = b >> 24; z.c_ = b >> 16; z.d = d >> 8; z.e = d; z.d_ = d >> 24; z.e_ = d >> 16;
    z.f = ccrz(f) | mem[s_hn]; z.f_ = ccrz(f >> 16) | mem[S("_zhn_")]; z.ix = Q(6); z.iy = Q(7); z.sp = Q(8) - rd(S("_spbase"), 4); z.pc = rd(S("_zpc"), 2);
    z.i = mem[S("_zi")]; z.im = mem[S("_zim")]; z.iff1 = mem[S("_iff1")]; z.iff2 = mem[S("_iff2")]; z.t = 0; z.halted = 0; memset(ay_, 0, 16); memcpy(ay_, mem + S("_ay"), 16); aysel = mem[S("_ay_sel")]; pages();
}
static void show(const char *w, uint32_t *q, int hn, int sp, int zpc) {
    printf("%s: frame %d\n  want pc %04x a %02x f %02x bc %02x%02x de %02x%02x hl %02x%02x ix %04x iy %04x sp %04x t %ld\n", w, frame, z.pc, z.a, z.f, z.b, z.c, z.d, z.e, z.h, z.l, z.ix, z.iy, z.sp, z.t);
    printf("  got  pc %04x a %02x f %02x bc %04x de %04x hl %04x ix %04x iy %04x sp %04x\n", zpc, q[0] & 255, ccrz(q[4]) | hn, q[2] & 0xffff, q[3] & 0xffff, q[1] & 0xffff, q[6] & 0xffff, q[7] & 0xffff, sp);
}
static int syncat = -1; static uint16_t hist[256]; static int nh; static struct { int pc; long t; } dh[8]; static int dn;
static void bad(const char *w, uint32_t *q, int sp, int zpc) { show(w, q, mem[s_hn], sp, zpc); printf("  the last ones:"); for (int i = getenv("STOPAT") ? 0 : 240; i < 256; i++) printf(" %04x", hist[(nh + i) & 255]); printf("\n  looked up:"); for (int i = 0; i < 8; i++) printf(" %04x@%ld", dh[(dn + i) & 7].pc, dh[(dn + i) & 7].t); if (getenv("EDGES")) { int l = -1; double t0 = 0; for (uint32_t i = iw - atoi(getenv("EDGES")); i < iw; i++) { int b = inq[i & 0xfffff] >> 6 & 1; if (b != l) { printf(" %.0f", inp[i & 0xfffff] - t0); t0 = inp[i & 0xfffff]; l = b; } } printf(" ..%.0f", inp[(iw - 1) & 0xfffff] - t0); } printf("\n  stack mode %d  memory at the last block:", mem[S("_opt_stack")]); { int a1 = dh[(dn - 2) & 7].pc; for (int k = 0; k < 24; k++) printf(" %02x", zmem[(a1 + k & 0xffff) >> 14][(a1 + k) & 0x3fff]); } printf("\n  code:"); int a0 = hist[(nh - 1) & 255]; for (int k = 0; k < 8; k++) printf(" %02x", zmem[(a0 + k & 0xffff) >> 14][(a0 + k) & 0x3fff]); printf("\n"); exit(1); }
static void upto(long t) { while (z.t < t) { if (z.halted) { zm1 += (t - z.t) >> 2; z.t = t; break; } if (hist[(nh - 1) & 255] != z.pc) hist[nh++ & 255] = z.pc; static int sa = -1; if (sa < 0) sa = getenv("STOPAT") ? strtol(getenv("STOPAT"), 0, 16) : 0; if (sa && z.pc == sa) { FILE *f = fopen("stop.bin", "wb"); for (int i = 1; i < 4; i++) fwrite(zmem[i], 1, 16384, f); fclose(f); uint32_t q[9] = { 0 }; bad("stopped", q, 0, 0); } zstep(); } }
static int regs(uint32_t *q, int sp, int zpc) {
    if ((q[0] & 255) != z.a || (q[1] & 0xffff) != (z.h << 8 | z.l) || (q[2] & 0xffff) != (z.b << 8 | z.c) || (q[3] & 0xffff) != (z.d << 8 | z.e) || (q[6] & 0xffff) != z.ix || (q[7] & 0xffff) != z.iy || (sp & 0xffff) != z.sp || zpc != z.pc) return 0;
    if (q[1] >> 16 != (z.h_ << 8 | z.l_) || q[2] >> 16 != (z.b_ << 8 | z.c_) || q[3] >> 16 != (z.d_ << 8 | z.e_)) return 0;
    if (full && (ccrz(q[4]) | mem[s_hn]) != z.f) return 0; return 1;
}
static void at_disp(void) { if (getenv("WATCH")) { int a = strtol(getenv("WATCH"), 0, 16), pp = a >> 14 == 1 ? 5 : a >> 14 == 2 ? 2 : 0; static int o = -1; uint32_t tp = S("_page_tag"), vp = S("_page_vol"), hp = S("_page_hit"); int f = a & 0x3fff, v = mem[rd(s_pages + 4 * pp, 4) + f] | mem[rd(tp + 4 * pp, 4) + f] << 8 | (mem[rd(vp + 4 * pp, 4) + f / 8] >> (f & 7) & 1) << 16 | (mem[rd(hp + 4 * pp, 4) + f / 8] >> (f & 7) & 1) << 17; if (v != o) fprintf(stderr, "%04x@%d.%ld: byte %02x tag %02x vol %d hit %d\n", R[0] & 0xffff, frame, (long)(int32_t)rd(s_slice, 4) - (int16_t)R[7], v & 255, v >> 8 & 255, v >> 16 & 1, v >> 17); o = v; } static int all = -1; if (all < 0) all = getenv("LOG") != 0; if (all) fprintf(stderr, "%04x %ld\n", R[0] & 0xffff, (long)(int32_t)rd(s_slice, 4) - (int16_t)R[7]);
    uint32_t q[9] = { R[2], R[3], R[4], R[5], R[6], R[7], R[10], R[11], R[12] }; long t = (int32_t)rd(s_slice, 4) - (int16_t)R[7]; int sp = (R[12] - rd(S("_spbase"), 4)) & 0xffff;
    dh[dn & 7].pc = R[0] & 0xffff; dh[dn++ & 7].t = t; upto(t); if (z.halted) return; if (z.t != t) { printf("time %ld, want %ld\n", t, z.t); bad("time", q, sp, R[0] & 0xffff); } if (!regs(q, sp, R[0] & 0xffff)) bad("registers", q, sp, R[0] & 0xffff);
}
static void at_frame(void) { ft = rd(S("_frame_len"), 4);
    uint32_t q[9]; for (int i = 0; i < 9; i++) q[i] = Q(i); long t = ft - (int16_t)q[5]; int sp = (q[8] - rd(S("_spbase"), 4)) & 0xffff, zpc = rd(S("_zpc"), 2);
    upto(t); if (z.t != t && !z.halted) { printf("time %ld want %ld\n", t, z.t); bad("frame time", q, sp, zpc); }
    if (!regs(q, sp, zpc)) bad("registers at the frame's end", q, sp, zpc);
    for (int i = 0; i < 8; i++) if (m128_ || i == 0 || i == 2 || i == 5) { uint8_t *p = mem + rd(s_pages + 4 * i, 4); if (memcmp(p, mine[i], 16384)) for (int k = 0; k < 16384; k++) if (p[k] != mine[i][k]) { int ad = (i == 5 ? 0x4000 : i == 2 ? 0x8000 : 0xc000) + k; if (!full && abs(ad - z.sp) < 100) { mine[i][k] = p[k]; continue; }    /* flags that nothing uses, pushed by an interrupt */ printf("bank %d offset %04x: %02x, want %02x\n", i, k, p[k], mine[i][k]); bad("memory", q, sp, zpc); } }
    z.t = t - ft; zofs += ft >> 2; if (z.iff1) zint();
}
static void picture(void) {
    static const uint8_t c[8][3] = { {0,0,0},{0,0,205},{205,0,0},{205,0,205},{0,205,0},{0,205,205},{205,205,0},{205,205,205} }; uint8_t *v = mem + rd(S("_vbuf"), 4); int b = mem[S("_border")];
    FILE *f = fopen(shotname, "wb"); fprintf(f, "P6\n320 200\n255\n");
    for (int y = 0; y < 200; y++) for (int x = 0; x < 320; x++) { uint8_t *p = v + y * 160 + (x >> 4) * 8 + (x >> 3 & 1); int k = 0; for (int i = 0; i < 4; i++) k |= (p[i * 2] >> (7 - (x & 7)) & 1) << i; int br = k > 8; int o = k == 0 ? b : k & 7; for (int i = 0; i < 3; i++) { int q = c[o][i]; fputc(br && k && q ? 255 : q, f); } }
    fclose(f);
}
int main(int argc, char **argv) {
    int a = 1; bool pr = false; memsize = 0x400000; mem = calloc(1, memsize);
    while (a < argc && argv[a][0] == '-' && argv[a][1]) { if (!strcmp(argv[a], "-c")) check = atoi(argv[++a]); else if (!strcmp(argv[a], "-shot")) { shot = atoi(argv[++a]); shotname = argv[++a]; } else if (!strcmp(argv[a], "-prof")) pr = true; a++; }
    FILE *f = fopen(argv[a], "rb"); uint8_t h[28]; if (!f || fread(h, 1, 28, f) != 28) return 2;
#define H(o) (h[o] << 24 | h[o+1] << 16 | h[o+2] << 8 | h[o+3])
    uint32_t t = H(2), d = H(6), b = H(10), s = H(14); base = 0x20100; fread(mem + base, 1, t + d, f); uint8_t *sb = malloc(s); fread(sb, 1, s, f);
    for (uint32_t i = 0; i + 14 <= s; i += 14) { char *n = sy[nsy].n; memcpy(n, sb + i, 8); int ty = sb[i+8] << 8 | sb[i+9]; uint32_t v = sb[i+10] << 24 | sb[i+11] << 16 | sb[i+12] << 8 | sb[i+13]; if ((ty & 0xff) == 0x48 && i + 28 <= s) { memcpy(n + 8, sb + i + 14, 14); i += 14; } if (!(ty & 0x0700)) continue; sy[nsy++].a = base + v; }
    { uint32_t o = 0; for (int i = 0; i < 4; i++) o = o << 8 | fgetc(f); if (o) { uint32_t p = base + o; wr(p, rd(p, 4) + base, 4); int c; while ((c = fgetc(f)) > 0) { if (c == 1) { p += 254; continue; } p += c; wr(p, rd(p, 4) + base, 4); } } }
    uint32_t bp = base - 256; char tail[200] = ""; for (int i = a + 1; i < argc; i++) { strcat(tail, " "); strcat(tail, argv[i]); } full = argc > a + 3 && strchr(argv[a + 3], (int)115) != 0;
    wr(bp, bp, 4); wr(bp + 4, memsize - 65536, 4); wr(bp + 8, base, 4); wr(bp + 12, t, 4); wr(bp + 16, base + t, 4); wr(bp + 20, d, 4); wr(bp + 24, base + t + d, 4); wr(bp + 28, b, 4); mem[bp + 128] = strlen(tail); strcpy((char *)mem + bp + 129, tail);
    brk_ = (base + t + d + b + 40000) & ~15u; set_sr(0); R[15] = memsize - 65536 - 8; wr(R[15] + 4, bp, 4); pc = base;
    uint32_t p_begin = S("_t_begin"), p_frame = S("_t_frame"), p_drawn = S("_t_drawn"), p_disp = S("_t_disp"), p_disp48 = S("_t_disp48"); s_zr = S("_zr"); s_hn = S("_zhn"); s_slice = S("_slice_end"); s_keys = S("_keys"); s_pages = S("_page_mem");
    uint32_t p_in = S("_t_in"), inret = 0; useq = getenv("SYNCAT") != 0;
    uint64_t c0 = 0, cz = 0, cv = 0; if (pr) prof = calloc(4, 0x200000); static uint64_t pf[10000];
    while (running) {
        if (useq && !inret && pc == p_in) { inret = rd(R[15], 4) + 2; tin = (double)frame * ft + (int32_t)rd(s_slice, 4) - (int16_t)R[7] + rd(inret - 2, 2); } else if (inret && pc == inret) { inq[iw & 0xfffff] = R[0]; inp[iw++ & 0xfffff] = tin; inret = 0; }
        if (pc == p_begin) { if (getenv("SYNCAT")) syncat = atoi(getenv("SYNCAT")); if (check) sync_(); c0 = cycles; if (z.iff1 && check && syncat < 0) zint(); if (prof) memset(prof, 0, 0x800000); }
        else if ((pc == p_disp || pc == p_disp48) && check > 1 && syncat < 0) at_disp();
        else if (pc == p_frame) { cz += cycles - c0; if (frame < 10000) pf[frame] = cycles - c0; c0 = cycles; if (check && syncat < 0) at_frame(); if (frame == syncat) { sync_(); ir = iw; z.t = -(int16_t)Q(5); zofs += 0; z.halted = rd(S("_zexit"), 2) == 1; if (z.iff1) zint(); full = getenv("FULL") != 0; syncat = -1; } }
        else if (pc == p_drawn) { cv += cycles - c0; c0 = cycles; if (++frame == shot) picture(); }
        step();
    }
    if (frame) { printf("%d frames: Z80 %.0f cycles a frame, drawing %.0f; %.0f%% of a Spectrum on an 8 MHz ST\n", frame, (double)cz / frame, (double)cv / frame, 100.0 * 160256 / ((double)(cz + cv) / frame)); int l = frame / 3; uint64_t q = 0; for (int i = frame - l; i < frame; i++) q += pf[i]; if (l) printf("the last third: Z80 %.0f cycles a frame, %.0f%%\n", (double)q / l, 100.0 * 160256 / ((double)q / l + (double)cv / frame)); }
    if (getenv("DUMP")) { FILE *f = fopen(getenv("DUMP"), "wb"); int pp[3] = { 5, 2, 0 }; for (int i = 0; i < 3; i++) fwrite(mem + rd(s_pages + 4 * pp[i], 4), 1, 16384, f); fclose(f); for (int i = 0; i < 9; i++) printf("%08x ", Q(i)); printf("dlen %d dpos %d\n", rd(S("_dlen_s5"), 4), rd(S("_dpos_s5"), 4)); }
    if (getenv("STATE")) { uint32_t p0 = rd(S("_zpc"), 2); printf("pc %04x iff %d halt %d at %d of %d phase %d playing %d\n", p0, mem[S("_iff1")], rd(S("_zexit"), 2), rd(S("_at_s5"), 4), rd(S("_tn_s5"), 4), rd(S("_phase_s5"), 4), mem[S("_tape_playing")]); }
    if (prof) {
        static uint64_t sm[4000]; uint64_t all = 0; uint32_t jb = rd(S("_jit_buf"), 4), heads = 0; (void)heads;
        for (uint32_t i = 0; i < 0x200000; i++) if (prof[i]) { uint32_t ad = i * 2; int b2 = 3998; if (ad >= jb && ad < jb + 200000) b2 = 3999; else for (int j = 0; j < nsy; j++) if (sy[j].a <= ad && ad < jb && (b2 == 3998 || sy[j].a > sy[b2].a)) b2 = j; sm[b2] += prof[i]; all += prof[i]; }
        for (int k = 0; k < 14; k++) { int m = 0; for (int i = 0; i < 4000; i++) if (sm[i] > sm[m]) m = i; if (!sm[m]) break; printf("%5.1f%% %s\n", 100.0 * sm[m] / all, m == 3999 ? "compiled code" : m == 3998 ? "?" : sy[m].n); sm[m] = 0; }
        /* the busiest blocks */
        uint32_t hd = S("_heads"); static struct { uint32_t e; uint64_t c; } bl[4000]; int nb = 0;
        for (int i = 0; i < 640; i++) for (uint32_t b2 = rd(hd + 4 * i, 4); b2 && nb < 4000; b2 = rd(b2, 4)) bl[nb++].e = b2 + 14;
        for (int i = 0; i < nb; i++) { uint32_t end = jb + 200000; for (int j = 0; j < nb; j++) if (bl[j].e > bl[i].e && bl[j].e < end) end = bl[j].e; for (uint32_t a2 = bl[i].e; a2 < end; a2 += 2) bl[i].c += prof[a2 >> 1]; }
        for (int k = 0; k < 6; k++) { int m = 0; for (int i = 0; i < nb; i++) if (bl[i].c > bl[m].c) m = i; if (!bl[m].c) break; int zp = rd(bl[m].e - 2, 2), ln = mem[bl[m].e - 8]; printf("%5.1f%% block %04x:", 100.0 * bl[m].c / all, zp); for (int i = 0; i < ln && i < 40; i++) printf(" %02x", zmem[0] ? zmem[(zp + i & 0xffff) >> 14][(zp + i) & 0x3fff] : 0); printf("\n   "); for (int i = 0; i < 80; i += 2) if (prof[(bl[m].e + i) >> 1]) printf(" %04x:%.1f", rd(bl[m].e + i, 2), 100.0 * prof[(bl[m].e + i) >> 1] / all); printf("\n"); bl[m].c = 0; }
    }
    return retcode;
}
