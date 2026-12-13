| SPDX-License-Identifier: GPL-2.0-only
| mac/browser/engine/m68k_setjmp.S - setjmp and longjmp for the 68k engine (compat-m68k/setjmp.h): what GCC's m68k
| calling convention keeps across a call, d2-d7, a2-a6, sp and fp2-fp7, and where to go back to. a5 is saved like the
| others (the engine never changes it: the program's globals).
	.text
	.globl	setjmp
	.type	setjmp,@function
setjmp:
	move.l	4(%sp),%a0		| the buffer
	move.l	(%sp),%d0		| the return address
	movem.l	%d2-%d7/%a2-%a6,(%a0)
	move.l	%sp,44(%a0)
	move.l	%d0,48(%a0)
	fmovem.x %fp2-%fp7,52(%a0)
	moveq	#0,%d0
	rts
	.size	setjmp,.-setjmp

	.globl	longjmp
	.type	longjmp,@function
longjmp:
	move.l	4(%sp),%a0		| the buffer
	move.l	8(%sp),%d0		| the value (never 0)
	bne.s	1f
	moveq	#1,%d0
1:	fmovem.x 52(%a0),%fp2-%fp7
	movem.l	(%a0),%d2-%d7/%a2-%a6
	move.l	44(%a0),%sp		| setjmp's sp: its return address on top
	move.l	48(%a0),(%sp)
	rts
	.size	longjmp,.-longjmp
	.section .note.GNU-stack,"",%progbits
