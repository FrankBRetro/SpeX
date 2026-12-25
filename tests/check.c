/* SPECTEST: tests the processor it runs on. Runs the programs of SPECTEST.LST without a screen, with keys pressed always in the same way,
   and compares checksums of the memory and the picture with those of SPECTEST.REF. For emulators, above all for those with a JIT.
   SPECTEST make: writes the reference, to SPECTEST.LOG.   A line of the list: name, number of frames, 1 for a 128K
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#include "../src/specs.h"
#include <tos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern u16 cpu_type;
static u32 crc; static int lognr = -1, making, wrong, right; static char refs[12000];
static void add(const void *p, long bytes)              /* a checksum: each long, turned by 5 bits each time */
{
    const u32 *l = p; u32 c = crc;
    for (bytes >>= 2; bytes > 0; bytes--) c = (c << 5 | c >> 27) ^ *l++;
    crc = c;
}
static void say(const char *s) { Cconws(s); if (lognr >= 0) Fwrite(lognr, (long)strlen(s), s); }
static long clock200(void) { return *(volatile long *)0x4baL; }
static long cookie(void)
{
    long *p = *(long **)0x5a0L;
    if (p) for (; p[0]; p += 2) if (p[0] == 0x5f435055L) cpu_type = (u16)p[1];
    return 0;
}
/* compares with the line "cpu name step sum" of the reference. 0: it is wrong */
static int compare(const char *name, long step)
{
    static char key[60], b[80]; char *p; u32 v;
    sprintf(key, "%d %s %ld ", cpu_type >= 20 ? 30 : 0, name, step);
    if (making) { sprintf(b, "%s%08lx\r\n", key, crc); say(b); return 1; }
    p = strstr(refs, key); if (!p) return 1;
    v = strtoul(p + strlen(key), 0, 16); if (v == crc) { right++; return 1; }
    sprintf(b, "  WRONG at step %ld: %08lx, not %08lx\r\n", step, crc, v); say(b); wrong++; return 0;
}
static void start(const char *ref, const char *log, int argc, char **argv)
{
    int h; long n; making = argc > 1 && !strcmp(argv[1], "make");
    Supexec(cookie); lognr = (int)Fcreate(log, 0);
    h = (int)Fopen(ref, 0); if (h >= 0) { n = Fread(h, 11999L, refs); Fclose(h); refs[n > 0 ? n : 0] = 0; }
    else if (!making) say("There is no file with the right results.\r\n");
}
static int finish(void)
{
    static char b[100]; sprintf(b, "\r\n%d checks right, %d wrong.%s\r\n", right, wrong, wrong ? " Something is wrong with the processor, or with my program." : ""); say(b);
    if (lognr >= 0) Fclose(lognr);
    if (!making) { say("Press a key."); Crawcin(); }
    return wrong != 0;
}

static char list[4000];
static void one(char *name, int frames_, int kind)
{
    int i, e, part = frames_ / 4, ok = 1; long r = 1, t; static char b[120];
    if (!making) { sprintf(b, "%-14s", name); say(b); }
    for (i = 0; i < 8; i++) keys[i] = 0; joy = 0; mach_model(kind); mach_reset();
    e = file_open(name); if (e) { say(file_error(e)); say("\r\n"); return; }
    t = Supexec(clock200);
    for (i = 1; i <= frames_ && ok; i++)
    {
        if (i % 7 == 0 && i > part)
        {
            r = r * 1103515245L + 12345; for (e = 0; e < 8; e++) keys[e] = 0;
            keys[r >> 16 & 7] = (u8)(1 << (r >> 20 & 3)); joy = (u8)(r >> 24 & 31);
        }
        mach_frame(); video_draw();
        if (i % part == 0) { crc = 0; for (e = 0; e < 4; e++) add(pg[e], 16384L); add(vbuf, 32000L); ok = compare(name, i); }
    }
    t = Supexec(clock200) - t; if (t < 1) t = 1;
    if (!making && ok) { t = frames_ * 40L / t; sprintf(b, " ok, %ld.%ld times the real speed\r\n", t / 10, t % 10); say(b); }
}
int main(int argc, char **argv)
{
    int h; long n; char *s, *q; static char nm[60]; u8 pen[17]; int i;
    start("SPECTEST.REF", "SPECTEST.LOG", argc, argv); if (cpu_type) op_movesr = 0x42c0;
    jit_size = 200000L; jit_buf = Malloc(jit_size); vbuf = Malloc(32000L);
    if (!jit_buf || !vbuf || !mach_init()) { say("There is not enough memory.\r\n"); return finish(); }
    memset(vbuf, 0, 32000L);
    video_init(); for (i = 0; i < 17; i++) pen[i] = (u8)(i == 16 ? 0 : (i & 7) ? i : 8); video_pens(pen);
    if (!rom_load("")) { say("The ROM is not here.\r\n"); return finish(); }
    h = (int)Fopen("SPECTEST.LST", 0); if (h < 0) { say("SPECTEST.LST is not here.\r\n"); return finish(); }
    n = Fread(h, 3999L, list); Fclose(h); list[n > 0 ? n : 0] = 0;
    for (s = list; *s; s = q)
    {
        int fr = 0, k = 0; q = strchr(s, '\n'); if (q) *q++ = 0; else q = s + strlen(s);
        { char *v = strchr(s, ' '); if (!v || v - s > 50) continue; *v++ = 0; strcpy(nm, s); fr = atoi(v); v = strchr(v, ' '); if (v) k = atoi(v); }
        if (fr >= 4) one(nm, fr, k);
    }
    return finish();
}
