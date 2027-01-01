@ arm.S - copying and filling with NEON for the H.264 decoder, and a way out of the middle of it.
    .syntax unified
    .thumb
    .text

@ void *h264_copy(void *to, const void *from, size_t n)
    .globl h264_copy
    .p2align 4
    .thumb_func
h264_copy:
    mov     r12, r0
    subs    r2, r2, #32
    blo     2f
1:  pld     [r1, #192]
    vld1.8  {d0-d3}, [r1]!
    subs    r2, r2, #32
    vst1.8  {d0-d3}, [r12]!
    bhs     1b
2:  tst     r2, #16                     @ the lowest bits still say how much is left
    beq     5f
    vld1.8  {d0-d1}, [r1]!
    vst1.8  {d0-d1}, [r12]!
5:  tst     r2, #8
    beq     6f
    vld1.8  {d0}, [r1]!
    vst1.8  {d0}, [r12]!
6:  ands    r2, r2, #7
    beq     4f
3:  ldrb    r3, [r1], #1
    subs    r2, r2, #1
    strb    r3, [r12], #1
    bne     3b
4:  bx      lr

@ void *h264_fill(void *to, int c, size_t n)
    .globl h264_fill
    .p2align 4
    .thumb_func
h264_fill:
    mov     r12, r0
    vdup.8  q0, r1
    vmov    q1, q0
    subs    r2, r2, #32
    blo     2f
1:  subs    r2, r2, #32
    vst1.8  {d0-d3}, [r12]!
    bhs     1b
2:  tst     r2, #16
    beq     5f
    vst1.8  {d0-d1}, [r12]!
5:  tst     r2, #8
    beq     6f
    vst1.8  {d0}, [r12]!
6:  ands    r2, r2, #7
    beq     4f
3:  subs    r2, r2, #1
    strb    r1, [r12], #1
    bne     3b
4:  bx      lr

@ int h264_mark(int *place): 0, and once more, not 0, when h264_back(place, value) is called
    .globl h264_mark
    .p2align 2
    .thumb_func
h264_mark:
    mov     r2, sp
    stmia   r0!, {r2, r4-r11, lr}
    vstmia  r0, {d8-d15}
    movs    r0, #0
    bx      lr

    .globl h264_back
    .p2align 2
    .thumb_func
h264_back:
    ldmia   r0!, {r2, r4-r11, lr}
    vldmia  r0, {d8-d15}
    mov     sp, r2
    mov     r0, r1
    bx      lr
