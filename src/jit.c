/* SPECS: compiles Z80 code to 68000 code, a block at a time.
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE

   Registers in compiled code. The other set (EXX, EX AF) is in the high words, so EXX is three SWAPs.
     d2 A    d3 HL    d4 BC    d5 DE    d6 flags as in the 68000's CCR    d7 T-states left
     a2 IX   a3 IY    a4 the stack, a real address    a5 memory    a6 tags    d0 d1 a0 a1 free

   Memory, 48K: (a5,address.w) with the address as a signed word. 128K: only 0x4000-0xBFFF lies still, so 0x4000
   is added first; what is then positive (the ROM and the bank at 0xC000) takes a longer way.

   Flags: a pass from the end of the block to its start finds which are used, so most instructions keep none.
   C, Z, S and overflow come from the 68000. H, N and parity are worked out only where something uses them.

   Modified code: compiled bytes have a tag, and a write to one throws its block away. A byte that is written a second
   time is "volatile": operands are then read from memory each time, and opcodes are compared before they are run. */
#include "specs.h"
#include "ztab.h"

#define FC 1
#define FV 2
#define FZ 4
#define FS 8
#define FH 16
#define K_END 1
#define K_COND 2
#define K_DJ 4
#define MAXI 40
#define MAXB 230

typedef struct block
{
    struct block *next;
    u16 off;                    /* where in its 16K page */
    u8 len, pp;
    u8 sig[4];                  /* for blocks that compare: what was compared */
    u16 pc;                     /* must be the last word before the code */
} BLOCK;                        /* 14 bytes */
#define ENTRY(b) ((u16 *)(b) + 7)

u16 ppn[4];
u8 *page_mem[NPAGE], *page_tag[NPAGE], *page_hit[NPAGE], *page_vol[NPAGE];
u8 opt_exact, opt_stack, opt_step, opt_apart, tape_trap;     /* apart: for tests, each block goes through the table */
u8 *jit_buf; long jit_size;
u32 jit_blocks, jit_flushes, jit_kills, jit_vols;
u8 hash2_used;
BLOCK *heads[NPAGE][64];
static u16 *ep, *jit_end;
static u16 seen_pc[256]; static u8 seen[256];
static u16 gen;                 /* changes with each flush */

/* what the first pass finds */
static u16 ipc[MAXI + 1];
static u8 iop[MAXI][4], ilen[MAXI], iuse[MAXI], idef[MAXI], ikind[MAXI], ila[MAXI], ivol[MAXI], ipre[MAXI], iT[MAXI];
static int ni;
/* and the second needs */
static int cur, la, acc, racc, ix, cvm, cz, xv, slot;
static u8 *cp, *opb;            /* the instruction: where it is, and a copy */
static u16 *patch[MAXI + 2]; static u16 ppc[MAXI + 2]; static int npatch;

#define W(x)    (*ep++ = (u16)(x))
#define L(x)    (*(long *)ep = (long)(x), ep += 2)
#define JSR(f)  (W(0x4eb9), L(f))
#define JMP(f)  (W(0x4ef9), L(f))

static const u8 lo[8] = { 0, 4, 0, 5, 0, 3, 0, 2 };
static const u8 hi[8] = { 4, 0, 5, 0, 3, 0, 0, 0 };
static const u8 cbit[8] = { FZ, FZ, FC, FC, FV, FV, FS, FS };
static const u8 cbtst[8] = { 2, 2, 0, 0, 1, 1, 3, 3 };
static const u8 cbra[8] = { 6, 7, 4, 5, 8, 9, 10, 11 };

static void patch8(u16 *b) { *b |= (u16)(((u8 *)ep - (u8 *)b - 2) & 0xff); }

/* ---- blocks ---- */
void jit_hash2(void)
{
    int i; long *h = (long *)hash2, m = (long)t_miss;
    if (!hash2_used) return;
    for (i = 0; i < 1024; i++) { h[1] = m; h += 2; }
    hash2_used = 0;
}
void jit_flush(void)
{
    int i, j; BLOCK *b; long *h = (long *)hash1, m = (long)t_miss;
    for (i = 0; i < NPAGE; i++) for (j = 0; j < 64; j++)
    {
        for (b = heads[i][j]; b; b = b->next)
        {
            u8 *t = page_tag[i] + b->off; int n = b->len;
            while (n--) { if (t < page_tag[i] + 0x4000) *t &= 0x7f; t++; }
        }
        heads[i][j] = 0;
    }
    for (i = 0; i < 8192; i++) { h[1] = m; h += 2; }
    for (i = 0; i < 256; i++) seen[i] = 255;
    hash2_used = 1; jit_hash2();
    ep = (u16 *)jit_buf; jit_end = (u16 *)(jit_buf + jit_size - 7000);
    gen++; jit_flushes++;
}
void jit_forget(void)
{
    int i;
    for (i = 0; i < NPAGE; i++) if (page_hit[i])
    {
        u32 *p = (u32 *)page_hit[i], *q = (u32 *)page_vol[i]; int n = 512;
        while (n--) { *p++ = 0; *q++ = 0; }
    }
    opt_stack = opt_exact ? 2 : 0;
    jit_flush();
}
/* The hash tables have 8 bytes a place: the address as a word, 2 bytes unused, the code. */
static u8 *hash_at(u32 pc)
{
    if (m128 && ((pc + 0x4000) & 0x8000) == 0) return hash2 + ((pc & 0x3ff) << 3);
    return hash1 + ((((pc << 3) & 0xffff) ^ 0x8000));
}
static void hash_set(u32 pc, u8 *code)
{
    u8 *h = hash_at(pc);
    if (h >= hash2 && h < hash2 + 8192) hash2_used = 1;
    *(u16 *)h = (u16)pc; *(u8 **)(h + 4) = code;
}
static void kill(BLOCK *b, BLOCK **from)
{
    u16 *e = ENTRY(b); u8 *h = hash_at(b->pc);
    *from = b->next;
    if (*(u8 **)(h + 4) == (u8 *)e) *(long *)(h + 4) = (long)t_miss;
    e[0] = 0x4eb9; *(long *)(e + 1) = (long)t_relink;
    jit_kills++; flush_cache();
}
/* a compiled byte is about to change */
void code_write(u32 addr)
{
    int pp = ppn[addr >> 14], o = (int)(addr & 0x3fff), p, i; BLOCK *b, **f; u8 m = (u8)(1 << (o & 7));
    for (i = 0; i < 2; i++)
    {
        p = (o >> 8) - i; if (p < 0) break;
        for (f = &heads[pp][p]; (b = *f) != 0; )
            if (o >= b->off && o < b->off + b->len) kill(b, f); else f = &b->next;
    }
    page_tag[pp][o] &= 0x7f;
    if (page_hit[pp])
    {
        if (page_hit[pp][o >> 3] & m) { if (!(page_vol[pp][o >> 3] & m)) jit_vols++; page_vol[pp][o >> 3] |= m; }
        page_hit[pp][o >> 3] |= m;
    }
}

/* ---- decoding ---- */
/* Fills in the length, T-states, flags and kind of the instruction at p (4 bytes are there). */
static int d_len, d_t, d_use, d_def, d_kind, d_pre;
static void decode(const u8 *p)
{
    int o = p[0], q;
    d_pre = 0;
    if (o == 0xcb)
    {
        o = p[1]; q = o >> 6; d_len = 2; d_kind = 0; d_use = 0; d_def = 0;
        d_t = (o & 7) == 6 ? (q == 1 ? 12 : 15) : 8;
        if (q == 0) { d_def = 31; if ((o & 0x30) == 0x10) d_use = FC; } else if (q == 1) d_def = 30;
        return;
    }
    if (o == 0xed)
    {
        o = p[1]; d_len = e_len[o]; d_t = e_t[o]; d_use = e_use[o]; d_def = e_def[o]; d_kind = e_kind[o];
        return;
    }
    if (o == 0xdd || o == 0xfd)
    {
        int y = p[1];
        if (y == 0xcb)
        {
            q = p[3] >> 6; d_pre = o; d_len = 4; d_kind = 0; d_use = 0; d_def = 0; d_t = q == 1 ? 20 : 23;
            if (q == 0) { d_def = 31; if ((p[3] & 0x30) == 0x10) d_use = FC; } else if (q == 1) d_def = 30;
            return;
        }
        if (y == 0xdd || y == 0xfd || y == 0xed) { d_len = 1; d_t = 4; d_use = d_def = d_kind = 0; d_pre = 1; return; }     /* no effect */
        d_pre = o; o = y;
        d_len = m_len[o] + 1; d_t = m_t[o] + 4; d_use = m_use[o]; d_def = m_def[o]; d_kind = m_kind[o];
        if (o == 0x76) return;
        if (o == 0x36) { d_len = 4; d_t = 19; }
        else if (o == 0x34 || o == 0x35) { d_len = 3; d_t = 23; }
        else if (((o & 0xc7) == 0x46 || (o & 0xc7) == 0x86 || (o & 0xf8) == 0x70)) { d_len = 3; d_t = 19; }
        return;
    }
    d_len = m_len[o]; d_t = m_t[o]; d_use = m_use[o]; d_def = m_def[o]; d_kind = m_kind[o];
}
static void fetch(u32 a, u8 *b)
{
    u8 *p = pg[a >> 14] + (a & 0x3fff);
    if ((a & 0x3fff) < 0x3ffc) { b[0] = p[0]; b[1] = p[1]; b[2] = p[2]; b[3] = p[3]; }
    else { b[0] = p[0]; b[1] = (u8)zpeek(a + 1); b[2] = (u8)zpeek(a + 2); b[3] = (u8)zpeek(a + 3); }
}
#define DEFLIVE (opt_exact ? 31 : FC | FZ | FS)
/* Which flags the code at a uses before it sets them. Both ways of a branch are followed, not very far.
   What is found is kept in a small table until the next flush. */
static int budget;
static int follow(u32 a, int dead, int deep)
{
    int live = 0, n; u8 b[4]; const u8 *p;
    for (n = 0; n < 12 && budget > 0; n++)
    {
        budget--; a &= 0xffff;
        if (m128 && a >= 0xc000 && slot != 3) break;
        if ((a & 0x3fff) < 0x3ffc) p = pg[a >> 14] + (a & 0x3fff); else { fetch(a, b); p = b; }
        decode(p);
        live |= d_use & ~dead; dead |= d_def;
        if ((dead & 15) == 15) return live;
        if (d_kind & K_END)
        {
            if (d_pre) break;
            if (p[0] == 0xc3 || p[0] == 0xcd) { a = p[1] | (u32)p[2] << 8; continue; }
            if (p[0] == 0x18) { a += 2 + (long)(s8)p[1]; continue; }
            break;
        }
        if (d_kind & K_COND)
        {
            u32 t = d_len == 2 ? a + 2 + (long)(s8)p[1] : p[1] | (u32)p[2] << 8; int l = d_len;
            if (d_pre || l == 1 || !deep) { live |= DEFLIVE & ~dead; if (!opt_exact) return live; }
            else live |= follow(t, dead, deep - 1);
            a += l; continue;
        }
        a += d_len;
    }
    return live | (DEFLIVE & ~dead);
}
static int peek(u32 a)
{
    int i = (int)(a & 255), l;
    if (opt_step || opt_exact) return 31;               /* that code may still change */
    a &= 0xffff;
    if (seen_pc[i] == (u16)a && seen[i] != 255) return seen[i];
    budget = 40; l = follow(a, 0, 3);
    seen_pc[i] = (u16)a; seen[i] = (u8)l; return l;
}
#define VOL(a) (page_vol[ppn[(a) >> 14 & 3]] && page_vol[ppn[(a) >> 14 & 3]][((a) & 0x3fff) >> 3] >> ((a) & 7) & 1)
static u16 target(int i) { const u8 *b = iop[i]; if (ilen[i] == 2) return (u16)(ipc[i] + 2 + (s8)b[1]); return (u16)(b[1] | b[2] << 8); }

/* ---- small pieces of code ---- */
static void mvb(int s, int d) { if (s != d) W(0x1000 | d << 9 | s); }
/* the address of (HL), (IX+d) or (IY+d) as a register number: 3, or 0 for d0 */
static int addr_hl(void)
{
    int d;
    if (!ix) return 3;
    W(0x3009 + ix);                                     /* move.w a2,d0 */
    d = (s8)opb[2]; if (opb[1] == 0xcb) d = (s8)opb[2];
    if (d > 0 && d <= 8) W(0x5040 | (d & 7) << 9);
    else if (d < 0 && d >= -8) W(0x5140 | (-d & 7) << 9);
    else if (d) { W(0x0640); W(d); }
    return 0;
}
/* byte at the address in data register rn -> data register dst */
static void rdm(int rn, int dst)
{
    if (!m128) { W(0x1035 | dst << 9); W(rn << 12); return; }
    if (rn) W(0x3000 | rn);
    W(0x0640); W(0x4000);
    W(0x6b0a); JSR(t_rdhi); W(0x1000 | dst << 9); W(0x6004);
    W(0x1035 | dst << 9); W(0);
    xv = 0;
}
/* after a call that may end the block: the next address; the T-states so far, and above them the count for R */
static void words(void) { W(ipc[cur] + ilen[cur]); W(opt_exact ? acc | racc << 10 : acc); }
/* data register v -> byte at the address in data register rn. v is not d0 */
static void wrm(int rn, int v)
{
    u16 *b, *c, *a = 0; int x = rn;
    if (m128)
    {
        if (rn) W(0x3000 | rn);
        W(0x0640); W(0x4000); a = ep; W(0x6a00); x = 0;
    }
    W(0x4a36); W(x << 12);                              /* tst.b (a6,rn.w) */
    b = ep; W(0x6700);
    if (a) patch8(a);
    if (rn) W(0x3000 | rn); else if (m128) { W(0x0440); W(0x4000); }
    mvb(v, 1); JSR(t_wtrap); words(); c = ep; W(0x6000);
    patch8(b); W(0x1b80 | v); W(x << 12);
    patch8(c); cvm = 0; xv = 0;
}
/* an address that is known: the byte's place, or 0 if it can change */
static u8 *fixed(u32 a) { int s = (int)(a >> 14); if (m128 && s != 1 && s != 2 && s != slot) return 0; return pg[s] + (a & 0x3fff); }
static void rdabs(u32 a, int dst)
{
    u8 *p = fixed(a);
    if (p) { W(0x1039 | dst << 9); L(p); } else { W(0x303c); W(a); rdm(0, dst); }
}
/* register number r of an instruction -> data register dst; hl: use IXH and IXL */
static void getb(int r, int dst, int half)
{
    if (half && (r == 4 || r == 5))
    {
        if (r == 5) { W(0x3009 + ix); mvb(0, dst); } else { W(0x3f09 + ix); W(0x101f | dst << 9); }
        return;
    }
    if (lo[r]) mvb(lo[r], dst); else { W(0x3f00 | hi[r]); W(0x101f | dst << 9); }
}
static void setb(int r, int s, int half)
{
    if (half && (r == 4 || r == 5))
    {
        if (r == 5) { if (s != 1) mvb(s, 1); W(0x3009 + ix); mvb(1, 0); W(0x3440 + (ix - 1 << 9)); }
        else { W(0x1f00 | s); W(0x3009 + ix); W(0x1f40); W(1); W(0x345f + (ix - 1 << 9)); }
        return;
    }
    if (lo[r]) mvb(s, lo[r]);
    else { int n = hi[r]; W(0x1f00 | s); W(0x1f40 | n); W(1); W(0x301f | n << 9); }
}
/* the byte at operand place k: from the program, or from memory if that is modified */
static int volop(int k) { return ivol[cur] && VOL(ipc[cur] + k); }
static void immb(int k, int dst)
{
    if (volop(k)) { W(0x1039 | dst << 9); L(cp + k); } else { W(0x103c | dst << 9); W(opb[k]); }
}
static u16 imm16(int k) { return (u16)(opb[k] | opb[k + 1] << 8); }
static int volw(int k) { return volop(k) || volop(k + 1); }
static void immw(int k, int dst)
{
    if (!volw(k)) { W(0x303c | dst << 9); W(imm16(k)); return; }
    W(0x1f39); L(cp + k + 1); W(0x301f | dst << 9); W(0x1039 | dst << 9); L(cp + k);
}

/* ---- flags ---- */
#define SR_D6() W(op_movesr | 6)
static int cond_of(int i) { int o = iop[i][0]; if (ipre[i]) return -1; if (o >= 0x20 && o < 0x40) return (o >> 3 & 7) - 4; return o >> 3 & 7; }
/* The CCR has the flags in def. Keeps those that are used later; keep: they must be in d6, for the CCR will not last. */
static void finish(int def, int keep)
{
    int need = la & 15 & def, rest = la & 15 & ~def, c;
    def &= 15; cvm = keep ? 0 : def;
    if (!need) return;
    if (!keep && cur + 1 < ni && (ikind[cur + 1] & (K_COND | K_DJ)) == K_COND && !(ila[cur + 1] & def))
    {
        c = cond_of(cur + 1); if (c >= 0 && (cbit[c] & def)) return;         /* the branch that follows is all they are for */
    }
    if (!rest) { SR_D6(); return; }
    W(op_movesr); W(0x0200); W(def); W(0x0206); W(~def & 15); W(0x8c00); cvm = 0;
}
/* X = the Z80's carry; rest: flags in d6 that are still used */
static void carry_x(int rest)
{
    if (xv) return;
    if (rest) { W(0x1006); W(0xe208); } else W(0xe20e);
}

/* ---- the way out of a block ---- */
static void refresh(void) { if (opt_exact && racc) { W(0x0639); W(racc); L(&zrcnt); } }        /* R counts the opcode bytes fetched */
static void charge(int t) { refresh(); if (t > 0 && t <= 8) W(0x5147 | (t & 7) << 9); else { W(0x0447); W(t); } }
static int chain(u32 to)
{
    int s = (int)(to >> 14);
    if (opt_step || opt_apart) return 0;
    return !m128 || s == 1 || s == 2 || s == slot;
}
/* to an address that is known; t: T-states of the block up to here */
static void leave(u32 to, int t)
{
    to &= 0xffff; charge(t);
    if (!chain(to)) { W(0x303c); W(to); JMP(m128 ? t_disp : t_disp48); return; }
    if (to <= ipc[cur])                                 /* back: here loops are interrupted */
    {
        W(0x6a00); patch[npatch] = ep; ppc[npatch++] = (u16)to; W(0);
        W(0x303c); W(to); JMP(t_exitpc);
    }
    else { W(0x6000); patch[npatch] = ep; ppc[npatch++] = (u16)to; W(0); }
}
static void leave_vol(int k, int t) { immw(k, 0); charge(t); JMP(m128 ? t_disp : t_disp48); }
/* skips what follows unless condition c holds */
static u16 *skip_unless(int c, int cv)
{
    u16 *b;
    if (cv & cbit[c]) { b = ep; W(0x6000 | (cbra[c] ^ 1) << 8); }
    else { W(0x0806); W(cbtst[c]); b = ep; W(c & 1 ? 0x6700 : 0x6600); }
    return b;
}
/* A return address. If the stack may lie in code, the write is checked, and a hit goes straight to where the call leads. */
static void push_const(u32 v, u32 to, int t, int known)
{
    if (opt_stack > 1 && known) { W(0x323c); W(v); JSR(t_pushchk); W(to); W(opt_exact ? t | racc << 10 : t); return; }
    W(0x193c); W(v >> 8 & 255); W(0x193c); W(v & 255);
}

/* ---- instructions ---- */
static const u16 alu_op[8] = { 0xd400, 0, 0x9400, 0, 0xc400, 0, 0x8400, 0xb400 };
static void alu(int k, int r, int imm)
{
    int full = (la & FH) || ((la & FV) && k >= 4 && k <= 6), xin = xv, czin = cz, half = ix && r != 6, q;
    if (imm) q = -1; else q = half && (r == 4 || r == 5) ? 0 : lo[r];
    xv = 0; cz = 0;
    if (full || k == 1 || k == 3 || k == 5)
    {
        if (q <= 0 || full)
        {
            if (imm)
            {
                if (k == 5 && !full && !volop(ilen[cur] - 1)) { W(0x0a02); W(opb[ilen[cur] - 1]); goto done; }
                immb(ilen[cur] - 1, 1);
            }
            else if (r == 6) { xv = xin; rdm(addr_hl(), 1); xin = xv && !ix; xv = 0; }
            else getb(r, 1, half);
            q = 1;
        }
        if (full) { JSR(alufull[k]); cvm = 0; return; }
        if (k == 5) { if (q == 2) W(0x4202); else W(0xb102 | q << 9); goto done; }
        if (czin) { W((k == 1 ? 0xd400 : 0x9400) | q); goto done; }
        xv = xin; carry_x(0); if (la & FZ) W(0x7000);
        W((k == 1 ? 0xd500 : 0x9500) | q);
        goto done;
    }
    if ((k == 4 || k == 6) && r == 7 && !imm) W(0x4a02);
    else if (imm)
    {
        if (volop(ilen[cur] - 1)) { W(alu_op[k] | 0x39); L(cp + ilen[cur] - 1); }
        else { W(alu_op[k] | 0x3c); W(opb[ilen[cur] - 1]); }
    }
    else if (r == 6)
    {
        int a = addr_hl();
        if (m128) { rdm(a, 1); W(alu_op[k] | 1); } else { W(alu_op[k] | 0x35); W(a << 12); }
    }
    else if (q) W(alu_op[k] | q);
    else { if (half) { getb(r, 1, 1); W(alu_op[k] | 1); } else { W(0x3f00 | hi[r]); W(alu_op[k] | 0x1f); } }
done:
    finish(15, 0);
    xv = k < 4; cz = k >= 4 && k < 7;
}
static void incdec(int r, int dec)
{
    int half = ix && r != 6, n, full = la & FH;
    xv = 0; cz = 0;
    if (r == 6)
    {
        int a = addr_hl();
        rdm(a, 1);
        if (full) JSR(dec ? t_dec : t_inc); else { W(dec ? 0x5301 : 0x5201); finish(30, 1); }
        if (ix) a = addr_hl();
        wrm(a, 1); return;
    }
    n = half && (r == 4 || r == 5) ? 0 : lo[r];
    if (n && !full) { W((dec ? 0x5300 : 0x5200) | n); finish(30, 0); return; }
    if (!n && !(half && (r == 4 || r == 5)) && !full && !(la & FV))
    {
        n = hi[r]; W((dec ? 0x0440 : 0x0640) | n); W(0x0100);
        if (la & (FZ | FS)) { W(0x3f00 | n); W(0x4a1f); finish(30, 0); }
        return;
    }
    getb(r, 1, half);
    if (full) JSR(dec ? t_dec : t_inc); else { W(dec ? 0x5301 : 0x5201); finish(30, 1); }
    setb(r, 1, half);
}
/* rotates and shifts of data register n; keep as in finish() */
static void shift(int k, int n, int def, int keep)
{
    static const u16 op[8] = { 0xe318, 0xe218, 0xe310, 0xe210, 0xe300, 0xe200, 0xe308, 0xe208 };
    int xin = xv;
    xv = 0; cz = 0;
    if (k == 2 || k == 3) { xv = xin; carry_x(la & 15 & ~def); }
    if ((la & (FH | FV)) && def == 31)
    {
        W(op[k] | n); W(op_movesr);                     /* the carry waits in d0 while the parity is found */
        if (k == 6) { W(n); W(1); }
        W(0x0200); W(1); mvb(n, 1); JSR(t_szp); W(0x8c00); cvm = 0; xv = 0;
        return;
    }
    W(op[k] | n);
    if (k == 6)                                         /* SLL: bit 0 becomes 1 */
    {
        if (la & 15) { W(op_movesr); W(0x0200); W(1); W(n); W(1); SR_D6(); W(0x8c00); }
        else { W(n); W(1); }
        cvm = 0; return;
    }
    finish(def, keep);
    xv = k > 1;
}
static void bitop(int o, int r2)                        /* everything after CB */
{
    int k = o >> 3 & 7, r = o & 7, q = o >> 6, n, a = 0, half = 0;
    if (ix) r = 6;
    if (q == 1)
    {
        int full = (la & (FH | FV)) || (opt_exact && (la & FS));
        xv = 0;
        if (r == 6) { rdm(addr_hl(), 1); n = 1; }
        else if (lo[r]) n = lo[r];
        else { n = hi[r]; if (!full) k += 8; else { getb(r, 1, 0); n = 1; } }
        if (full)
        {
            if (n != 1) mvb(n, 1);
            W(0x0201); W(1 << k); JSR(t_bit); cvm = 0; return;
        }
        W(0x0800 | n); W(k);
        finish(FZ | FS, 0); cvm &= FZ;
        return;
    }
    if (r == 6) { a = addr_hl(); rdm(a, 1); n = 1; }
    else if (lo[r]) n = lo[r];
    else if (q) { n = hi[r]; k += 8; }
    else { getb(r, 1, half); n = 1; }
    if (q) W((q == 2 ? 0x0880 : 0x08c0) | n), W(k);
    else shift(k, n, 31, r == 6 || !lo[r]);
    if (r == 6) { if (ix) a = addr_hl(); wrm(a, 1); if (ix && r2 != 6) setb(r2, 1, 0); }
    else if (!q && !lo[r]) setb(r, 1, 0);
}
/* pairs: 0 BC 1 DE 2 HL/IX/IY 3 SP. A data register with its value; d0 if it has to be fetched */
static int pair(int p)
{
    if (p == 0) return 4; if (p == 1) return 5;
    if (p == 2) { if (!ix) return 3; W(0x3009 + ix); return 0; }
    W(0x200c); W(0x90b9); L(&spbase); return 0;         /* move.l a4,d0; sub.l spbase,d0 */
}
static void setpair(int p, int s)                       /* not SP */
{
    if (p == 2 && ix) W(0x3440 | (ix - 1) << 9 | s); else { int n = p == 0 ? 4 : p == 1 ? 5 : 3; if (n != s) W(0x3000 | n << 9 | s); }
}
static void st16(int k, int n)                          /* LD (nn),pair */
{
    u32 a = imm16(k); u8 *p = volw(k) ? 0 : fixed(a), *t; u16 *b, *c, *e;
    if (p && (a & 0x3fff) != 0x3fff)
    {
        if (n == 0) { W(0x3200); n = 1; }
        t = tg[a >> 14] + (a & 0x3fff);
        W(0x4a39); L(t); b = ep; W(0x6600); W(0x4a39); L(t + 1); c = ep; W(0x6700);
        patch8(b); W(0x303c); W(a); if (n != 1) W(0x3200 | n); JSR(t_wtrap16); words(); e = ep; W(0x6000);
        patch8(c); W(0x13c0 | n); L(p); W(0x3f00 | n); W(0x13df); L(p + 1); patch8(e);
        return;
    }
    if (n != 1) W(0x3200 | n);
    immw(k, 0); JSR(t_wtrap16); words();
}
static void ld16(int k, int p)                          /* LD pair,(nn) */
{
    u32 a = imm16(k); u8 *q = volw(k) ? 0 : fixed(a); int n = p == 0 ? 4 : p == 1 ? 5 : 3;
    if ((p == 2 && ix) || p == 3) n = 1;
    if (q && (a & 0x3fff) != 0x3fff) { W(0x1f39); L(q + 1); W(0x301f | n << 9); W(0x1039 | n << 9); L(q); }
    else
    {
        immw(k, 0); W(0x3f00); W(0x5240); rdm(0, 1);    /* the high byte */
        W(0x301f); W(0x1f01); rdm(0, 1);                /* the low one */
        W(0x1f41); W(1); W(0x321f); if (n != 1) W(0x3001 | n << 9);
    }
    if (p == 3) { W(0x3001); JSR(t_setsp); words(); } else if (n == 1) setpair(p, 1);
}
static void add16(int p)
{
    int n = pair(p), full = la & FH;
    if (p == 3 || (p == 2 && ix)) { W(0x3200); n = 1; }
    if (full)
    {
        if (n != 1) W(0x3200 | n);
        if (ix) W(0x3009 + ix); else W(0x3003);
        JSR(t_addhl); setpair(2, 0); cvm = 0; xv = 0; return;
    }
    if (ix) { W(0x3009 + ix); W(0xd040 | n); W(0x3440 | (ix - 1) << 9); }   /* MOVEA leaves the flags alone */
    else W(0xd640 | n);
    finish(FC, 0); xv = 1; cz = 0;
}
static void adc16(int p, int sub)
{
    int czin = cz, n;
    if (p == 3) xv = 0;
    n = pair(p); cz = 0;
    if (la & FH) { if (n != 1) W(0x3200 | n); JSR(sub ? t_sbchl : t_adchl); cvm = 0; xv = 0; return; }
    if (p == 3) { W(0x3200); n = 1; }
    if (czin) W((sub ? 0x9640 : 0xd640) | n);
    else { carry_x(0); if (la & FZ) W(0x7000); W((sub ? 0x9740 : 0xd740) | n); }
    finish(15, 0); xv = 1;
}
static void cop(int op) { JSR(t_cop); W(op); words(); cvm = 0; xv = 0; }
static void push(int n)
{
    if (opt_stack) { if (n != 1) W(0x3200 | n); JSR(t_pushchk); words(); return; }
    W(0x3f00 | n); W(0x191f); W(0x1900 | n);
}
/* LD between registers, both halves of a pair with one move if the next instruction does the other half */
static int ld_pair(int o)
{
    int x, a, b;
    if (cur + 1 >= ni || ix || ivol[cur + 1] || ipre[cur + 1]) return 0;
    x = iop[cur + 1][0]; if ((o ^ x) != 9) return 0;
    if ((o & 7) >= 6 || (o >> 3 & 7) >= 6 || (x & 7) >= 6 || (x >> 3 & 7) >= 6) return 0;
    a = o & 1; b = o >> 3 & 1; if (a != b) return 0;
    a = (o & 7) >> 1; b = (o >> 3 & 7) >> 1;
    if (a != b) W(0x3000 | (b == 0 ? 4 : b == 1 ? 5 : 3) << 9 | (a == 0 ? 4 : a == 1 ? 5 : 3));
    acc += iT[cur + 1]; racc++; cur++; return 1;
}
static void in_flags(int r, int half)
{
    if (la & (FH | FV)) { if (la & FC) { W(0x1006); W(0x0200); W(1); } else W(0x7000); JSR(t_szp); W(0x8c00); cvm = 0; }
    else { W(0x4a01); finish(30, r != 6); }
    if (r != 6) setb(r, 1, half);
}
static void ldi(int dec)
{
    u16 *b, *c; int a = dec ? 0x5340 : 0x5240;
    xv = 0;
    if (m128 || (la & (FV | FH))) { cop(dec ? 0xa8 : 0xa0); return; }
    W(0x1235); W(0x3000); W(a | 3);
    W(0x3005); W(a | 5); W(0x5344);
    W(0x4a36); W(0); b = ep; W(0x6700);
    JSR(t_wtrap); words(); c = ep; W(0x6000);
    patch8(b); W(0x1b81); W(0); patch8(c); cvm = 0;
}
static void edop(void)
{
    int o = opb[1], y = o >> 3 & 7, p = y >> 1, r;
    if ((o >> 6) == 1) switch (o & 7)
    {
    case 0: r = y; xv = 0; W(0x3004); JSR(t_in); W(acc); W(0x1200); in_flags(r, 0); return;
    case 1: xv = 0; if (y == 6) W(0x7200); else getb(y, 1, 0); W(0x3004); JSR(t_out); W(acc); cvm = 0; return;
    case 2: adc16(p, !(y & 1)); return;
    case 3: xv = 0; cvm = 0; if (y & 1) ld16(2, p); else st16(2, pair(p)); return;
    case 4:
        if (la & FH) { W(0x1202); W(0x4202); JSR(alufull[2]); cvm = 0; xv = 0; }
        else { W(0x4402); finish(15, 0); xv = 1; }
        cz = 0; return;
    case 5: charge(acc); W(0x13f9); L(&iff2); L(&iff1); W(0x4a47); JMP(m128 ? t_ret : t_ret48); return;
    case 6: W(0x13fc); W((y & 3) < 2 ? 0 : (y & 3) - 1); L(&zim); return;
    default: if (y < 6) { if (y & 1) { refresh(); racc = 0; } cop(o); } return;
    }
    if (o == 0xa0 || o == 0xa8) { ldi(o == 0xa8); return; }
    if (o == 0xb0 || o == 0xb8)
    {
        racc -= 2; refresh(); racc = 0;                 /* it counts its own */
        JSR(o == 0xb0 ? t_ldir : t_lddr); words(); W(ipc[cur]); W(acc - iT[cur]);
        acc = 0; xv = 0; cvm = 0; return;               /* it has counted everything */
    }
    if (o >= 0xa0 && o < 0xc0 && (o & 7) < 4) { if (o >= 0xb0) { refresh(); racc = 0; } cop(o); if (o >= 0xb0) acc = 0; }
}
/* one instruction; the block goes on after it unless it ends it */
static void one(void)
{
    int o = opb[0], x, y, z, p, q, t, cv = cvm, half; u16 *b;
    cvm = 0;
    if (ipre[cur] == 1) return;
    if (o == 0xcb) { bitop(opb[1], 6); cz = 0; return; }
    if (o == 0xed) { edop(); if (opb[1] != 0x44) cz = 0; return; }
    ix = 0;
    if (ipre[cur])
    {
        ix = o == 0xdd ? 1 : 2; o = opb[1];
        if (o == 0xcb) { bitop(opb[3], opb[3] & 7); cz = 0; ix = 0; return; }
    }
    x = o >> 6; y = o >> 3 & 7; z = o & 7; p = y >> 1; q = y & 1;
    if (x == 1)
    {
        if (o == 0x76) { charge(acc); W(0x303c); W(ipc[cur]); JMP(t_halt); goto end; }
        if (y == 6)
        {
            if (lo[z]) wrm(addr_hl(), lo[z]); else { getb(z, 1, 0); wrm(addr_hl(), 1); }
        }
        else if (z == 6)
        {
            int a = addr_hl(); if (ix) xv = 0;
            if (lo[y]) rdm(a, lo[y]);
            else if (!m128) { W(0x1f35); W(a << 12); W(0x1f40 | hi[y]); W(1); W(0x301f | hi[y] << 9); }
            else { rdm(a, 1); setb(y, 1, 0); }
        }
        else if (y != z && !ld_pair(o))
        {
            half = ix != 0;
            if (half && (y == 4 || y == 5 || z == 4 || z == 5)) { getb(z, 1, 1); setb(y, 1, 1); }
            else if (lo[y]) getb(z, lo[y], 0);
            else if (lo[z]) setb(y, lo[z], 0);
            else { W(0x3f00 | hi[z]); W(0x1f40 | hi[y]); W(1); W(0x301f | hi[y] << 9); }
        }
        goto end;                                       /* cz and xv stay */
    }
    if (x == 2) { alu(y, z, 0); goto end; }
    t = xv; xv = 0;
    if (x == 0) switch (z)
    {
    case 0:
        if (y == 1) { W(0x4842); W(0x4846); JSR(t_exhn); cz = 0; }          /* H, N and the two bits without a meaning, too: games copy pictures with PUSH AF */
        else if (y == 2)
        {
            if (opb[1] == 0xfe && !ivol[cur]) { JSR(t_djself); cz = 0; break; }
            W(0x0444); W(0x0100); W(0x0c44); W(0x0100); b = ep; W(0x6500);
            leave(target(cur), acc + 5); patch8(b);
        }
        else if (y == 3) leave(target(cur), acc);
        else if (y > 3) { b = skip_unless(y - 4, cv); leave(target(cur), acc + 5); patch8(b); cvm = cv; xv = 0; }
        else xv = t;
        break;
    case 1:
        if (q) add16(p);
        else if (p == 3) { immw(ix ? 2 : 1, 0); JSR(t_setsp); words(); cz = 0; }
        else if (p == 2 && ix)
        {
            if (volw(2)) { immw(2, 0); W(0x3440 | (ix - 1) << 9); } else { W(0x347c | (ix - 1) << 9); W(imm16(2)); }
        }
        else immw(ix ? 2 : 1, p == 0 ? 4 : p == 1 ? 5 : 3);
        break;
    case 2:
        if (y < 4) { if (q) rdm(p ? 5 : 4, 2); else wrm(p ? 5 : 4, 2); break; }
        t = ix ? 2 : 1;
        if (y == 4) st16(t, pair(2));
        else if (y == 5) ld16(t, 2);
        else if (y == 6)
        {
            u32 a = imm16(t); u8 *m = volw(t) ? 0 : fixed(a);
            if (m)
            {
                u16 *c; W(0x4a39); L(tg[a >> 14] + (a & 0x3fff)); b = ep; W(0x6700);
                W(0x303c); W(a); W(0x1202); JSR(t_wtrap); words(); c = ep; W(0x6000);
                patch8(b); W(0x13c2); L(m); patch8(c);
            }
            else { immw(t, 0); wrm(0, 2); }
        }
        else if (volw(t)) { immw(t, 0); rdm(0, 2); }
        else rdabs(imm16(t), 2);
        break;
    case 3:
        if (p == 3) W(q ? 0x538c : 0x528c);             /* the stack is a real address: a long */
        else if (p == 2 && ix) W((q ? 0x5348 : 0x5248) + 1 + ix);
        else W((q ? 0x5340 : 0x5240) | (p == 0 ? 4 : p == 1 ? 5 : 3));
        break;
    case 4: case 5: incdec(y, z == 5); break;
    case 6:
        t = ix ? 2 : 1;
        if (y == 6) { int a; if (ix) t = 3; immb(t, 1); a = addr_hl(); wrm(a, 1); break; }
        if (ix && (y == 4 || y == 5)) { immb(t, 1); setb(y, 1, 1); }
        else if (lo[y]) immb(t, lo[y]);
        else if (volop(t)) { W(0x1f39); L(cp + t); W(0x1f40 | hi[y]); W(1); W(0x301f | hi[y] << 9); }
        else { W(0x0240 | hi[y]); W(0x00ff); if (opb[t]) { W(0x0040 | hi[y]); W(opb[t] << 8); } }
        break;
    default:
        if (y < 4) { xv = t; shift(y, 2, FC | FH, 0); if (la & FH) { W(0x4239); L(&zhn); cvm = 0; } }
        else if (y == 4) cop(0x127);
        else if (y == 5) { W(0x4602); xv = t; if (la & FH) { W(0x0039); W(0x12); L(&zhn); } }
        else if (y == 6) { if (la & FC) { W(0x0006); W(1); } if (la & FH) { W(0x4239); L(&zhn); } cz = 0; }
        else
        {
            if (la & FH) { W(0x7000); W(0x1006); W(0xe908); W(0x0200); W(0x10); W(0x13c0); L(&zhn); }
            if (la & FC) { W(0x0a06); W(1); } cz = 0;
        }
    }
    else switch (z)
    {
    case 0: b = skip_unless(y, cv); charge(acc + 6); JMP(m128 ? t_ret : t_ret48); patch8(b); cvm = cv; break;
    case 1:
        if (!q)
        {
            if (p == 3) { JSR(t_ppaf); cz = 0; break; }
            W(0x121c); W(0x1f1c);
            if (p == 2 && ix) { W(0x301f); W(0x1001); W(0x3440 | (ix - 1) << 9); }
            else { int n = p == 0 ? 4 : p == 1 ? 5 : 3; W(0x301f | n << 9); W(0x1001 | n << 9); }
        }
        else if (p == 0) { charge(acc); JMP(m128 ? t_ret : t_ret48); }
        else if (p == 1) { W(0x4843); W(0x4844); W(0x4845); }
        else if (p == 2) { if (ix) W(0x3009 + ix); else W(0x3003); charge(acc); JMP(m128 ? t_disp : t_disp48); }
        else { if (ix) W(0x3009 + ix); else W(0x3003); JSR(t_setsp); words(); }
        break;
    case 2: b = skip_unless(y, cv); if (volw(1)) leave_vol(1, acc); else leave(target(cur), acc); patch8(b); cvm = cv; break;
    case 3:
        if (y == 0) { if (volw(1)) leave_vol(1, acc); else leave(target(cur), acc); }
        else if (y == 2 && !m128 && !(opb[ix ? 2 : 1] & 1) && !volop(ix ? 2 : 1)) { getb(7, 1, 0); JSR(t_outfe); W(acc); }
        else if (y == 2) { getb(7, 1, 0); W(0x1f02); W(0x301f); immb(ix ? 2 : 1, 0); JSR(t_out); W(acc); }
        else if (y == 3 && !tape_in && !(opb[ix ? 2 : 1] & 1) && !volop(ix ? 2 : 1))
        {
            W(0x7000); W(0x1002); W(0x41f9); L(keytab); W(0x1430); W(0);     /* the keyboard */
        }
        else if (y == 3) { W(0x1f02); W(0x301f); immb(ix ? 2 : 1, 0); JSR(t_in); W(acc); mvb(0, 2); }
        else if (y == 4)
        {
            int n = 3;
            if (opt_stack)
            {
                W(0x1f2c); W(1); W(0x301f); W(0x1014);  /* d0 = what is on the stack, d1 = what goes there */
                if (ix) W(0x3209 + ix); else W(0x3203);
                setpair(2, 0); pair(3); JSR(t_wtrap16); words(); break;
            }
            if (ix) { W(0x3009 + ix); n = 0; }
            W(0x1f2c); W(1); W(0x321f); W(0x1214);      /* d1 = what is on the stack */
            W(0x1880 | n); W(0x3f00 | n); W(0x195f); W(1);
            setpair(2, 1);
        }
        else if (y == 5) { W(0x3003); W(0x3605); W(0x3a00); }
        else { W(0x33fc); W(y == 7 ? 0x0101 : 0); L(&iff1); }
        break;
    case 4:
        b = skip_unless(y, cv); push_const(ipc[cur] + 3, target(cur), acc + 7, !volw(1));
        if (volw(1)) leave_vol(1, acc + 7); else leave(target(cur), acc + 7);
        patch8(b); cvm = cv; break;
    case 5:
        if (q) { push_const(ipc[cur] + ilen[cur], target(cur), acc, !volw(1) && !ix); if (volw(1)) leave_vol(1, acc); else leave(target(cur), acc); }
        else if (p == 3 && opt_stack) { JSR(t_afw); JSR(t_pushchk); words(); }         /* into the screen, perhaps: it has to be drawn */
        else if (p == 3) JSR(t_phaf);
        else push(pair(p));
        break;
    case 6: alu(y, 0, 1); break;
    default: push_const(ipc[cur] + 1, y << 3, acc, 1); leave(y << 3, acc);
    }
end:
    ix = 0;
}

/* ---- a block ---- */
static BLOCK *compile(u32 pc, int fresh)
{
    BLOCK *b; u16 *e; int i, live, single = 0, nocmp = 0, off = (int)(pc & 0x3fff), pp, n; u32 p = pc; u8 *base, *t; long d; BLOCK **h;
    if (ep >= jit_end) jit_flush();
    slot = (int)(pc >> 14); pp = ppn[slot]; base = pg[slot];
    if (opt_stack < 2 && slot)                          /* code beside the stack: watch everything that is put there */
    {
        d = (long)get_sp() - (long)pc; if (d > 0 && d < 64) { opt_stack = 2; jit_flush(); }
    }
    b = (BLOCK *)ep; e = ENTRY(b);
    /* 1: what is there */
    for (ni = 0; ni < (opt_exact ? 28 : MAXI) && p - pc < MAXB; )
    {
        u8 *op = iop[ni]; int v = 0, g = 0, m = 0;
        if (p > 0xffff || (int)(p >> 14) != slot) break;
        fetch(p, op); decode(op);
        if (page_vol[pp]) for (i = 0; i < d_len; i++) if (VOL((p + i) & 0xffff))
        {
            int k = d_pre ? 1 : 0, o = op[k], h = g; v = 1; g = 0;
            /* may this byte be read when it is needed? */
            if (d_pre == 1 || o == 0xcb || i <= k) g = 1;
            else if (o == 0xed) { if (i < 2) g = 1; }
            else if (d_len - k == 1) g = 1;
            else if (d_pre && d_len == 3 && m_len[o] == 1) g = 1;               /* (IX+d) */
            else if (d_pre && o == 0x36 && i == 2) g = 1;
            else if (!d_pre && (o & 0xc7) == 0 && o) g = 1;                     /* JR, DJNZ */
            if (!g) m |= 1 << i;
            g |= h;
        }
        if (g && ni) break;
        if (op[0] == 0x3b && opt_stack < 2) { opt_stack = 2; jit_flush(); b = (BLOCK *)ep; e = ENTRY(b); }     /* DEC SP: the stack is used as a pointer */
        ipc[ni] = (u16)p; ilen[ni] = (u8)d_len; iuse[ni] = (u8)d_use; idef[ni] = (u8)d_def; ikind[ni] = (u8)d_kind; iT[ni] = (u8)d_t; ipre[ni] = (u8)d_pre; ivol[ni] = (u8)v;
        ni++; p += d_len;
        if (g) { single = 1; nocmp = m; break; }
        if (d_kind & K_END || opt_step) break;
    }
    /* 2: which flags are used, from the end */
    live = 0; i = ni - 1;
    if (opt_step) live = 31;
    else if (ikind[i] & K_END)
    {
        n = iop[i][0]; live = DEFLIVE;
        if (!ivol[i] && !ipre[i]) { if (n == 0xc3 || n == 0xcd || n == 0x18) live = peek(target(i)); else if ((n & 0xc7) == 0xc7) live = peek(n & 0x38); }
    }
    else live = peek(p);
    for (; i >= 0; i--)
    {
        if (ikind[i] & K_COND)
        {
            n = iop[i][0];
            if (ivol[i] || ipre[i] || (n & 0xc7) == 0xc0 || opt_step) live |= opt_step ? 31 : DEFLIVE;
            else live |= peek(target(i));
        }
        if (opt_exact) live = 31;
        ila[i] = (u8)live; live = (live & ~idef[i]) | iuse[i];
    }
    /* 3: code */
    ep = e; npatch = 0; acc = 0; racc = 0; cvm = 0; cz = 0; xv = 0; ix = 0;
    if (tape_trap && pc == 0x556 && base[0x556] == 0x14 && base[0x557] == 0x08) { W(0x303c); W(pc); JMP(t_trap); ni = 0; }
    b->sig[0] = b->sig[1] = b->sig[2] = b->sig[3] = 0;
    if (single)
    {
        for (i = 0; i < ilen[0]; i++)
        {
            if (nocmp >> i & 1) continue;               /* an operand, read when it is needed */
            W(0x0c39); W(iop[0][i]); L(base + off + i);
            W(0x6600); patch[npatch] = ep; ppc[npatch++] = 0; W(0);
            b->sig[i] = iop[0][i];
        }
    }
    n = npatch;                                         /* so many exits are failed comparisons */
    for (cur = 0; cur < ni; cur++)
    {
        opb = iop[cur]; cp = pg[slot] + (ipc[cur] & 0x3fff); la = ila[cur]; acc += iT[cur]; racc += iop[cur][0] == 0xcb || iop[cur][0] == 0xed || ipre[cur] > 1 ? 2 : 1;
        one();
    }
    if (ni && !(ikind[ni - 1] & K_END)) { cur = ni - 1; leave(p, acc); }
    if (ep < e + 3) W(0x4e71);
    b->off = (u16)off; b->pp = (u8)pp; b->pc = (u16)pc; b->len = (u8)(single ? 1 : ni ? p - pc : 1);
    if (fresh) hash_set(pc, (u8 *)e);
    /* 4: the exits: straight to blocks that are there, else to a piece that asks for them */
    for (i = 0; i < npatch; i++)
    {
        u16 *at = patch[i]; u8 *to = 0;
        if (i >= n)
        {
            u8 *q = hash_at(ppc[i]);
            if (*(u16 *)q == ppc[i] && *(long *)(q + 4) != (long)t_miss) to = *(u8 **)(q + 4);
            d = to - (u8 *)at; if (to && d >= -32768 && d < 32768) { *at = (u16)d; continue; }
        }
        *at = (u16)((u8 *)ep - (u8 *)at);
        if (to) { JMP(to); continue; }
        JSR(i < n ? t_vmiss : t_link); d = (u8 *)(ep + 2) - (u8 *)at; W(i < n ? pc : ppc[i]); W(d);
    }
    h = &heads[pp][off >> 8]; b->next = *h; *h = b;
    if (single) b->pp |= 0x80;                          /* it compares: no tags */
    else
    {
        t = page_tag[pp] + off; n = b->len; if (off + n > 0x4000) n = 0x4000 - off;
        for (i = 0; i < n; i++) if (!page_vol[pp] || !(page_vol[pp][(off + i) >> 3] >> ((off + i) & 7) & 1)) t[i] |= TG_CODE;
        if (slot != 3 && off + (int)b->len > 0x4000) for (i = 0x4000 - off; i < (int)b->len; i++) tg[slot + 1][off + i - 0x4000] |= TG_CODE;
    }
    jit_blocks++; flush_cache();
    return b;
}
u8 *jit_lookup(u32 pc)
{
    BLOCK *b; int pp; u16 off;
    pc &= 0xffff; pp = ppn[pc >> 14]; off = (u16)(pc & 0x3fff);
    if (!opt_step)
    {
        BLOCK *last = 0;                                /* the oldest of them: later versions hang on to it */
        for (b = heads[pp][off >> 8]; b; b = b->next) if (b->off == off && b->pc == (u16)pc) last = b;
        if (last) { hash_set(pc, (u8 *)ENTRY(last)); return (u8 *)ENTRY(last); }
    }
    return (u8 *)ENTRY(compile(pc, 1));
}
/* An exit asks for its block. stub: just after the JSR: the address, and how far back the branch is. */
u8 *jit_link(u16 *stub)
{
    u16 g = gen; u8 *to = jit_lookup(stub[0]), *at = (u8 *)(stub + 2) - stub[1]; long d;
    if (g == gen)
    {
        d = to - at;
        if (d >= -32768 && d < 32768) *(u16 *)at = (u16)d; else { stub[-3] = 0x4ef9; *(u8 **)(stub - 2) = to; }
        flush_cache();
    }
    return to;
}
/* A block that is gone was entered: from now on it leads to the new one. entry: 6 bytes after its start. */
u8 *jit_relink(u16 *entry)
{
    u16 g = gen; u8 *to = jit_lookup(entry[-4]);
    if (g == gen) { entry[-3] = 0x4ef9; *(u8 **)(entry - 2) = to; flush_cache(); }
    return to;
}
/* The bytes compared are different: another version of the block, after this one. */
u8 *jit_vmiss(u16 *stub)
{
    u16 g = gen; u8 *to; BLOCK *b;
    b = compile(stub[0], 0); to = (u8 *)ENTRY(b);
    if (g == gen) { u16 *s = stub - 3; s[0] = 0x4ef9; *(u8 **)(s + 1) = to; flush_cache(); }
    else hash_set(stub[0], to);
    return to;
}
