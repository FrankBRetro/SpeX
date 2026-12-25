; SPECS: draws 8 x 8 cells in ST low resolution, and marks them as seen
; Copyright (C) 2026 Francis C Bullen. GPL-2.0-or-later: see LICENSE
	section	text
	xdef	_draw_cells
; void draw_cells(u16 *from, u16 *to)
; A byte of 8 pixels becomes 4 bytes, one in each plane: paper ^ (pixels & (ink ^ paper)), and MOVEP puts them there.
line	macro
	move.b	\1*256(a0),d0
	beq.s	.p\@
	add.w	d0,d0
	add.w	d0,d0
	move.l	0(a2,d0.w),d1
	and.l	d3,d1
	eor.l	d2,d1
	movep.l	d1,\1*160(a1)
	moveq	#0,d0
	bra.s	.e\@
.p\@:	movep.l	d2,\1*160(a1)
.e\@:
	endm
_draw_cells:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	48(sp),a3
	move.l	52(sp),d7
	lea	_vexp,a2
	move.l	_scr_mem,a4
	move.l	_scr_tag,a5
	moveq	#1,d4
	bra	.more
.cell:	move.w	(a3)+,d5
	moveq	#0,d0
	lea	0(a4,d5.w),a6
	move.b	$1800(a6),d0		; the attribute
	lsl.w	#3,d0
	lea	_vtab,a0
	movem.l	0(a0,d0.w),d2-d3	; paper, ink ^ paper
	move.w	d5,d0
	add.w	d0,d0
	lea	_vofs,a1
	moveq	#0,d1
	move.w	0(a1,d0.w),d1
	move.l	_vbuf,a1
	add.l	d1,a1
	lea	0(a5,d5.w),a0		; the tags: seen
	or.b	d4,$1800(a0)
	move.w	d5,d0			; the first byte: (cell & 300) * 8 + (cell & FF)
	and.w	#$300,d0
	move.w	d0,d1
	lsl.w	#3,d0
	sub.w	d1,d0
	add.w	d5,d0
	lea	0(a5,d0.w),a0
	or.b	d4,(a0)
	or.b	d4,$100(a0)
	or.b	d4,$200(a0)
	or.b	d4,$300(a0)
	or.b	d4,$400(a0)
	or.b	d4,$500(a0)
	or.b	d4,$600(a0)
	or.b	d4,$700(a0)
	lea	0(a4,d0.w),a0
	moveq	#0,d0
	line	0
	line	1
	line	2
	line	3
	line	4
	line	5
	line	6
	line	7
.more:	cmp.l	a3,d7
	bne	.cell
	movem.l	(sp)+,d2-d7/a2-a6
	rts
