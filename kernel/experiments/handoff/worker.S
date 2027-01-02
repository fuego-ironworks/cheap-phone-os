/* QEMU Cortex-A15. The context identifies the conduit on the new core.
 * Only the original entry clears the shared BSS. */
.syntax unified
.arm
.fpu vfpv3-d16
.arch_extension virt
.arch_extension sec
.text
/* r0 = PSCI function, r1 = affinity, r2 = address or affinity level,
 * r3 = context (0 HVC, 1 SMC). All calls here use 32-bit arguments. */
.global firmware_call
.type firmware_call, %function
firmware_call:
    dsb sy
    cmp r3, #1
    beq 1f
    hvc #0
    bx lr
1:  smc #0
    bx lr
.size firmware_call, . - firmware_call

.global worker_entry
.type worker_entry, %function
worker_entry:
    cpsid if
    mov r4, r0
    ldr sp, =worker_stack_top
    mrc p15, 0, r0, c1, c0, 2
    orr r0, r0, #(15 << 20)
    mcr p15, 0, r0, c1, c0, 2
    isb
    mov r0, #(1 << 30)
    vmsr fpexc, r0
    mov r0, r4
    bl instrument_worker
    ldr r0, =0x84000002     /* PSCI CPU_OFF */
    mov r1, #0
    mov r2, #0
    mov r3, r4
    bl firmware_call
    /* A failed CPU_OFF must never be mistaken for a reusable CPU. */
1:  wfi
    b 1b
.size worker_entry, . - worker_entry

.bss
.balign 8
    .space 65536
worker_stack_top:
.section .note.GNU-stack, "", %progbits
