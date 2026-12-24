/* BIOS copies this entire image into SDRAM before entering either CPU. */
    .section .startup,"ax"
    .global master_start, slave_start
    .long master_start, 0x0603f000, master_start, 0x0603f000
    .rept 124
    .long halt
    .endr
    .long slave_start, 0x06040000, slave_start, 0x06040000
    .rept 124
    .long halt
    .endr
    .org 0x400
master_start:
    mov #0xf0,r0
    ldc r0,sr
    mov.l master_stack,r15
    mov.l cache_control,r1
    mov #0x11,r0
    mov.b r0,@r1
    mov.l bss_start,r1
    mov.l bss_end,r2
    mov #0,r0
1:  cmp/hs r2,r1
    bt 2f
    mov.l r0,@r1
    add #4,r1
    bra 1b
    nop
2:  mov.l main_address,r0
    jsr @r0
    nop
halt:
    bra halt
    nop
    .align 2
master_stack: .long 0x0603f000
cache_control: .long 0xfffffe92
bss_start: .long __bss_start
bss_end: .long __bss_end
main_address: .long _main
    .org 0x480
slave_start:
    mov #0xf0,r0
    ldc r0,sr
    mov.l slave_stack,r15
    mov.l slave_comm,r1
    mov.l slave_ok,r2
3:  mov.l @r1,r0
    cmp/eq r2,r0
    bt 3b
    mov.l slave_main_address,r0
    jsr @r0
    nop
    bra halt
    nop
    .align 2
slave_stack: .long 0x06040000
slave_comm: .long 0x20004024
slave_ok: .long 0x535f4f4b
slave_main_address: .long _slave_main

