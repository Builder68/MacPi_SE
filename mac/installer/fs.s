| SPDX-License-Identifier: MPL-2.0
| mac/installer/fs.s - the File Manager calls Aurora68 Installer makes: each synchronous, its parameter block in
| A0, the result in D0 (and the block's ioResult). Trap words and HFSDispatch selectors from Inside Macintosh IV
| and V (File Manager); written for Aurora68 on 13 December 2026.
	.text
	.macro	pbcall name, trap
	.globl	\name
\name:	move.l	4(%sp),%a0
	.short	\trap
	ext.l	%d0
	rts
	.endm
	pbcall	ins_PBClose, 0xA001
	pbcall	ins_PBRead, 0xA002
	pbcall	ins_PBWrite, 0xA003
	pbcall	ins_PBGetEOF, 0xA011
	pbcall	ins_PBFlushVol, 0xA013
	pbcall	ins_PBHOpen, 0xA200
	pbcall	ins_PBHGetVInfo, 0xA207
	pbcall	ins_PBHCreate, 0xA208
	pbcall	ins_PBHDelete, 0xA209
	pbcall	ins_PBHOpenRF, 0xA20A
	pbcall	ins_PBHRename, 0xA20B

| _HFSDispatch ($A260): the selector in D0
	.macro	hfscall name, sel
	.globl	\name
\name:	move.l	4(%sp),%a0
	moveq	#\sel,%d0
	.short	0xA260
	ext.l	%d0
	rts
	.endm
	hfscall	ins_PBCatMove, 5
	hfscall	ins_PBDirCreate, 6
	hfscall	ins_PBGetFCBInfo, 8
	hfscall	ins_PBGetCatInfo, 9
	hfscall	ins_PBSetCatInfo, 10

| short ins_FindFolder(short vRefNum, long type, int create, short *foundVRefNum, long *foundDirID):
| the Folder Manager (System 7), a Pascal function whose selector goes in D0 (as mac/piplay/fs.s)
	.globl	ins_FindFolder
ins_FindFolder:
	movem.l	%d2/%a2,-(%sp)		| a Pascal trap may change D2, which GCC expects kept
	lea	12(%sp),%a2		| the first argument's slot
	clr.w	-(%sp)			| room for the OSErr
	move.w	2(%a2),-(%sp)		| vRefNum
	move.l	4(%a2),-(%sp)		| folderType
	moveq	#0,%d0
	move.b	11(%a2),%d0
	lsl.w	#8,%d0
	move.w	%d0,-(%sp)		| createFolder: a BOOLEAN in the high byte
	move.l	12(%a2),-(%sp)		| VAR foundVRefNum
	move.l	16(%a2),-(%sp)		| VAR foundDirID
	moveq	#0,%d0
	.short	0xA823			| _FindFolder
	move.w	(%sp)+,%d0
	ext.l	%d0
	movem.l	(%sp)+,%d2/%a2
	rts

| void ins_ShutDwnStart(void): restart the Macintosh (_ShutDown with selector 2 on the stack)
	.globl	ins_ShutDwnStart
ins_ShutDwnStart:
	movem.l	%d2/%a2,-(%sp)
	move.w	#2,-(%sp)
	.short	0xA895
	movem.l	(%sp)+,%d2/%a2
	rts
