#!/usr/bin/env python3
"""Writes src/ztab.h: length, T-states, flags used and set, and kind of every Z80 instruction.
SPECS - GPL-2.0-or-later, (c) 2026 Francis C Bullen"""
import sys
C, V, Z, S, HN = 1, 2, 4, 8, 16; ALL = 31
CC = [Z, Z, C, C, V, V, S, S]
END, COND, DJ = 1, 2, 4
def main(o):
    x, y, z = o >> 6, o >> 3 & 7, o & 7; q = y & 1
    n, t, u, d, k = 1, 4, 0, 0, 0
    if x == 0:
        if z == 0:
            if y == 1: u = ALL
            elif y == 2: n, t, k = 2, 8, COND | DJ
            elif y == 3: n, t, k = 2, 12, END
            elif y > 3: n, t, k, u = 2, 7, COND, CC[y - 4]
        elif z == 1:
            if q: t, d = 11, C | HN
            else: n, t = 3, 10
        elif z == 2: n, t = (1, 7) if y < 4 else (3, 13 if y > 5 else 16)
        elif z == 3: t = 6
        elif z in (4, 5): d = ALL & ~C; t = 11 if y == 6 else 4
        elif z == 6: n = 2; t = 10 if y == 6 else 7
        else:
            if y < 4: d = C | HN; u = C if y > 1 else 0
            elif y == 4: d, u = ALL, C | HN
            elif y == 5: d = HN
            else: d = C | HN; u = C if y == 7 else 0
    elif x == 1:
        t = 7 if (z == 6 or y == 6) else 4
        if o == 0x76: k, t = END, 4
    elif x == 2:
        t = 7 if z == 6 else 4; d = ALL; u = C if y in (1, 3) else 0
    else:
        if z == 0: t, k, u = 5, COND, CC[y]
        elif z == 1:
            if not q: t = 10; d = ALL if o == 0xF1 else 0
            elif y == 1: t, k = 10, END
            elif y == 5: k = END
            elif y == 7: t = 6
        elif z == 2: n, t, k, u = 3, 10, COND, CC[y]
        elif z == 3:
            if y == 0: n, t, k = 3, 10, END
            elif y in (2, 3): n, t = 2, 11
            elif y == 4: t = 19
        elif z == 4: n, t, k, u = 3, 10, COND, CC[y]
        elif z == 5:
            if not q: t = 11; u = ALL if o == 0xF5 else 0
            elif y == 1: n, t, k = 3, 17, END
        elif z == 6: n, t, d = 2, 7, ALL; u = C if y in (1, 3) else 0
        else: t, k = 11, END
    return n, t, u, d, k
def ed(o):
    x, y, z = o >> 6, o >> 3 & 7, o & 7
    n, t, u, d, k = 2, 8, 0, 0, 0
    if x == 1:
        if z == 0: t, d = 12, ALL & ~C
        elif z == 1: t = 12
        elif z == 2: t, u, d = 15, C, ALL
        elif z == 3: n, t = 4, 20
        elif z == 4: d = ALL
        elif z == 5: t, k = 14, END
        elif z == 7 and y < 6: t = 18 if y > 3 else 9; u = 15 if y > 1 else 0
    elif x == 2 and z < 4 and y > 3:
        t = 16
        if o in (0xA0, 0xA8): d = V | HN
        elif o in (0xB0, 0xB8): d = V | HN
        else: u = 15
    return n, t, u, d, k
def out(f, name, col, rows): f.write('const unsigned char %s[256] = {\n' % name + ''.join('  ' + ','.join(str(r[col]) for r in rows[i:i+16]) + ',\n' for i in range(0, 256, 16)) + '};\n')
f = open(sys.argv[1], 'w')
f.write('/* made by tools/mktab.py: do not edit. Flag bits: C 1, V 2, Z 4, S 8 (as in the 68000), H and N 16 */\n')
m = [main(i) for i in range(256)]; e = [ed(i) for i in range(256)]
for c, s in enumerate(('len', 't', 'use', 'def', 'kind')): out(f, 'm_' + s, c, m); out(f, 'e_' + s, c, e)
