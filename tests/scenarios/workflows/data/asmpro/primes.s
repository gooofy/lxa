; Primes: prints the prime numbers below LIMIT.
; It tests what a program of several sections needs: macros with parameters, local
; labels, a table made by REPT, relocated addresses, BSS.

LIMIT	= 100

CALL	MACRO
	jsr	(_LVO\1,a6)
	ENDM

PRINT	MACRO				; format, address of the values
	move.l	#\1,d1
	move.l	#\2,d2
	CALL	VPrintf
	ENDM

	incdir	"include:"
	include	"lvo/exec_lib.i"
	include	"lvo/dos_lib.i"

	SECTION	primes,CODE

start:	movem.l	d2-d5/a2/a6,-(sp)
	moveq	#20,d5
	move.l	4.w,a6
	lea	dosname,a1
	moveq	#37,d0
	CALL	OpenLibrary
	move.l	d0,dosbase
	beq.s	.done
	move.l	d0,a6

	moveq	#2,d3
.next:	bsr.s	prime
	beq.s	.not
	move.l	d3,number
	PRINT	format,number
	addq.l	#1,count
.not:	addq.l	#1,d3
	cmp.l	#LIMIT,d3
	blo.s	.next

	bsr.s	squares
	PRINT	total,count
	move.l	a6,a1
	move.l	4.w,a6
	CALL	CloseLibrary
	moveq	#0,d5
.done:	move.l	d5,d0
	movem.l	(sp)+,d2-d5/a2/a6
	rts

; D3: the number; Z is clear if it is a prime
prime:	moveq	#2,d4
.try:	move.w	d4,d0
	mulu	d0,d0
	cmp.l	d3,d0
	bhi.s	.yes
	move.l	d3,d0
	divu	d4,d0
	swap	d0
	tst.w	d0
	beq.s	.no
	addq.w	#1,d4
	bra.s	.try
.yes:	moveq	#1,d0
.no:	rts

; adds up the table
squares:
	lea	table,a0
	moveq	#(tabend-table)/2-1,d0
	moveq	#0,d1
.add:	add.w	(a0)+,d1
	dbf	d0,.add
	move.l	d1,sum
	rts

	SECTION	texts,DATA

dosname:	dc.b	"dos.library",0
format:	dc.b	"%ld ",0
total:	dc.b	10,"%ld primes; the squares of 0 to 9 make %ld",10,0
	even
N	SET	0
table:	REPT	10
	dc.w	N*N
N	SET	N+1
	ENDR
tabend:

	SECTION	vars,BSS

dosbase:	ds.l	1
number:	ds.l	1
count:	ds.l	1
sum:	ds.l	1
