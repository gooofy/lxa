/*
 * tofserver.s - the interrupt server of AddTOF()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
	.text
	.even
	.globl	_alib_tof_server
/* A1: the struct Isrvstr.  0 and the Z flag let the other servers have the
 * interrupt, too, whatever the function returns. */
_alib_tof_server:
	move.l	26(a1),-(sp)		/* Carg */
	move.l	22(a1),a0		/* ccode */
	jsr	(a0)
	addq.l	#4,sp
	moveq	#0,d0
	rts
