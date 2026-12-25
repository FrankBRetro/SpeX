/* SPECS without a screen, for the tests: TESTER.TOS file frames [flags]   flags: e exact, s one instruction a block
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later */
#include "../src/specs.h"
#include <tos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void t_begin(void) { }
void t_frame(void) { }          /* the host looks in here */
void t_drawn(void) { }
extern u8 opt_true;
int main(int argc, char **argv)
{
    int i, n = argc > 2 ? atoi(argv[2]) : 100, e, k = argc > 4 ? atoi(argv[4]) : 0; u8 pen[17];
    const char *f = argc > 3 ? argv[3] : "";
    jit_size = 200000; jit_buf = Malloc(jit_size); vbuf = Malloc(32000);
    if (!jit_buf || !vbuf || !mach_init()) { puts("memory"); return 1; }
    video_init(); for (i = 0; i < 17; i++) pen[i] = i == 16 ? 0 : (i & 7) ? i : 8; video_pens(pen);
    opt_step = strchr(f, 's') != 0; opt_true = opt_exact = opt_step || strchr(f, 'e') != 0;
    opt_apart = strchr(f, 'a') != 0;
    i = rom_load(""); if (!i) { puts("no ROM"); return 1; }
    mach_model(strchr(f, '1') != 0);
    if (strcmp(argv[1], "-")) { e = file_open(argv[1]); if (e) { puts(file_error(e)); return 1; } }
    if (strchr(f, 'h')) frame_cut = frame_t * 2 / 5;     /* steady 50 Hz, on a slow machine */
    t_begin();
    for (i = 0; i < n; i++)
    {
        if (k && i > n / 3) { keys[k / 10] = (i / 10 & 1) << k % 10; }
        mach_frame(); t_frame(); video_draw(); t_drawn();
    }
    printf("%ld blocks, %ld flushes, %ld thrown away, %ld volatile\n", jit_blocks, jit_flushes, jit_kills, jit_vols);
    return 0;
}
