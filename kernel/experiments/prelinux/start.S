/* QEMU virt, ARMv7-A, one CPU. No Linux entry protocol or runtime. */
.syntax unified
.arm
.fpu vfpv3-d16
.section .text.start, "ax"
.global _start
_start:
    cpsid if
    ldr sp, =stack_top
    mrc p15, 0, r0, c1, c0, 2
    orr r0, r0, #(15 << 20)
    mcr p15, 0, r0, c1, c0, 2
    isb
    mov r0, #(1 << 30)
    vmsr fpexc, r0
    ldr r0, =zero_start
    ldr r1, =zero_end
    mov r2, #0
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    bl replay
2:  wfi
    b 2b
/* GCC may lower aggregate initialization to memset even in freestanding
 * mode. Keep r0 unchanged as required by the C ABI. */
.text
.global memset
.type memset, %function
memset:
    mov r3, r0
1:  cmp r2, #0
    bxeq lr
    strb r1, [r3], #1
    sub r2, r2, #1
    b 1b
.size memset, . - memset
.section .note.GNU-stack, "", %progbits
