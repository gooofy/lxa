/*
 * beginio.s - BeginIO()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
	.text
	.even
	.globl	_BeginIO
/* VOID BeginIO(struct IORequest *): the device's own BeginIO vector */
_BeginIO:
	move.l	a6,-(sp)
	move.l	8(sp),a1
	move.l	20(a1),a6		/* io_Device */
	jsr	-30(a6)
	move.l	(sp)+,a6
	rts
