/*
 * methods.s - DoMethod(), DoSuperMethod(), CoerceMethod() and the same with A,
 *             SetSuperAttrs()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 *
 * A class begins with the hook that is its dispatcher.  Without an object or a
 * class the result is 0, also when it is the object that has no class, or the
 * class that has no superclass.
 */
	.set	cl_Super, 24
	.set	o_Class, -4		/* of a pointer to an object */
	.set	OM_SET, 0x103

	.text
	.even
	.globl	_DoMethod
	.globl	_DoMethodA
	.globl	_DoSuperMethod
	.globl	_DoSuperMethodA
	.globl	_CoerceMethod
	.globl	_CoerceMethodA
	.globl	_SetSuperAttrs

/* ULONG DoMethod(Object *, ULONG method, ...): a message on the stack */
_DoMethod:
	lea	8(sp),a1
	bra.s	true_class
/* ULONG DoMethodA(Object *, Msg) */
_DoMethodA:
	move.l	8(sp),a1
true_class:
	move.l	4(sp),d0
	beq.s	nothing
	move.l	d0,a0
	move.l	o_Class(a0),a0
	bra.s	dispatch

/* ULONG DoSuperMethod(struct IClass *, Object *, ULONG method, ...) */
_DoSuperMethod:
	lea	12(sp),a1
	bra.s	super_class
/* ULONG DoSuperMethodA(struct IClass *, Object *, Msg) */
_DoSuperMethodA:
	move.l	12(sp),a1
super_class:
	move.l	4(sp),d0
	beq.s	nothing
	move.l	d0,a0
	move.l	cl_Super(a0),a0
	move.l	8(sp),d0
	beq.s	nothing
	bra.s	dispatch

/* ULONG CoerceMethod(struct IClass *, Object *, ULONG method, ...) */
_CoerceMethod:
	lea	12(sp),a1
	bra.s	this_class
/* ULONG CoerceMethodA(struct IClass *, Object *, Msg) */
_CoerceMethodA:
	move.l	12(sp),a1
this_class:
	move.l	4(sp),d0
	beq.s	nothing
	move.l	d0,a0
	move.l	8(sp),d0
	beq.s	nothing

/* class A0, object D0 and not 0, message A1 */
dispatch:
	move.l	a0,d1
	beq.s	no_class
	move.l	a2,-(sp)
	move.l	d0,a2
	bsr.s	enter
	move.l	(sp)+,a2
	rts
enter:
	move.l	8(a0),-(sp)		/* h_Entry */
	rts
no_class:
	moveq	#0,d0
nothing:
	rts

/* ULONG SetSuperAttrs(struct IClass *, Object *, ULONG tag, ...) */
_SetSuperAttrs:
	lea	12(sp),a0
	clr.l	-(sp)			/* struct opSet: no GadgetInfo, */
	move.l	a0,-(sp)		/* the tags */
	pea	OM_SET
	move.l	sp,-(sp)
	move.l	24(sp),-(sp)		/* the object and the class */
	move.l	24(sp),-(sp)
	bsr.s	_DoSuperMethodA
	lea	24(sp),sp
	rts
