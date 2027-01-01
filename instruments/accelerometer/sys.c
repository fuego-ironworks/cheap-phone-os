/* ARM EABI Linux. No C runtime, dynamic loader, init scripts or Android. */
#include <asm/unistd.h>
#include <stddef.h>
#include "sys.h"

static inline long invoke(long id, long a, long b, long c, long d, long e, long f)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    register long r5 __asm__("r5") = f;
    register long r7 __asm__("r7") = id;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3),
                     "r"(r4), "r"(r5), "r"(r7) : "cc", "memory");
    return r0;
}

void *memcpy(void *dest, const void *src, size_t size)
{
    unsigned char *p = dest;
    const unsigned char *q = src;
    while (size--)
        *p++ = *q++;
    return dest;
}

void *memset(void *dest, int value, size_t size)
{
    unsigned char *p = dest;
    while (size--)
        *p++ = (unsigned char)value;
    return dest;
}

long os_open(const char *path, int flags)
{
    return invoke(__NR_open, (long)path, flags, 0, 0, 0, 0);
}

long os_read(int fd, void *ptr, unsigned size)
{
    return invoke(__NR_read, fd, (long)ptr, size, 0, 0, 0);
}

void os_close(int fd)
{
    invoke(__NR_close, fd, 0, 0, 0, 0, 0);
}

long os_ioctl(int fd, unsigned long request, void *arg)
{
    return invoke(__NR_ioctl, fd, request, (long)arg, 0, 0, 0);
}

void *os_map(int fd, unsigned size, unsigned long long offset)
{
    /* ARM mmap2 takes the page number in 4096-byte units. */
    if ((offset & 4095) || (offset >> 44))
        return NULL;
    long result = invoke(__NR_mmap2, 0, size, 3, 1, fd, offset >> 12);
    return (unsigned long)result >= (unsigned long)-4095 ? NULL : (void *)result;
}

void os_unmap(void *ptr, unsigned size)
{
    invoke(__NR_munmap, (long)ptr, size, 0, 0, 0, 0);
}

static int console = -1;
int mount_devices(void)
{
    if (invoke(__NR_getpid, 0, 0, 0, 0, 0, 0) != 1)
        return 0;
    const char fs[] = "devtmpfs";
    long result = invoke(__NR_mount, (long)fs, (long)"/dev", (long)fs, 2, 0, 0);
    console = os_open("/dev/console", 1 | 0400); /* O_WRONLY | O_NOCTTY */
    if (console < 0)
        console = 1; /* inherit initial kernel console when available */
    return result == 0;
}

/* The small 5.15 kernel can omit the old time32 ABI. The 4.14
 * donor predates clock_gettime64. Both use the same boot-clock origin. */
struct time64 { int64_t seconds, ns; };
struct time32 { int32_t seconds, ns; };

uint64_t now_ns(void)
{
    struct time64 wide;
    struct time32 old;
    long result = invoke(__NR_clock_gettime64, 7 /* CLOCK_BOOTTIME */, (long)&wide, 0, 0, 0, 0);
    if (result == 0)
        return (uint64_t)wide.seconds * 1000000000u + wide.ns;
    if (result == -38 /* ENOSYS */ &&
        invoke(__NR_clock_gettime, 7, (long)&old, 0, 0, 0, 0) == 0)
        return (uint64_t)old.seconds * 1000000000u + old.ns;
    return 0;
}

void sleep_ms(unsigned ms)
{
    struct time64 wide = { ms / 1000, ms % 1000 * 1000000 };
    if (invoke(__NR_clock_nanosleep_time64, 1 /* CLOCK_MONOTONIC */, 0,
               (long)&wide, 0, 0, 0) == -38) {
        struct time32 old = { wide.seconds, wide.ns };
        invoke(__NR_nanosleep, (long)&old, 0, 0, 0, 0, 0);
    }
}

void mark(const char *event, uint64_t ns)
{
    if (console < 0)
        return;
    char line[96] = "accel ";
    unsigned n = 6;
    while (*event && n < 70)
        line[n++] = *event++;
    line[n++] = ' ';
    unsigned start = n;
    do {
        line[n++] = '0' + ns % 10;
        ns /= 10;
    } while (ns);
    for (unsigned i = start, j = n - 1; i < j; i++, j--) {
        char c = line[i];
        line[i] = line[j];
        line[j] = c;
    }
    line[n++] = '\n';
    for (unsigned sent = 0; sent < n;) {
        long done = invoke(__NR_write, console, (long)(line + sent), n - sent, 0, 0, 0);
        if (done <= 0)
            break;
        sent += done;
    }
}

/* libgcc's default division trap tries to call libc raise(). PID 1 must
 * remain alive even if a future change introduces a zero denominator. */
__attribute__((noreturn)) int __aeabi_idiv0(int unused)
{
    (void)unused;
    static const char error[] = "accel division_fault\n";
    invoke(__NR_write, console, (long)error, sizeof(error) - 1, 0, 0, 0);
    for (;;)
        invoke(__NR_pause, 0, 0, 0, 0, 0, 0);
}

__attribute__((noreturn)) long long __aeabi_ldiv0(long long unused)
{
    (void)unused;
    __aeabi_idiv0(0);
}
