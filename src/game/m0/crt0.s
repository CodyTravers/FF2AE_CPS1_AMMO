| CPS-1 68000 start-up for the milestone 0 test ROM.
| Vector table, RAM clear, .data copy from ROM, vblank (IRQ level 2) handler.

	.section .vectors,"a"
	.long	0x00FFF000		| initial supervisor stack (top of work RAM area)
	.long	_start			| reset PC
	.long	bus_error		| 2
	.long	address_error		| 3
	.long	illegal_instruction	| 4
	.long	zero_divide		| 5
	.rept	18			| vectors 6-23: CHK, TRAPV, privilege, trace, line A/F, traps...
	.long	unexpected
	.endr
	.long	unexpected		| 24 spurious
	.long	default_handler		| 25 level 1
	.long	vblank_handler		| 26 level 2: vblank
	.rept	37			| 27-63
	.long	default_handler
	.endr

	.text
	.globl	_start
_start:
	move.w	#0x2700, %sr		| interrupts off
	move.l	#0x00FFF000, %sp	| the stack (a restart after a fault comes here with any sp)
	move.b	#0x80, 0x800030		| reset coin control
	nop
	move.b	#0x00, 0x800030

| Registers the rest of the program does not set before they take effect,
| set to the values the code assumes (MAME starts them at 0; a board's
| power-up contents are not specified). move.w, not clr.w: on the 68000 clr
| reads the write-only register first.
	move.w	#0, 0x80010C		| CPS-A scroll1 x
	move.w	#0, 0x800118		| CPS-A star field 1 x, y, star field 2 x, y
	move.w	#0, 0x80011A
	move.w	#0, 0x80011C
	move.w	#0, 0x80011E
	move.w	#0, 0x800120		| CPS-A row scroll start offset
	move.w	#0x00FF, 0x800180	| sound latch: 0xFF, no command (the Z80 program's NO_OP)
	move.w	#0x000A, 0x800174	| C-board outputs ($34, C632 boards): coin 3 and 4 lockouts released

	lea	0xFF0000, %a0		| clear work RAM but the fault record ($FFFF00-$FFFFFF)
	move.l	#0xFF00/4-1, %d0
1:	clr.l	(%a0)+
	dbra	%d0, 1b
	cmp.l	#FAULT_MAGIC, 0xFFFF0C	| the record holds random bytes at power-on: start it at zero
	beq.s	6f
	lea	0xFFFF00, %a0
	moveq	#0x100/4-1, %d0
7:	clr.l	(%a0)+
	dbra	%d0, 7b
	move.l	#FAULT_MAGIC, 0xFFFF0C
6:

	lea	0x900000, %a0		| clear graphics RAM (192 KiB)
	move.l	#0x30000/4-1, %d0
2:	clr.l	(%a0)+
	subq.l	#1, %d0
	bpl.s	2b

	lea	__data_load, %a0	| copy .data from ROM
	lea	__data_start, %a1
	lea	__data_end, %a2
3:	cmpa.l	%a2, %a1
	bcc.s	4f
	move.w	(%a0)+, (%a1)+
	bra.s	3b
4:
	jsr	main
5:	bra.s	5b

vblank_handler:
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	jsr	vblank
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	rte

default_handler:
	rte

| Fault handlers: record the vector and the faulting PC at $FFFF00 (vector
| word, PC long at +2, access address long at +6), count it (word at +$0A;
| +$0C holds FAULT_MAGIC while the record is valid), then restart from the
| reset path: interrupts masked, the stack reset, the RAMs cleared but the
| record, the game from its power-on start (the attract). Assembled with
| FAULT_HALT (build_sandbox.sh, -DFAULT_HALT) they stop with interrupts
| masked instead, for a debugger. Interrupt levels other than 2 still return
| at once: a jumpered IRQ4 (JP1) would otherwise restart every frame.
	.equ	FAULT_MAGIC, 0x464C5421	| "FLT!"
unexpected:
	move.w	#0x2700, %sr
	move.w	#6, 0xFFFF00		| any of vectors 6-24
	bra.s	short_frame
bus_error:
	move.w	#2, 0xFFFF00
	bra.s	long_frame
address_error:
	move.w	#3, 0xFFFF00
long_frame:				| 68000 group 0 frame: PC at +10, address at +2
	move.l	10(%sp), 0xFFFF02
	move.l	2(%sp), 0xFFFF06
	bra.s	halt
illegal_instruction:
	move.w	#4, 0xFFFF00
	bra.s	short_frame
zero_divide:
	move.w	#5, 0xFFFF00
short_frame:				| normal frame: PC at +2
	move.l	2(%sp), 0xFFFF02
halt:
	move.w	#0x2700, %sr
	.ifdef	FAULT_HALT
1:	bra.s	1b
	.else
	addq.w	#1, 0xFFFF0A		| restarts since power-on
	jmp	_start
	.endif
