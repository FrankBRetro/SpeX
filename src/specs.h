/* SPECS - a ZX Spectrum 48K/128K emulator for the Atari ST
   Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE */
#ifndef SPECS_H
#define SPECS_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef signed char s8;

#define T_SLICE_MAX 24000       /* d7 is a signed word, so a frame is run in slices */

/* ---- z80rt.s: the Z80's state between runs; the same nine registers as in compiled code ---- */
extern long zr[9];              /* d2-d7, a2-a4 */
#define ZLO(i)  (((u8 *)&zr[i])[3])
#define ZHI(i)  (((u8 *)&zr[i])[2])
#define ZW(i)   (((u16 *)&zr[i])[1])
#define rA      ZLO(0)
#define rHL     ZW(1)
#define rH      ZHI(1)
#define rL      ZLO(1)
#define rBC     ZW(2)
#define rB      ZHI(2)
#define rC      ZLO(2)
#define rDE     ZW(3)
#define rD      ZHI(3)
#define rE      ZLO(3)
#define rF      ZLO(4)          /* the 68000's flags: C 1, V 2, Z 4, S (N) 8 */
#define rT      (*(short *)((u8 *)&zr[5] + 2))      /* T-states left in this slice */
#define rIX     ZW(6)
#define rIY     ZW(7)
/* the other set is in the high halves */
#define rA_     (((u8 *)&zr[0])[1])
#define rF_     (((u8 *)&zr[4])[1])
#define rHL_    (((u16 *)&zr[1])[0])
#define rBC_    (((u16 *)&zr[2])[0])
#define rDE_    (((u16 *)&zr[3])[0])
extern u16 zpc;
extern u8 zhn, zhn_;            /* H 0x10 and N 0x02 (and bits 5 and 3 after POP AF) */
extern u8 iff1, iff2, zi, zim, zr7, zrofs, zrcnt;       /* R: from the time (zrofs), or counted (zrcnt) with exact flags */
void set_exact(int on);
extern u8 *spbase;              /* a4 = spbase + SP */
extern u8 *pg[4];               /* where each 16K of the Z80's memory is */
extern u8 *tg[4];               /* and its tags */
extern u8 *mbase, *tbase;       /* a5, a6 */
extern u16 zexit;               /* why run_z80 came back */
#define X_TIME  0
#define X_HALT  1
#define X_TRAP  2
extern long slice_end;          /* T-states since the frame's start, at which d7 is 0 */
extern u8 m128;
extern u8 *bankptr, *romptr;    /* 128K: at 0xC000 and at 0 */
extern u8 codehit;
void run_z80(void);
void t_wtrap(void); void t_wtrap16(void); void t_rdhi(void); void t_link(void); void t_relink(void); void t_vmiss(void);
void t_disp(void); void t_disp48(void); void t_ret48(void); void t_outfe(void); void t_exitpc(void); void t_halt(void); void t_trap(void); void t_ret(void); void t_miss(void);
void t_setsp(void); void t_pushchk(void); void t_phaf(void); void t_afw(void); void t_ppaf(void); void t_exhn(void); void t_djself(void);
void t_in(void); void t_out(void); void t_cop(void); void t_ldir(void); void t_lddr(void); void t_addhl(void); void t_adchl(void); void t_sbchl(void);
void t_szp(void); void t_bit(void); void t_inc(void); void t_dec(void);
extern void (*alufull[8])(void);
extern u16 op_movesr;           /* move sr,d0, or move ccr,d0 on a 68010 and up */
void flush_cache(void);

/* ---- tags: one byte for each byte of memory ---- */
#define TG_SCR  1               /* shown on the screen, and drawn since it was last written */
#define TG_ROM  2
#define TG_CODE 128             /* part of a compiled block */

/* ---- jit.c ---- */
#define NPAGE 10                /* banks 0-7, then ROM 0 and ROM 1 */
extern u16 ppn[4];              /* which of them is where */
extern u8 *page_mem[NPAGE], *page_tag[NPAGE], *page_hit[NPAGE], *page_vol[NPAGE];
extern u8 opt_exact, opt_stack, opt_step, opt_apart, tape_trap;
extern u8 *jit_buf; extern long jit_size;
extern u32 jit_blocks, jit_flushes, jit_kills, jit_vols;
extern u8 hash1[], hash2[];
extern u8 hash2_used;
void jit_flush(void);
void jit_forget(void);          /* flush, and forget what was modified */
void jit_hash2(void);
u8 *jit_lookup(u32 pc);
u8 *jit_link(u16 *stub);
u8 *jit_relink(u16 *entry);
u8 *jit_vmiss(u16 *stub);
void code_write(u32 addr);

/* ---- machine.c ---- */
#define T_FRAME48  69888L
#define T_FRAME128 70908L
extern u8 keys[8];              /* the Spectrum's half rows: bit 0 outermost, 1 = pressed */
extern u8 keytab[256];         /* what port FE gives, by the high half of its address */
extern u8 joy;                  /* Kempston */
extern u8 border, last_7ffd, model128, have_48, have_128;
extern u16 *scrq, *scrq_end;    /* cells to draw: numbers 0-767 */
extern u16 beepn; extern u16 beept[]; extern u8 beepv;
extern u8 ay[16], ay_sel, ay_dirty;
extern u8 *scr_mem, *scr_tag;   /* what is shown: bank 5 or 7 */
extern long frame_t, frames;    /* T-states in a frame */
extern long frame_cut;          /* steady 50 Hz: how many of them to run, 0 for all */
extern long frame_len;          /* what the last frame had */
int mach_init(void);            /* 0: not enough memory */
int mach_model(int is128);      /* 0: no ROM or memory for it */
void mach_reset(void);
void mach_frame(void);          /* a fiftieth of a second */
void mach_page(int v);          /* OUT 7FFD */
void mach_pages(void);
void scr_all(void);             /* everything has to be drawn */
int zpeek(u32 a); void zpoke(u32 a, int v);
void set_sp(u32 sp); u32 get_sp(void);
int z80f(int ccr, int hn); void setf(int f);
int c_in(u32 port, long t); void c_out(u32 port, int v, long t);
int rom_load(const char *dir);  /* bit 0: 48K, bit 1: 128K */
void auto_load(void);

/* ---- files.c and tape.c ---- */
int file_open(const char *path);        /* 0, or a message number */
int file_save(const char *path);        /* .SNA, .Z80 or .SCR */
const char *file_error(int n);
int tape_open(u8 *p, long n, int tzx);  /* takes the buffer over */
void tape_close(void); void tape_rewind(void); void tape_fast(void); int tape_ear(long t); void tape_frame(long t); void tape_check(void); int tape_pending(void);
extern u8 tape_in, tape_playing, tape_bit;     /* there is one; it runs; the ear, 0 or 0x40 */
extern long tape_edge;          /* when that changes, from the start of the frame */
extern u16 fe_reads;
u8 *mload(const char *path, long *n);

/* ---- video.c, video.s ---- */
extern u8 *vbuf;                /* 320 x 200 in 4 planes, as in ST low */
extern u16 vborder;
extern long vtab[256][2];       /* for each attribute: paper, ink ^ paper, 4 planes in a long */
extern long vexp[256];          /* a byte four times */
extern u16 vofs[768];
void video_init(void);
void video_pens(const u8 *pen); /* the pixel value of each of 16 colours, and of the border */
int video_draw(void);           /* draws what has changed; the area is in vx0... in cells */
extern short vx0, vy0, vx1, vy1;
int video_area(void);
extern int vplanes; extern long vline;
void video_flash(void);
void draw_cells(u16 *from, u16 *to);
#endif
