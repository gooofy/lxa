; The sum of the numbers from 1 to 10
start:	moveq	#10,d0
	moveq	#0,d1
loop:	add.l	d0,d1
	subq.l	#1,d0
	bne.s	loop
	move.l	d1,result
	rts
result:	dc.l	0
