/* ROM container; 68000 instructions are encoded as words so no second
   cross-assembler is required. SH-2 code is built independently in C++. */
    .section .text
    .long 0x00fffffc,0x000003f0
    .rept 62
    .long 0x000003f0
    .endr
    .ascii "SEGA 32X        "
    .ascii "(C)2026         "
    .ascii "32X COLLISION CUBE                              "
    .ascii "32X COLLISION CUBE                              "
    .ascii "GM 00000000-00"
    .word 0
    .ascii "J               "
    .long 0,0x0003ffff,0x00ff0000,0x00ffffff
    .space 12,32
    .space 12,32
    .space 40,32
    .ascii "JUE             "
    .org 0x200
    .word 0x4ef9,0x0088,0x0800 /* jmp $880800 */
    .rept 46
    .word 0x4ef9,0x0088,0x0f00 /* jmp $880f00 (rte) */
    .endr
    .org 0x3c0
    .ascii "COLLISION CUBE  "
    .long 0,0x1000,0,sh_image_end-sh_image
    .long 0x06000400,0x06000480,0x06000000,0x06000200
    .org 0x3f0
    .include "src/picodrive_boot.inc"
    .org 0x800
    /* move.w #$2700,sr; lea $a15100,a0 */
    .word 0x46fc,0x2700,0x41f9,0x00a1,0x5100
    /* cmpi.l #M_OK,$20(a0); bne.s -10 */
    .word 0x0ca8,0x4d5f,0x4f4b,0x0020,0x66f6
    /* cmpi.l #S_OK,$24(a0); bne.s -10 */
    .word 0x0ca8,0x535f,0x4f4b,0x0024,0x66f6
    /* MD VDP H40, display enabled, interrupts disabled. */
    .word 0x33fc,0x8c81,0x00c0,0x0004
    .word 0x33fc,0x8144,0x00c0,0x0004
    /* move.l #0,$20(a0); bra.s . */
    .word 0x217c,0x0000,0x0000,0x0020
    /* Controller TH output. Poll on each MD VBlank, active-high COMM4. */
    .word 0x13fc,0x0040,0x00a1,0x0009
pad_loop:
    .word 0x3039,0x00c0,0x0004,0x0240,0x0008
    .word 0x6600
    .word pad_loop-.
pad_wait:
    .word 0x3039,0x00c0,0x0004,0x0240,0x0008
    .word 0x6700
    .word pad_wait-.
    .word 0x13fc,0x0040,0x00a1,0x0003,0x4e71,0x4e71
    .word 0x1039,0x00a1,0x0003,0x0240,0x003f
    .word 0x13fc,0x0000,0x00a1,0x0003,0x4e71,0x4e71
    .word 0x1239,0x00a1,0x0003,0x0241,0x0030,0xe549,0x8041
    .word 0x0a40,0x00ff,0x3140,0x0028
    .word 0x5268,0x002a /* addq.w #1,COMM5: 60/50 Hz clock */
    .word 0x13fc,0x0040,0x00a1,0x0003
    .word 0x6000
    .word pad_loop-.
    .org 0xf00
    .word 0x4e73
    .org 0x1000
sh_image:
    .incbin "build/sh2.bin"
sh_image_end:
    .org 0x40000






