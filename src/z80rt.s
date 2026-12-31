; SPECS: what compiled Z80 code calls, and the way in and out.
; Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE
; Registers: see jit.c. d0 d1 a0 a1 are free everywhere.
	section	text
	xdef	_run_z80,_t_wtrap,_t_wtrap16,_t_rdhi,_t_link,_t_relink,_t_vmiss,_t_disp,_t_exitpc,_t_halt,_t_trap
	xdef	_t_ret,_t_miss,_t_setsp,_t_pushchk,_t_phaf,_t_afw,_t_ppaf,_t_exhn,_t_djself,_t_in,_t_out,_t_cop,_t_ldir,_t_lddr
	xdef	_t_addhl,_t_adchl,_t_sbchl,_t_szp,_t_bit,_t_inc,_t_dec,_flush_cache

save	macro
	movem.l	d2-d7/a2-a4,_zr
	endm
load	macro
	movem.l	_zr,d2-d7/a2-a4
	move.l	_mbase,a5
	move.l	_tbase,a6
	endm

_run_z80:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	sp,oldsp
	load
	move.w	_zpc,d0
	clr.w	_zexit
; ---- to the code for the address in d0, unless the time is up
_t_disp:
	tst.w	d7
	bmi	_t_exitpc
disp:	move.w	d0,d1
	tst.b	_m128
	bne.s	.far
.near:	lsl.w	#3,d0
	lea	_hash1+32768,a0
	lea	0(a0,d0.w),a0
	cmp.w	(a0)+,d1
	bne.s	miss
	addq.l	#2,a0
	move.l	(a0),a0
	jmp	(a0)
.far:	add.w	#$4000,d0
	bpl.s	.bank
	move.w	d1,d0
	bra.s	.near
.bank:	and.w	#$3ff,d0		; the ROM and 0xC000 have a table of their own, emptied when they change
	lsl.w	#3,d0
	lea	_hash2,a0
	lea	0(a0,d0.w),a0
	cmp.w	(a0)+,d1
	bne.s	miss
	addq.l	#2,a0
	move.l	(a0),a0
	jmp	(a0)
_t_miss:				; d1: the address
miss:	save
	moveq	#0,d0
	move.w	d1,d0
	move.w	d0,_zpc
	move.l	d0,-(sp)
	jsr	_jit_lookup
	addq.l	#4,sp
go:	move.l	d0,a0
	movem.l	_zr,d2-d7/a2-a4		; (a5 and a6 are kept by C)
	jmp	(a0)

; ---- out: d0 is the Z80's address
_t_trap:
	move.w	#2,_zexit
	bra.s	_t_exitpc
_t_halt:
	move.w	#1,_zexit
	tst.w	d7
	bmi.s	_t_exitpc
	move.w	d7,d1
	lsr.w	#2,d1
	add.b	d1,_zrcnt
	moveq	#0,d7
_t_exitpc:
	move.w	d0,_zpc
	save
	move.l	oldsp,sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; ---- an exit without its block, a block that is gone, a comparison that failed
_t_link:
	move.l	(sp)+,a0
	save
	move.l	a0,-(sp)
	jsr	_jit_link
	addq.l	#4,sp
	bra.s	go
_t_relink:
	move.l	(sp)+,a0
	save
	move.l	a0,-(sp)
	jsr	_jit_relink
	addq.l	#4,sp
	bra.s	go
_t_vmiss:
	move.l	(sp)+,a0
	save
	move.l	a0,-(sp)
	jsr	_jit_vmiss
	addq.l	#4,sp
	bra	go

; ---- RET. The condition codes are those of the time left
_t_ret:
	bmi.s	.out
	move.b	(a4)+,d1
	move.b	(a4)+,-(sp)
	move.w	(sp)+,d0
	move.b	d1,d0
	bra	disp
.out:	move.b	(a4)+,d1
	move.b	(a4)+,-(sp)
	move.w	(sp)+,d0
	move.b	d1,d0
	bra	_t_exitpc

; the same for 48K: compiled code goes to the one for its machine
_t_ret48:
	bmi.s	.out
	move.b	(a4)+,d1
	move.b	(a4)+,-(sp)
	move.w	(sp)+,d0
	move.b	d1,d0
	move.w	d0,d1
	lsl.w	#3,d0
	lea	_hash1+32768,a0
	lea	0(a0,d0.w),a0
	cmp.w	(a0)+,d1
	bne	miss
	addq.l	#2,a0
	move.l	(a0),a0
	jmp	(a0)
.out:	move.b	(a4)+,d1
	move.b	(a4)+,-(sp)
	move.w	(sp)+,d0
	move.b	d1,d0
	bra	_t_exitpc
_t_disp48:
	tst.w	d7
	bmi	_t_exitpc
	move.w	d0,d1
	lsl.w	#3,d0
	lea	_hash1+32768,a0
	lea	0(a0,d0.w),a0
	cmp.w	(a0)+,d1
	bne	miss
	addq.l	#2,a0
	move.l	(a0),a0
	jmp	(a0)

; ---- 128K: d0 = address + 0x4000, positive: the bank at 0xC000 (0-3FFF) or the ROM (4000-7FFF)
_t_rdhi:
	move.l	_bankptr,a0
	btst	#14,d0
	beq.s	.b
	move.l	_romptr,a0
	and.w	#$3fff,d0
.b:	move.b	0(a0,d0.w),d0
	rts

; ---- a write that needs a look: d0 address, d1 byte. After the call: the next address, T-states so far.
; Keeps d1. Comes back 4 bytes further, or not at all if compiled code was changed.
_t_wtrap:
	bsr.s	wbyte
	tst.b	_codehit
	bne.s	stop
	move.l	(sp)+,a0
	jmp	4(a0)
_t_wtrap16:
	bsr.s	wbyte
	move.w	d1,-(sp)
	move.w	(sp),-(sp)
	move.b	(sp)+,d1
	addq.w	#1,d0
	bsr.s	wbyte
	move.w	(sp)+,d1
	tst.b	_codehit
	bne.s	stop
	move.l	(sp)+,a0
	jmp	4(a0)
stop:	clr.b	_codehit		; the block may be the one that was changed: leave it
	move.l	(sp)+,a0
	move.w	(a0)+,d0
	move.w	(a0),d1
	and.w	#$3ff,d1
	sub.w	d1,d7
	move.w	(a0),d1
	lsr.w	#8,d1
	lsr.w	#2,d1
	add.b	d1,_zrcnt
	bra	_t_disp
; writes a byte whatever is there. Keeps d0 and d1, uses a0 and a1
wbyte:	move.l	d0,-(sp)
	move.l	d2,-(sp)
	moveq	#0,d2
	move.w	d0,d2
	rol.w	#4,d2
	and.w	#12,d2
	and.w	#$3fff,d0
	lea	_tg,a0
	move.l	0(a0,d2.w),a0
	lea	0(a0,d0.w),a0
	lea	_pg,a1
	move.l	0(a1,d2.w),a1
	move.b	(a0),d2
	bne.s	.what
.plain:	move.b	d1,0(a1,d0.w)
.none:	move.l	(sp)+,d2
	move.l	(sp)+,d0
	rts
.what:	btst	#1,d2
	bne.s	.none			; the ROM
	move.b	d1,0(a1,d0.w)
	btst	#0,d2
	beq.s	.code
	bsr	mark
	tst.b	(a0)			; mark leaves a0
	bpl.s	.none
.code:	st	_codehit		; compiled code
	movem.l	d1/d3-d7/a2-a4,-(sp)
	moveq	#0,d0
	move.w	42(sp),d0		; the address again: 36 of these, d2, high word of d0
	move.l	d0,-(sp)
	jsr	_code_write
	addq.l	#4,sp
	movem.l	(sp)+,d1/d3-d7/a2-a4
	bra.s	.none

; the screen: d0 offset in the bank (0-1AFF), a0 its tag. Queues the cell and lets its other bytes be written freely
mark:	movem.l	d1/a0-a1,-(sp)
	move.w	d0,d1
	cmp.w	#$1800,d0
	bhs.s	.attr
	lsr.w	#3,d1
	and.w	#$300,d1
	move.b	d0,d1
	bra.s	.cell
.attr:	sub.w	#$1800,d1
.cell:	move.l	_scrq_end,a1		; d1: 0-767
	move.w	d1,(a1)+
	move.l	a1,_scrq_end
	move.l	_scr_tag,a0
	lea	0(a0,d1.w),a1
	bclr	#0,$1800(a1)
	moveq	#0,d0
	move.b	d1,d0
	and.w	#$300,d1
	lsl.w	#3,d1
	add.w	d1,d0
	lea	0(a0,d0.w),a0
	moveq	#-2,d1
	and.b	d1,(a0)
	and.b	d1,$100(a0)
	and.b	d1,$200(a0)
	and.b	d1,$300(a0)
	and.b	d1,$400(a0)
	and.b	d1,$500(a0)
	and.b	d1,$600(a0)
	and.b	d1,$700(a0)
	movem.l	(sp)+,d1/a0-a1
	rts

; ---- the stack
_t_setsp:				; SP = d0. The place is the one after SP-1, so that 0x8000 is the end of 0x7FFF
	moveq	#0,d1			; after the call: the next address, T so far, as for a write
	move.w	d0,d1
	move.w	d0,-(sp)
	subq.w	#1,d1
	move.w	d1,d0
	rol.w	#4,d0
	and.w	#12,d0
	cmp.b	#2,_opt_stack
	beq.s	.set
	cmp.w	#$4000,d1		; into the screen? Then pushes have to be watched from now on
	blo.s	.set
	tst.b	_opt_stack
	bne.s	.code
	cmp.w	#$5b00,d1
	blo.s	.scr
.code:	lea	_tg,a0			; into compiled code? Then everything that is put on the stack
	move.l	0(a0,d0.w),a0
	move.w	d1,-(sp)
	and.w	#$3fff,d1
	lea	0(a0,d1.w),a0
	move.w	(sp)+,d1
	tst.b	(a0)
	bmi.s	.mod
	tst.b	1(a0)
	bmi.s	.mod
	tst.b	-1(a0)
	bpl.s	.set
.mod:	move.b	#2,_opt_stack
	bra.s	.watch
.scr:	move.b	#1,_opt_stack
.watch:	st	_sp_flush		; all blocks were compiled without: throw them away, this one too
.set:	lea	_pg,a0
	move.l	0(a0,d0.w),a4
	and.w	#$3fff,d1
	lea	1(a4,d1.w),a4
	moveq	#0,d1
	move.w	(sp)+,d1
	move.l	a4,a0
	sub.l	d1,a0
	move.l	a0,_spbase
	tst.b	_sp_flush
	bne.s	.flush
	move.l	(sp)+,a0
	jmp	4(a0)
.flush:	clr.b	_sp_flush
	save
	jsr	_jit_flush
	movem.l	_zr,d2-d7/a2-a4
	bra	stop
_t_pushchk:				; d1 on the stack
	subq.l	#2,a4
	move.l	a4,d0
	sub.l	_spbase,d0
	tst.b	_m128
	bne.s	.128
	tst.b	0(a6,d0.w)		; nearly always there is nothing special
	bne	_t_wtrap16
	tst.b	1(a6,d0.w)
	bne	_t_wtrap16
.put:	move.b	d1,(a4)
	move.w	d1,-(sp)
	move.b	(sp)+,1(a4)
	move.l	(sp)+,a0
	jmp	4(a0)
.128:	add.w	#$4000,d0
	bpl.s	.far
	tst.b	0(a6,d0.w)
	bne.s	.far
	tst.b	1(a6,d0.w)
	beq.s	.put
.far:	sub.w	#$4000,d0
	bra	_t_wtrap16
_t_phaf:
	moveq	#15,d0
	and.w	d6,d0
	lea	ccr2z(pc),a0
	move.b	0(a0,d0.w),d0
	or.b	_zhn,d0
	move.b	d2,-(a4)
	move.b	d0,-(a4)
	rts
_t_afw:					; d1 = AF, for t_pushchk
	moveq	#15,d0
	and.w	d6,d0
	lea	ccr2z(pc),a0
	move.b	d2,-(sp)
	move.w	(sp)+,d1
	move.b	0(a0,d0.w),d1
	or.b	_zhn,d1
	rts
_t_ppaf:
	moveq	#0,d0
	move.b	(a4)+,d0
	move.b	(a4)+,d2
	move.b	d0,d1
	and.b	#$3a,d1
	move.b	d1,_zhn
	clr.b	d6
	btst	#0,d0
	beq.s	.1
	addq.b	#1,d6
.1:	btst	#2,d0
	beq.s	.2
	addq.b	#2,d6
.2:	btst	#6,d0
	beq.s	.3
	addq.b	#4,d6
.3:	tst.b	d0
	bpl.s	.4
	addq.b	#8,d6
.4:	rts
; CCR (N Z V C) -> F (S Z . . . P . C)
ccr2z:	dc.b	0,1,4,5,$40,$41,$44,$45,$80,$81,$84,$85,$c0,$c1,$c4,$c5
_t_exhn:
	move.b	_zhn,d0
	move.b	_zhn_,_zhn
	move.b	d0,_zhn_
	rts
_t_djself:				; DJNZ to itself: only time passes
	move.w	d4,-(sp)
	moveq	#0,d0
	move.b	(sp)+,d0
	subq.b	#1,d0
	mulu	#13,d0
	sub.w	d0,d7
	and.w	#$ff,d4
	rts

; ---- LDIR and LDDR. After the call: next address, T so far, this address, T before this one
; Copies as much as there is time for, inside one 16K page of both the source and the target.
_t_ldir:
	move.l	(sp)+,a0
	sub.w	6(a0),d7
	move.l	a0,ldret
	clr.b	_zhn
	and.b	#$d,d6
.more:	moveq	#0,d0			; how many: time/21 + 1
	move.w	d7,d0
	bmi	ldstop
	cmp.w	#5376,d0		; short ones do not need the division
	blt.s	.div
	move.w	d4,d1
	beq.s	.div
	cmp.w	#256,d1
	bhs.s	.div
	move.w	d1,d0
	bra.s	.n1
.div:	divu	#21,d0
	addq.w	#1,d0
	move.w	d4,d1
	subq.w	#1,d1			; (0 is 65536)
	cmp.w	d1,d0
	bls.s	.n1
	move.w	d1,d0
	addq.w	#1,d0
.n1:	move.w	d3,d1			; to the end of the page: -HL & 3FFF, 0 is 4000
	neg.w	d1
	and.w	#$3fff,d1
	beq.s	.n2
	cmp.w	d1,d0
	bls.s	.n2
	move.w	d1,d0
.n2:	move.w	d5,d1
	neg.w	d1
	and.w	#$3fff,d1
	beq.s	.n3
	cmp.w	d1,d0
	bls.s	.n3
	move.w	d1,d0
.n3:	movem.l	d2/a2-a3,-(sp)
	move.w	d0,d2			; d2: how many
	bsr	ptrs			; a0 source, a1 target, a2 its tags
	move.w	d5,d1
	rol.w	#4,d1
	and.w	#12,d1
	lea	_page_rom,a3
	tst.b	0(a3,d1.w)
	bne.s	.rom
	move.w	d2,d1
	lsr.w	#2,d1
	bra.s	.e4
.l4:	tst.b	(a2)+
	bne.s	.h0
	move.b	(a0)+,(a1)+
	tst.b	(a2)+
	bne.s	.h1
	move.b	(a0)+,(a1)+
	tst.b	(a2)+
	bne.s	.h2
	move.b	(a0)+,(a1)+
	tst.b	(a2)+
	bne.s	.h3
	move.b	(a0)+,(a1)+
.e4:	dbra	d1,.l4
	moveq	#3,d1
	and.w	d2,d1
	bra.s	.e1
.l1:	tst.b	(a2)+
	bne.s	.hx
	move.b	(a0)+,(a1)+
.e1:	dbra	d1,.l1
.rom:	move.w	d2,d0			; all of them. (Into the ROM: nothing is written)
	movem.l	(sp)+,d2/a2-a3
	bsr	.count
	tst.w	d4
	bne	.more
	bra	ldend
.count:	add.b	d0,_zrcnt		; d0 bytes are done
	add.b	d0,_zrcnt
	add.w	d0,d3
	add.w	d0,d5
	sub.w	d0,d4
	mulu	#21,d0
	sub.w	d0,d7
	tst.w	d4
	bne.s	.c
	addq.w	#5,d7			; the last one takes 16
.c:	rts
.h0:	lsl.w	#2,d1			; left: d1 groups after this one
	addq.w	#4,d1
	bra.s	.hr
.h1:	lsl.w	#2,d1
	addq.w	#3,d1
	bra.s	.hr
.h2:	lsl.w	#2,d1
	addq.w	#2,d1
	bra.s	.hr
.h3:	lsl.w	#2,d1
	addq.w	#1,d1
.hr:	moveq	#3,d0
	and.w	d2,d0
	add.w	d0,d1
	bra.s	.hit
.hx:	addq.w	#1,d1
.hit:	move.w	d2,d0			; this byte needs a look: count those before it, then do it on its own
	sub.w	d1,d0
	move.b	(a0),d1
	movem.l	(sp)+,d2/a2-a3
	tst.w	d0
	beq.s	.none
	bsr.s	.count			; (cannot be the last)
.none:
	move.w	d5,d0
	bsr	wbyte
	moveq	#1,d0
	bsr.s	.count
	tst.b	_codehit
	bne.s	ldhit
	tst.w	d4
	bne	.more
ldend:	move.l	ldret,a0		; done: on with the block
	jmp	8(a0)
ldhit:	clr.b	_codehit
	tst.w	d4
	bne.s	ldstop
	move.l	ldret,a0
	move.w	(a0),d0
	bra	_t_disp
ldstop:	or.b	#2,d6			; P: not finished
	move.l	ldret,a0		; not finished: the same instruction again
	move.w	4(a0),d0
	bra	_t_disp
_t_lddr:
	move.l	(sp)+,a0
	sub.w	6(a0),d7
	move.l	a0,ldret
	clr.b	_zhn
	and.b	#$d,d6
.more:	moveq	#0,d0
	move.w	d7,d0
	bmi.s	ldstop
	divu	#21,d0
	addq.w	#1,d0
	move.w	d4,d1
	subq.w	#1,d1
	cmp.w	d1,d0
	bls.s	.n1
	move.w	d1,d0
	addq.w	#1,d0
.n1:	move.w	d3,d1			; to the start of the page: (HL & 3FFF) + 1
	and.w	#$3fff,d1
	addq.w	#1,d1
	cmp.w	d1,d0
	bls.s	.n2
	move.w	d1,d0
.n2:	move.w	d5,d1
	and.w	#$3fff,d1
	addq.w	#1,d1
	cmp.w	d1,d0
	bls.s	.n3
	move.w	d1,d0
.n3:	movem.l	d2/a2-a3,-(sp)
	move.w	d0,d2
	bsr	ptrs
	addq.l	#1,a0
	addq.l	#1,a1
	addq.l	#1,a2
	move.w	d5,d1
	rol.w	#4,d1
	and.w	#12,d1
	lea	_page_rom,a3
	tst.b	0(a3,d1.w)
	bne.s	.rom
	move.w	d2,d1
	bra.s	.e1
.l1:	tst.b	-(a2)
	bne.s	.hx
	move.b	-(a0),-(a1)
.e1:	dbra	d1,.l1
.rom:	move.w	d2,d0
	movem.l	(sp)+,d2/a2-a3
	bsr.s	.count
	tst.w	d4
	bne	.more
	bra	ldend
.count:	add.b	d0,_zrcnt
	add.b	d0,_zrcnt
	sub.w	d0,d3
	sub.w	d0,d5
	sub.w	d0,d4
	mulu	#21,d0
	sub.w	d0,d7
	tst.w	d4
	bne.s	.c
	addq.w	#5,d7
.c:	rts
.hx:	addq.w	#1,d1
	move.w	d2,d0
	sub.w	d1,d0
	move.b	-(a0),d1
	movem.l	(sp)+,d2/a2-a3
	tst.w	d0
	beq.s	.none
	bsr.s	.count
.none:	move.w	d5,d0
	bsr	wbyte
	moveq	#1,d0
	bsr.s	.count
	tst.b	_codehit
	bne	ldhit
	tst.w	d4
	bne	.more
	bra	ldend
; a0 = place of HL, a1 = of DE, a2 = tag of DE
ptrs:	move.w	d3,d1
	move.w	d3,d0
	rol.w	#4,d0
	and.w	#12,d0
	and.w	#$3fff,d1
	lea	_pg,a1
	move.l	0(a1,d0.w),a0
	lea	0(a0,d1.w),a0
	move.w	d5,d1
	move.w	d5,d0
	rol.w	#4,d0
	and.w	#12,d0
	and.w	#$3fff,d1
	move.l	0(a1,d0.w),a1
	lea	0(a1,d1.w),a1
	lea	_tg,a2
	move.l	0(a2,d0.w),a2
	lea	0(a2,d1.w),a2
	rts

; ---- ports. d0 port, d1 byte; after the call: T-states so far
_t_in:	btst	#0,d0
	bne.s	.c
	addq.w	#1,_fe_reads
	tst.b	_tape_playing
	beq.s	.scan
	move.l	(sp),a0			; the tape runs: is it time for the next edge?
	moveq	#0,d1
	move.w	(a0),d1
	ext.l	d7
	sub.l	d7,d1
	add.l	_slice_end,d1
	cmp.l	_tape_edge,d1
	bge.s	.c
.scan:	move.w	d0,-(sp)		; port FE: the half rows whose address bit is 0
	moveq	#0,d0
	move.b	(sp)+,d0
	lea	_keytab,a0
	move.b	0(a0,d0.w),d0
	or.b	_tape_bit,d0
	move.l	(sp)+,a0
	jmp	2(a0)
.c:	save
	move.l	(sp)+,a0
	moveq	#0,d1
	move.w	(a0)+,d1
	move.l	a0,-(sp)
	ext.l	d7
	sub.l	d7,d1
	add.l	_slice_end,d1
	move.l	d1,-(sp)
	and.l	#$ffff,d0
	move.l	d0,-(sp)
	jsr	_c_in
	addq.l	#8,sp
	movem.l	_zr,d2-d7/a2-a4
	rts
_t_out:	btst	#0,d0
	bne	outc
	btst	#1,d0
	beq	outc			; (128K: could be 7FFD as well)
_t_outfe:				; port FE: border and beeper
	move.b	_ulaout,d0
	eor.b	d1,d0
	and.b	#$17,d0
	beq.s	.same
	move.b	d1,_ulaout
	btst	#4,d0
	beq.s	.noise
	moveq	#0,d0			; when it moved, in units of 4 T
	move.w	_beepn,d0
	cmp.w	#1020,d0
	bhs.s	.noise
	addq.w	#2,_beepn
	lea	_beept,a0
	lea	0(a0,d0.w),a1
	move.l	(sp),a0
	move.w	(a0),d0
	ext.l	d7
	sub.l	d7,d0
	add.l	_slice_end,d0
	lsr.l	#2,d0
	move.w	d0,(a1)
.noise:	moveq	#7,d0
	and.b	d1,d0
	move.b	d0,_border
	tst.b	_hw_border		; full screen: the colour changes at once
	beq.s	.same
	add.w	d0,d0
	lea	_hw_pal,a0
	move.w	0(a0,d0.w),$ffff8240.w
.same:	move.l	(sp)+,a0
	jmp	2(a0)
outc:	save
	move.l	(sp)+,a0
	move.b	d1,outval
	moveq	#0,d1
	move.w	(a0)+,d1
	move.l	a0,-(sp)
	ext.l	d7
	sub.l	d7,d1
	add.l	_slice_end,d1
	move.l	d1,-(sp)
	moveq	#0,d1
	move.b	outval,d1
	move.l	d1,-(sp)
	and.l	#$ffff,d0
	move.l	d0,-(sp)
	jsr	_c_out
	lea	12(sp),sp
	movem.l	_zr,d2-d7/a2-a4
	rts

; ---- the rare instructions, in C. After the call: which, next address, T so far
_t_cop:	save
	move.l	(sp),a0
	moveq	#0,d1
	move.w	4(a0),d1
	move.l	d1,-(sp)
	move.w	2(a0),d1
	move.l	d1,-(sp)
	move.w	(a0),d1
	move.l	d1,-(sp)
	jsr	_c_op
	lea	12(sp),sp
	movem.l	_zr,d2-d7/a2-a4
	tst.l	d0
	bne.s	.away
	move.l	(sp)+,a0
	jmp	6(a0)
.away:	addq.l	#4,sp
	clr.b	_codehit
	move.w	_zpc,d0
	bra	_t_disp

; ---- arithmetic with every flag: A op d1. H is bit 4 of a ^ b ^ result
_f_add:	move.b	d2,d0
	eor.b	d1,d0
	add.b	d1,d2
fadd:	bsr	getccr
	eor.b	d2,d0
	and.b	#$10,d0
	move.b	d0,_zhn
	rts
_f_adc:	move.b	d2,d0
	eor.b	d1,d0
	lsr.b	#1,d6
	addx.b	d1,d2
	bra.s	xz
_f_sub:	move.b	d2,d0
	eor.b	d1,d0
	sub.b	d1,d2
fsub:	bsr	getccr
	eor.b	d2,d0
	and.b	#$10,d0
	or.b	#2,d0
	move.b	d0,_zhn
	rts
_f_sbc:	move.b	d2,d0
	eor.b	d1,d0
	lsr.b	#1,d6
	subx.b	d1,d2
	bsr	getccr
	bsr.s	fixz
	eor.b	d2,d0
	and.b	#$10,d0
	or.b	#2,d0
	move.b	d0,_zhn
	rts
xz:	bsr	getccr
	bsr.s	fixz
	eor.b	d2,d0
	and.b	#$10,d0
	move.b	d0,_zhn
	rts
fixz:	and.b	#$1b,d6			; ADDX only ever clears Z
	tst.b	d2
	bne.s	.n
	addq.b	#4,d6
.n:	rts
_f_cp:	move.b	d2,d0
	eor.b	d1,d0
	move.b	d2,-(sp)
	sub.b	d1,d2
	bsr	getccr
	eor.b	d2,d0
	and.b	#$10,d0
	or.b	#2,d0
	move.b	d0,_zhn
	move.b	(sp)+,d2
	rts
getccr:					; d6 = the flags. (MOVE CCR on a 68010 and up)
_op_getccr:
	move.w	sr,d6
	rts
_f_and:	and.b	d1,d2
	move.b	d2,d1
	bsr.s	_t_szp
	move.b	#$10,_zhn
	rts
_f_xor:	eor.b	d1,d2
	move.b	d2,d1
	bra.s	_t_szp
_f_or:	or.b	d1,d2
	move.b	d2,d1
; S, Z and parity of d1; C = H = N = 0. Keeps d0 and d1
_t_szp:	move.w	d0,-(sp)
	clr.b	_zhn
	moveq	#0,d0
	move.b	d1,d0
	lea	_szptab,a0
	move.b	0(a0,d0.w),d6
	move.w	(sp)+,d0
	rts
_t_bit:					; BIT: d1 is the byte and the bit; C stays, P is as Z, H = 1
	and.b	#1,d6
	move.b	#$10,_zhn
	tst.b	d1
	bne.s	.1
	or.b	#6,d6
	rts
.1:	bpl.s	.2
	or.b	#8,d6
.2:	rts
_t_inc:	move.b	d1,d0			; d1 + 1; C stays
	addq.b	#1,d1
	bsr.s	partccr
	eor.b	d1,d0
	and.b	#$10,d0
	move.b	d0,_zhn
	rts
_t_dec:	move.b	d1,d0
	subq.b	#1,d1
	bsr.s	partccr
	eor.b	d1,d0
	and.b	#$10,d0
	or.b	#2,d0
	move.b	d0,_zhn
	rts
partccr:
	movem.w	d6,-(sp)		; (MOVEM leaves the flags)
	bsr	getccr
	and.b	#$e,d6
	btst	#0,1(sp)
	beq.s	.1
	addq.b	#1,d6
.1:	addq.l	#2,sp
	rts
_t_addhl:				; d0 += d1: C, H, N = 0
	move.w	d0,-(sp)
	eor.w	d1,(sp)
	add.w	d1,d0
	bcs.s	.c
	and.b	#$e,d6
	bra.s	.1
.c:	or.b	#1,d6
.1:	eor.w	d0,(sp)
	move.b	(sp)+,d1
	and.b	#$10,d1
	move.b	d1,_zhn
	rts
_t_adchl:
	move.w	d3,d0
	eor.w	d1,d0
	lsr.b	#1,d6
	addx.w	d1,d3
	bsr.s	hlccr
	move.b	d0,_zhn
	rts
_t_sbchl:
	move.w	d3,d0
	eor.w	d1,d0
	lsr.b	#1,d6
	subx.w	d1,d3
	bsr.s	hlccr
	or.b	#2,d0
	move.b	d0,_zhn
	rts
hlccr:	bsr	getccr
	and.b	#$1b,d6
	tst.w	d3
	bne.s	.1
	addq.b	#4,d6
.1:	eor.w	d3,d0
	lsr.w	#8,d0
	and.b	#$10,d0
	rts

; ---- after code was written: nothing on a 68000, the instruction cache on a 68020 and up
_flush_cache:
	tst.w	_cpu_type
	beq.s	.no
	move.l	d2,-(sp)
	move.l	a2,-(sp)
	pea	flushit(pc)
	move.w	#38,-(sp)
	trap	#14
	addq.l	#6,sp
	move.l	(sp)+,a2
	move.l	(sp)+,d2
.no:	rts
flushit:
	cmp.w	#40,_cpu_type
	bhs.s	.40
	dc.w	$4e7a,$0002		; movec cacr,d0
	or.w	#$0808,d0		; clear both caches
	dc.w	$4e7b,$0002
	rts
.40:	dc.w	$f4f8			; cpusha bc
	rts

	section	data
	xdef	_alufull,_op_movesr,_op_getccr
_alufull:
	dc.l	_f_add,_f_adc,_f_sub,_f_sbc,_f_and,_f_xor,_f_or,_f_cp
_op_movesr:
	dc.w	$40c0

	section	bss
	xdef	_zr,_zpc,_zexit,_zhn,_zhn_,_iff1,_iff2,_spbase,_pg,_tg,_mbase,_tbase,_slice_end,_m128,_bankptr,_romptr
	xdef	_codehit,_sp_flush,_page_rom,_ulaout,_border,_hw_border,_hw_pal,_beepn,_beept,_keys,_szptab,_cpu_type
	xdef	_keytab,_t_disp48,_t_ret48,_t_outfe,_hash1,_hash2,_zi,_zim,_zr7,_zrofs,_zrcnt,_fe_reads
_zr:	ds.l	9
_spbase:	ds.l	1
_pg:	ds.l	4
_tg:	ds.l	4
_page_rom:	ds.l	4		; the first byte of each: not 0 for the ROM
_mbase:	ds.l	1
_tbase:	ds.l	1
_bankptr:	ds.l	1
_romptr:	ds.l	1
_slice_end:	ds.l	1
oldsp:	ds.l	1
ldret:	ds.l	1
_zpc:	ds.w	1
_zexit:	ds.w	1
_iff1:	ds.b	1
_iff2:	ds.b	1
_zhn:	ds.b	1
_zhn_:	ds.b	1
_zi:	ds.b	1
_zim:	ds.b	1
_zr7:	ds.b	1
_zrofs:	ds.b	1
_zrcnt:	ds.b	1
_m128:	ds.b	1
_codehit:	ds.b	1
_sp_flush:	ds.b	1
_ulaout:	ds.b	1
_border:	ds.b	1
_hw_border:	ds.b	1
outval:	ds.b	1
	even
_cpu_type:	ds.w	1
_hw_pal:	ds.w	8
_beepn:	ds.w	1
_keytab:	ds.b	256
_fe_reads:	ds.w	1
_beept:	ds.w	512
_keys:	ds.b	8
_szptab:	ds.b	256
_hash1:	ds.b	65536
_hash2:	ds.b	8192
