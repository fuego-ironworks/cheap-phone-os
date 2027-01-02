/* Test-only QEMU virt map. Fixed scanout above the Linux memory limit. */
#include <stdint.h>
#include "../prelinux/platform.h"

/* The generic ARMv7-A compiler uses libgcc division helpers. A zero divisor
 * must halt this test rather than trying to raise a signal without libc. */
int __aeabi_idiv0(int value)
{
    (void)value;
    fatal();
}

long long __aeabi_ldiv0(long long value)
{
    (void)value;
    fatal();
}

void enter_linux(void) __attribute__((noreturn));

#ifndef OVERLAP
int __real_publish(unsigned *);
void __real_replay(void);

int __wrap_publish(unsigned *pixels)
{
    volatile unsigned *target = (volatile unsigned *)0x4e000000u;
    for (unsigned i = 0; i < 720u * 1280u; ++i)
        target[i] = pixels[i];
    return __real_publish((unsigned *)target);
}

__attribute__((noreturn)) void __wrap_replay(void)
{
    /* The host has checked the final blank by the time this call returns.
     * Do not pass a replay timestamp or live sample across the boundary. */
    __real_replay();
    enter_linux();
}
#endif

void enter_linux(void)
{
    __asm__ volatile(
        "dsb sy\n"
        "mov r0, #0\n"
        "vmsr fpexc, r0\n"
        "mvn r1, #0\n"
        "mov r2, #0x47000000\n" /* device tree */
        "mov r3, #0x42000000\n" /* ARM zImage */
        "isb\n"
        "bx r3\n"
        ::: "r0", "r1", "r2", "r3", "memory");
    __builtin_unreachable();
}
