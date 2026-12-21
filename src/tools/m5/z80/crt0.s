; Start-up for the milestone 5 sound driver (CPS-1 sound board Z80).
; RAM is $D000-$D7FF. No interrupts are used: the driver polls the YM2151 timer flag.
        .module crt0
        .globl  _main
        .area   _HEADER (ABS)
        .org    0x0000
        di
        ld      sp, #0xd800
        jp      init
        .org    0x0038
        ret
        .org    0x0066
        retn
        .org    0x0080
init:
        im      1
        ld      hl, #0xd000
        ld      de, #0xd001
        ld      bc, #0x07ff
        ld      (hl), #0
        ldir
        call    gsinit
        call    _main
halt_loop:
        jr      halt_loop

        .area   _HOME
        .area   _CODE
        .area   _INITIALIZER
        .area   _GSINIT
        .area   _GSFINAL
        .area   _DATA
        .area   _INITIALIZED
        .area   _BSEG
        .area   _BSS
        .area   _HEAP

        .area   _GSINIT
gsinit:
        ld      bc, #l__INITIALIZER
        ld      a, b
        or      a, c
        jr      z, gsinit_done
        ld      de, #s__INITIALIZED
        ld      hl, #s__INITIALIZER
        ldir
gsinit_done:
        .area   _GSFINAL
        ret
