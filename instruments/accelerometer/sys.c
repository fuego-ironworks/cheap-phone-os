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

static const int console = 1;
int mount_devices(void)
{
    if (invoke(__NR_getpid, 0, 0, 0, 0, 0, 0) != 1)
        return 0;
    const char fs[] = "devtmpfs";
    long result = invoke(__NR_mount, (long)fs, (long)"/dev", (long)fs, 2, 0, 0);
    int fd = os_open("/dev/console", 2 | 0400); /* O_RDWR | O_NOCTTY */
    if (fd < 0)
        return 0;
    for (int i = 0; i < 3; ++i)
        if (invoke(__NR_dup2, fd, i, 0, 0, 0, 0) < 0)
            return 0;
    if (fd > 2)
        os_close(fd);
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

/* A negative timeout blocks. Commands wake even a hidden application. */
void os_wait(int fd, int timeout_ms)
{
    struct { int fd; short events, revents; } desc = { fd, 1 /* POLLIN */, 0 };
    invoke(__NR_poll, (long)&desc, 1, timeout_ms, 0, 0, 0);
}

long os_entries(int fd, void *ptr, unsigned size)
{
    return invoke(__NR_getdents64, fd, (long)ptr, size, 0, 0, 0);
}

long os_pid(void)
{
    return invoke(__NR_getpid, 0, 0, 0, 0, 0, 0);
}

/* A single writer and a single reader per pipe. Each packet fits PIPE_BUF. */
int os_send(int fd, struct command message)
{
    return invoke(__NR_write, fd, (long)&message, sizeof message, 0, 0, 0) == sizeof message;
}

int os_receive(struct command *message)
{
    return os_read(0, message, sizeof *message) == sizeof *message;
}

long os_start(const char *path, int *sender)
{
    int ends[2];
    if (invoke(__NR_pipe2, (long)ends, 02000000 | 04000, 0, 0, 0, 0) < 0)
        return -1; /* O_CLOEXEC | O_NONBLOCK */
    long pid = invoke(__NR_fork, 0, 0, 0, 0, 0, 0);
    if (!pid) {
        const char *argv[] = { path, NULL };
        const char *envp[] = { NULL };
        if (invoke(__NR_dup2, ends[0], 0, 0, 0, 0, 0) == 0)
            invoke(__NR_execve, (long)path, (long)argv, (long)envp, 0, 0, 0);
        mark("exec_failed", now_ns());
        invoke(__NR_exit, 127, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    os_close(ends[0]);
    if (pid < 0)
        os_close(ends[1]);
    else
        *sender = ends[1];
    return pid;
}

long os_reap(void)
{
    int status;
    return invoke(__NR_wait4, -1, (long)&status, 1 /* WNOHANG */, 0, 0, 0);
}

void mark(const char *event, uint64_t ns)
{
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
