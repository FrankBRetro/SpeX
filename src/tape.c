/* SPECS: tapes. Standard blocks go straight into memory when the ROM's loader is called; everything else is
   played as pulses, which starts by itself when a program listens to the tape.
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#include "specs.h"
#include <tos.h>

u8 tape_in, tape_playing, tape_bit; long tape_edge;
static u8 *tp; static long tn, at, loop_at; static int tzx, loops, busy, quiet;
/* the block that is played */
static long ptail, pilot_n, ppilot, psync1, psync2, pzero, pone, ppause, dlen, dpos, seq_n, seq_at;
static int phase, bitno, lastbits, half;
enum { NONE, PILOT, SYNC1, SYNC2, DATA, PAUSE, SEQ };

static long w2(long p) { return p + 1 < tn ? tp[p] | (long)tp[p + 1] << 8 : 0; }
static long w3(long p) { return w2(p) | (p + 2 < tn ? (long)tp[p + 2] << 16 : 0); }
static long w4(long p) { return w3(p) | (p + 3 < tn ? (long)tp[p + 3] << 24 : 0); }

/* the length of the TZX block at p with its number */
static long blen(long p)
{
    switch (tp[p])
    {
    case 0x10: return 5 + w2(p + 3);
    case 0x11: return 19 + w3(p + 16);
    case 0x12: return 5;
    case 0x13: return 2 + 2L * tp[p + 1];
    case 0x14: return 11 + w3(p + 8);
    case 0x15: return 9 + w3(p + 6);
    case 0x20: case 0x23: case 0x24: return 3;
    case 0x21: case 0x30: return 2 + tp[p + 1];
    case 0x22: case 0x25: case 0x27: return 1;
    case 0x26: return 3 + 2 * w2(p + 1);
    case 0x28: case 0x32: return 3 + w2(p + 1);
    case 0x31: return 3 + tp[p + 2];
    case 0x33: return 2 + 3L * tp[p + 1];
    case 0x35: return 21 + w4(p + 17);
    case 0x5a: return 10;
    default: return 5 + w4(p + 1);                      /* all later ones begin with their length */
    }
}
/* goes to the next block that makes a sound. 0: none, or the tape stops here */
static int seek(void)
{
    if (!tzx) return at + 2 < tn;
    while (at < tn)
    {
        int id = tp[at];
        if (id >= 0x10 && id <= 0x14) return 1;
        if (id == 0x20) { if (w2(at + 1) == 0) { at += 3; return 0; } return 1; }
        if (id == 0x2a) { at += 5; if (!model128) return 0; continue; }
        if (id == 0x23) { long j = w2(at + 1); int n = (int)(j > 32767 ? j - 65536L : j); long p = 10; int k = 0, i = 0; while (p < at) { p += blen(p); k++; } p = 10; if (!n) return 0; while (i < k + n && p < tn) { p += blen(p); i++; } at = p; continue; }
        if (id == 0x24) { loops = (int)w2(at + 1); at += 3; loop_at = at; continue; }
        if (id == 0x25) { if (--loops > 0) at = loop_at; else at++; continue; }
        at += blen(at);
    }
    return 0;
}
static void start_block(void)
{
    int id; long p = at;
    phase = NONE; half = 0; bitno = 0; lastbits = 8; dpos = 0; dlen = 0; ppause = 0; ptail = 0;
    if (!seek()) return;
    p = at; id = tzx ? tp[p] : 0;
    ppilot = 2168; psync1 = 667; psync2 = 735; pzero = 855; pone = 1710;
    if (id == 0 || id == 0x10)
    {
        if (id) { ppause = w2(p + 1); dlen = w2(p + 3); dpos = p + 5; } else { ppause = 1000; dlen = w2(p); dpos = p + 2; }
        pilot_n = dpos < tn && tp[dpos] < 128 ? 8063 : 3223; phase = PILOT; at = dpos + dlen;
    }
    else if (id == 0x11)
    {
        ppilot = w2(p + 1); psync1 = w2(p + 3); psync2 = w2(p + 5); pzero = w2(p + 7); pone = w2(p + 9); pilot_n = w2(p + 11);
        lastbits = tp[p + 13]; ppause = w2(p + 14); dlen = w3(p + 16); dpos = p + 19; phase = pilot_n ? PILOT : SYNC1; at = dpos + dlen;
    }
    else if (id == 0x12) { ppilot = w2(p + 1); pilot_n = w2(p + 3); phase = PILOT; psync1 = 0; at = p + 5; }
    else if (id == 0x13) { seq_n = tp[p + 1]; seq_at = p + 2; phase = SEQ; at = p + 2 + 2 * seq_n; }
    else if (id == 0x14) { pzero = w2(p + 1); pone = w2(p + 3); lastbits = tp[p + 5]; ppause = w2(p + 6); dlen = w3(p + 8); dpos = p + 11; phase = DATA; at = dpos + dlen; }
    else { ppause = w2(p + 1); phase = PAUSE; at = p + 3; }
    if (dpos + dlen > tn) dlen = tn - dpos;
    if (dlen < 0) dlen = 0;
}
/* the time until the next edge, or -1 at the end; the level changes before it unless hold is set */
static int hold;
static long pulse(void)
{
    int guard = 0;
    hold = 0;
    while (guard++ < 200) switch (phase)
    {
    case PILOT:
        if (pilot_n > 0) { pilot_n--; return ppilot; }
        phase = psync1 ? SYNC1 : NONE; if (!psync1) start_block();
        break;
    case SYNC1: phase = SYNC2; return psync1;
    case SYNC2: phase = DATA; return psync2;
    case DATA:
        if (dlen <= 0) { phase = PAUSE; break; }
        {
            long d = tp[dpos] << bitno & 0x80 ? pone : pzero;
            if (half) { half = 0; if (++bitno == (dlen == 1 ? lastbits : 8)) { bitno = 0; dpos++; dlen--; } } else half = 1;
            return d;
        }
    case SEQ:
        if (seq_n > 0) { long d = w2(seq_at); seq_at += 2; seq_n--; return d; }
        start_block(); break;
    case PAUSE:
        if (ppause > 0)                                 /* the last pulse needs its end: an edge, a millisecond, then silence */
        {
            ptail = ppause > 5000 ? 17500000L : (ppause - 1) * 3500; ppause = 0; return 3500;
        }
        if (ptail) { long d = ptail; ptail = 0; hold = 1; return d; }
        start_block(); break;
    default: return -1;
    }
    return -1;
}
int tape_ear(long t)
{
    while (tape_playing && t >= tape_edge)
    {
        long d = pulse();
        if (d < 0) { tape_playing = 0; tape_bit = 0; break; }
        if (hold) tape_bit = 0; else tape_bit ^= 0x40;
        tape_edge += d;
    }
    return tape_bit;
}
/* Is the next block one for the ROM's loader? */
static int standard(void) { if (!seek()) return 0; return !tzx || tp[at] == 0x10 || (tp[at] == 0x11 && w2(at + 7) > 700 && w2(at + 7) < 1000 && w2(at + 1) > 1900); }
void tape_check(void) { u8 t = (u8)(tape_in && !tape_playing && standard()); if (t != tape_trap) { tape_trap = t; jit_flush(); } }
static void play(void) { if (tape_in && !tape_playing && at < tn) { start_block(); tape_edge = 0; tape_bit = 0; if (phase != NONE) tape_playing = 1; tape_check(); } }

/* A tape whose loading is not over may have a protection that counts on every flag and on R. */
static int since = 32000;
int tape_pending(void) { return tape_in && since < 500; }
void tape_play(void) { play(); }
/* once a frame: starts when a program listens, stops when none does */
void tape_frame(long t)
{
    if (tape_playing) since = 0; else if (since < 32000) since++;
    if (tape_playing)
    {
        tape_ear(t); tape_edge -= t;
        if (fe_reads < 300) { if (++quiet > 200) { tape_playing = 0; tape_bit = 0; } } else quiet = 0;
        if (!tape_playing) { quiet = 0; tape_check(); }
    }
    else if (tape_in && fe_reads > 400) { if (++busy >= 3) { busy = 0; quiet = 0; play(); } }
    else busy = 0;
    fe_reads = 0;
}
/* the ROM's LD-BYTES: A the kind of block, carry to load rather than compare, IX where to, DE how much */
void tape_fast(void)
{
    long p, n, i, want = rDE; int ok;
    if (!standard()) { play(); tape_trap = 0; jit_flush(); return; }
    if (!tzx) { n = w2(at); p = at + 2; } else if (tp[at] == 0x10) { n = w2(at + 3); p = at + 5; } else { n = w3(at + 16); p = at + 19; }
    at = p + n; if (p + n > tn) n = tn - p;
    ok = n > 0 && tp[p] == rA;
    if (ok)
    {
        if (rF & 1) for (i = 0; i < want && i + 1 < n; i++) zpoke((rIX + i) & 0xffff, tp[p + 1 + i]);
        if (want > n - 2) ok = 0;
        zr[6] = (rIX + want) & 0xffff; zr[3] = zr[3] & 0xffff0000L;
    }
    since = 0; codehit = 0; rF = (u8)(ok ? 1 : 0); zpc = 0x53f;
    tape_check();
}
void tape_rewind(void) { at = tzx ? 10 : 0; tape_playing = 0; tape_bit = 0; loops = 0; busy = quiet = 0; tape_check(); }
void tape_close(void) { if (tp) { Mfree(tp); jit_flush(); } tp = 0; tape_in = 0; tape_playing = 0; tape_bit = 0; tape_check(); }
int tape_open(u8 *p, long n, int is_tzx)
{
    tape_close(); tp = p; tn = n; tzx = is_tzx; tape_in = 1; jit_flush(); tape_rewind();
    return 0;
}
