
.text

	/* The Kickstart header as programs read it (SysInfo; probe exec/machine:
	   AmigaOS 3.1 on the reference has a 512K ROM, Kickstart 40.70). */
	dc.w 	0x1114		/* match word: 512K ROM */
	jmp     _coldstart  /* cold start / reset */

	dc.l	0x0000ffff  /* unknown            */
	dc.w    40          /* Kickstart version  */
	dc.w    70          /* Kickstart revision */

	/* The vector for address errors is at 12, so the last byte of this
	   address is what a program reads as mp_SigBit of a port that is NULL.
	   It is $16 on 3.1 (probe exec/vectors), a valid signal number;
	   AmiBlitz 3.15's editor uses it as an index into a table of 32. */
	ds.b    6
	.globl  _entryVec03
_entryVec03:            /* $F80016 */
	jmp     _handleVec03

/*
    .global ___restore_a4
___restore_a4:
    _geta4:     lea ___a4_init,a4
                rts
*/

