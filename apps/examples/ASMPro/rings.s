; Rings: a window with rings, an example for Asm-Pro.
; A assembles it, J runs it; its close gadget ends it.

RINGS	= 12

CALL	MACRO
	jsr	(_LVO\1,a6)
	ENDM

	incdir	"include:"
	include	"intuition/intuition.i"
	include	"intuition/intuitionbase.i"
	include	"lvo/exec_lib.i"
	include	"lvo/intuition_lib.i"
	include	"lvo/graphics_lib.i"

	SECTION	rings,CODE

start:	movem.l	d2-d7/a2-a6,-(sp)
	move.l	4.w,a6
	lea	intname,a1
	moveq	#37,d0
	CALL	OpenLibrary
	move.l	d0,a4
	tst.l	d0
	beq.s	done
	lea	gfxname,a1
	moveq	#37,d0
	CALL	OpenLibrary
	move.l	d0,a5
	tst.l	d0
	beq.s	nogfx

	move.l	a4,a6
	move.l	ib_ActiveScreen(a6),screen
	sub.l	a0,a0
	lea	tags,a1
	CALL	OpenWindowTagList
	move.l	d0,a3
	tst.l	d0
	beq.s	nowin

	bsr.s	draw
wait:	move.l	4.w,a6
	move.l	wd_UserPort(a3),a0
	CALL	WaitPort
	move.l	wd_UserPort(a3),a0
	CALL	GetMsg
	move.l	d0,a1
	CALL	ReplyMsg

	move.l	a4,a6
	move.l	a3,a0
	CALL	CloseWindow
nowin:	move.l	4.w,a6
	move.l	a5,a1
	CALL	CloseLibrary
nogfx:	move.l	4.w,a6
	move.l	a4,a1
	CALL	CloseLibrary
done:	movem.l	(sp)+,d2-d7/a2-a6
	moveq	#0,d0
	rts

; the rings in the window A3, from the outer one to the inner one
draw:	move.l	a5,a6
	moveq	#RINGS,d7
.ring:	move.l	wd_RPort(a3),a1
	moveq	#3,d0
	and.w	d7,d0
	CALL	SetAPen
	move.l	wd_RPort(a3),a1
	move.w	#120,d0
	move.w	#56,d1
	move.w	d7,d2
	mulu	#9,d2
	move.w	d7,d3
	lsl.w	#2,d3
	CALL	DrawEllipse
	subq.w	#1,d7
	bne.s	.ring
	rts

	SECTION	data,DATA

intname:	dc.b	"intuition.library",0
gfxname:	dc.b	"graphics.library",0
title:	dc.b	"Rings",0
	even
tags:	dc.l	WA_CustomScreen
screen:	dc.l	0
	dc.l	WA_Left,340,WA_Top,40,WA_Width,240,WA_Height,112
	dc.l	WA_Title,title
	dc.l	WA_IDCMP,IDCMP_CLOSEWINDOW
	dc.l	WA_CloseGadget,1,WA_DragBar,1,WA_DepthGadget,1
	dc.l	WA_Activate,1
	dc.l	TAG_DONE
