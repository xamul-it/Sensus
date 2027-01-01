@ thread.s - where the program's threads begin. As with the process itself (openihu/crt/entry.s), the kernel is given ARM code; the C
@ is Thumb. The assembler takes only Thumb for this target, so the ARM instructions are words.
@   r0 = {function, its argument}, from ihu/thread.h
    .syntax unified
    .text
    .globl ihu_arm_thread
    .p2align 2
ihu_arm_thread:
    .word 0xE590C000        @ ldr  r12, [r0]
    .word 0xE5900004        @ ldr  r0, [r0, #4]
    .word 0xE38CC001        @ orr  r12, r12, #1    (Thumb bit)
    .word 0xE12FFF1C        @ bx   r12
