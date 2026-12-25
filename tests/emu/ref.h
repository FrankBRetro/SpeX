/* A plain Z80 interpreter to compare with. Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later */
#include <stdint.h>
typedef struct { uint8_t a, f, b, c, d, e, h, l, a_, f_, b_, c_, d_, e_, h_, l_, i, iff1, iff2, im; uint16_t ix, iy, sp, pc; long t; int halted; } Z80;
extern Z80 z; extern uint8_t *zmem[4]; extern uint8_t zrom[4];      /* 16K pages; written to unless rom */
void zstep(void); void zint(void);
int zin(int port); void zout(int port, int v); int zr(void); void zsetr(int v); extern int zm1;
