/*
 * hooks.s - CallHookA(), CallHook(), HookEntry()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 *
 * A hook gets itself in A0, the object in A2 and the message in A1.
 */
	.text
	.even
	.globl	_CallHookA
	.globl	_CallHook
	.globl	_HookEntry

/* ULONG CallHook(struct Hook *, Object *, ...): the rest is the message */
_CallHook:
	lea	12(sp),a1
	bra.s	call
/* ULONG CallHookA(struct Hook *, Object *, APTR message) */
_CallHookA:
	move.l	12(sp),a1
call:
	move.l	4(sp),a0
	move.l	a2,-(sp)
	move.l	12(sp),a2
	bsr.s	enter
	move.l	(sp)+,a2
	rts

enter:
	move.l	8(a0),-(sp)		/* h_Entry */
	rts

/* h_Entry for a hook whose function, h_SubEntry, is in C:
 * ULONG function(struct Hook *, Object *, APTR message) */
_HookEntry:
	move.l	a1,-(sp)
	move.l	a2,-(sp)
	move.l	a0,-(sp)
	move.l	12(a0),a0
	jsr	(a0)
	lea	12(sp),sp
	rts
