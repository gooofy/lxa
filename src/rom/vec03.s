	/*
	 * The entry for address errors, at $F80B16 as on 3.1 (rom.ld puts it there).
	 *
	 * The vector is at 12, so programs that use a pointer that is NULL read the
	 * bytes of this address as fields (probe exec/vectors), and get along with 3.1's:
	 *   mp_SigBit (15) of a port:       $16, a valid signal number; AmiBlitz 3.15's
	 *                                   editor uses it as an index into a table of 32
	 *   Width, Height (12, 14) of a screen: Professional Page centres its screen
	 *                                   mode requester with them
	 */
.text
	ds.b    2               /* sections begin at multiples of 4 */
	.globl  _entryVec03
_entryVec03:
	jmp     _handleVec03
