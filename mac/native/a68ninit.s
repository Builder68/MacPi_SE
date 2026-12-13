| a68ninit.s - "Aurora68 Native": tells programs where the kernel's native-call page is (sdk/native/README.md,
| docs/08 item 192). MPL-2.0. GNU as MIT syntax, 68020.
|
| A program that wants to run ARM code on the Pi (sdk/native/a68native.h) asks Gestalt for 'a68n'. This INIT
| installs that selector when the kernel offers native calls: the slot-9 window's header ('PSMB', psmb.h) has
| PSMB_FEAT_NATIVE in its features word (offset 8), and the native page (PSMB_OFF_NATIVE, $5F000 into the window)
| answers 'A68N' at +4. The answer is the page's address in the mode the Mac runs in: $F905F000 in 32-bit mode,
| $0095F000 in 24-bit mode (the window's 24-bit alias). No selector at all on a kernel without native calls, in
| Classic Mode, with mac.native=off or mac.mmu=full, so that a program falls back to its 68k code.
| The selector function (8 words) is copied into the system heap; the page's address is part of it.

	.text
	.globl	init_start
	.equ	_NewPtrSys,	0xA51E
	.equ	_NewGestalt,	0xA3AD
	.equ	PSMB_FEAT_NATIVE_BIT, 4
	.equ	PSMB_OFF_NATIVE, 0x5F000

init_start:
	movem.l	%d0-%d2/%a0-%a2,-(%sp)
	lea	0xF9000000,%a1
	tst.b	0x0CB2			| MMU32Bit: 24-bit mode uses the slot's 24-bit alias
	bne.s	1f
	lea	0x00900000,%a1
1:	cmp.l	#0x50534D42,(%a1)	| 'PSMB'
	bne.s	done
	move.l	8(%a1),%d0
	btst	#PSMB_FEAT_NATIVE_BIT,%d0
	beq.s	done
	lea	PSMB_OFF_NATIVE(%a1),%a2
	cmp.l	#0x4136384E,4(%a2)	| 'A68N': on now (not in Classic Mode)
	bne.s	done
	move.l	#sel_end-sel_start,%d0
	.short	_NewPtrSys
	move.l	%a0,%d0
	beq.s	done
	lea	sel_start(%pc),%a1
	move.l	%a0,%d1
	moveq	#(sel_end-sel_start)/2-1,%d2
2:	move.w	(%a1)+,(%a0)+
	dbf	%d2,2b
	move.l	%d1,%a0
	move.l	%a2,sel_page-sel_start(%a0)
	move.l	#0x6136386E,%d0		| 'a68n'
	.short	_NewGestalt		| A0 = the function, D0 = the selector
done:	movem.l	(%sp)+,%d0-%d2/%a0-%a2
	rts

| FUNCTION (selector: OSType; VAR response: LongInt): OSErr, Pascal: the page's address
sel_start:
	move.l	4(%sp),%a0
	move.l	sel_page(%pc),(%a0)
	clr.w	12(%sp)
	move.l	(%sp)+,%a0
	addq.l	#8,%sp
	jmp	(%a0)
sel_page:
	.long	0
sel_end:
