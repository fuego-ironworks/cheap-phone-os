/* Test-only QEMU virt map. Fixed scanout above the Linux memory limit. */
#include <stdint.h>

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
