/* One QEMU Cortex-A15 runs Linux. The other owns the instrument until
 * explicitly released. Only the original entry clears the shared BSS. */
.syntax unified
.arm
.fpu vfpv3-d16
.arch_extension virt
.text
.global start_worker
.type start_worker, %function
start_worker:
    push {r4, lr}
    ldr r0, =0x84000003     /* PSCI CPU_ON */
    mov r1, #1
    ldr r2, =worker_entry
    mov r3, #0
    dsb sy
    hvc #0
    pop {r4, pc}
.size start_worker, . - start_worker

worker_entry:
    cpsid if
    ldr sp, =worker_stack_top
    mrc p15, 0, r0, c1, c0, 2
    orr r0, r0, #(15 << 20)
    mcr p15, 0, r0, c1, c0, 2
    isb
    mov r0, #(1 << 30)
    vmsr fpexc, r0
    bl instrument_worker
    dsb sy
    ldr r0, =0x84000002     /* PSCI CPU_OFF */
    hvc #0
1:  wfi
    b 1b

.bss
.balign 8
    .space 65536
worker_stack_top:
.section .note.GNU-stack, "", %progbits
