| SPDX-License-Identifier: MPL-2.0
| mac/browser/mac/glue.s - Aurora68 Browser's calls that the trap lists cannot express: register-based traps, the
| Device Manager's Control call to MacTCP's .IPP (and Riptide's .IPP6), and the resolver ('dnrp') called the way
| Apple's DNR glue calls it, with its result procedure. Mostly as mac/piplay/net.s and fs.s (Aurora68 Play), whose
| notes explain the register conventions.
	.text

| short mac_PBControl(void *pb), mac_PBControlAsync(void *pb)
	.globl	mac_PBControl
mac_PBControl:
	move.l	4(%sp),%a0
	.short	0xA004			| _Control
	ext.l	%d0
	rts
	.globl	mac_PBControlAsync
mac_PBControlAsync:
	move.l	4(%sp),%a0
	.short	0xA404			| _Control,async
	ext.l	%d0
	rts

| long mac_dnr_call(void *code, long sel, long a, long b, long c, long d): the resolver's entry point
	.globl	mac_dnr_call
mac_dnr_call:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	68(%sp),-(%sp)
	move.l	68(%sp),-(%sp)
	move.l	68(%sp),-(%sp)
	move.l	68(%sp),-(%sp)
	move.l	68(%sp),-(%sp)
	move.l	68(%sp),%a0
	jsr	(%a0)
	lea	20(%sp),%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| pascal void mac_dnr_result(struct hostInfo *hi, char *userData): *(long *)userData = 1
	.globl	mac_dnr_result
mac_dnr_result:
	move.l	4(%sp),%a0
	move.l	#1,(%a0)
	move.l	(%sp)+,%a0
	addq.l	#8,%sp
	jmp	(%a0)

| void mac_HLock(void *h), mac_HUnlock(void *h), mac_DisposHandle(void *h), mac_DisposPtr(void *p)
	.globl	mac_HLock
mac_HLock:
	move.l	4(%sp),%a0
	.short	0xA029			| _HLock
	rts
	.globl	mac_HUnlock
mac_HUnlock:
	move.l	4(%sp),%a0
	.short	0xA02A			| _HUnlock
	rts
	.globl	mac_DisposHandle
mac_DisposHandle:
	move.l	4(%sp),%a0
	.short	0xA023			| _DisposHandle
	rts
	.globl	mac_DisposPtr
mac_DisposPtr:
	move.l	4(%sp),%a0
	.short	0xA01F			| _DisposPtr
	rts

| long mac_GetHandleSize(void *h)
	.globl	mac_GetHandleSize
mac_GetHandleSize:
	move.l	4(%sp),%a0
	.short	0xA025			| _GetHandleSize
	rts

| long mac_FreeMem(void): the application heap's free bytes
	.globl	mac_FreeMem
mac_FreeMem:
	.short	0xA01C			| _FreeMem
	rts

| void *mac_NewPtr(long size): NewPtr without clearing (big blocks the engine fills itself), NULL if no room
	.globl	mac_NewPtr
mac_NewPtr:
	move.l	4(%sp),%d0
	.short	0xA11E			| _NewPtr
	move.l	%a0,%d0
	rts

| void *mac_TempNewHandle(long size): a handle in the Process Manager's temporary memory (System 7, outside the
| program's partition), or NULL. TempNewHandle(size, VAR err): Handle is _OSDispatch with the selector word $001D
| pushed last; the call pops its arguments and the selector and leaves the handle.
	.globl	mac_TempNewHandle
mac_TempNewHandle:
	move.l	%d2,-(%sp)
	subq.l	#2,%sp			| the error word
	clr.l	-(%sp)			| room for the handle
	move.l	14(%sp),-(%sp)		| size
	pea	8(%sp)			| &err
	move.w	#0x001D,-(%sp)
	.short	0xA88F			| _OSDispatch
	move.l	(%sp)+,%d0
	tst.w	(%sp)+
	beq.s	1f
	moveq	#0,%d0
1:	move.l	%d0,%a0
	move.l	(%sp)+,%d2
	rts

| long mac_Gestalt(long selector, long *response)
	.globl	mac_Gestalt
mac_Gestalt:
	move.l	4(%sp),%d0
	.short	0xA1AD			| _Gestalt
	move.l	8(%sp),%a1
	move.l	%a0,(%a1)
	ext.l	%d0
	rts

| short mac_PBHGetFInfo(void *pb)
	.globl	mac_PBHGetFInfo
mac_PBHGetFInfo:
	move.l	4(%sp),%a0
	.short	0xA20C
	ext.l	%d0
	rts

| short mac_FindFolder(short vRefNum, long type, int create, short *foundVRefNum, long *foundDirID)
	.globl	mac_FindFolder
mac_FindFolder:
	movem.l	%d2/%a2,-(%sp)
	lea	12(%sp),%a2
	clr.w	-(%sp)
	move.w	2(%a2),-(%sp)
	move.l	4(%a2),-(%sp)
	moveq	#0,%d0
	move.b	11(%a2),%d0
	lsl.w	#8,%d0
	move.w	%d0,-(%sp)
	move.l	12(%a2),-(%sp)
	move.l	16(%a2),-(%sp)
	moveq	#0,%d0
	.short	0xA823			| _FindFolder
	move.w	(%sp)+,%d0
	ext.l	%d0
	movem.l	(%sp)+,%d2/%a2
	rts

| void *mac_NewHandle(long size): a relocatable block (the dialogs' item lists, the scrap), NULL if no room
	.globl	mac_NewHandle
mac_NewHandle:
	move.l	4(%sp),%d0
	.short	0xA122			| _NewHandle
	move.l	%a0,%d0
	rts

| void mac_SetHandleSize(void *h, long size)
	.globl	mac_SetHandleSize
mac_SetHandleSize:
	move.l	4(%sp),%a0
	move.l	8(%sp),%d0
	.short	0xA024			| _SetHandleSize
	rts
