/* ARM EABI Linux. No C runtime, dynamic loader, init scripts or Android. */
#include <asm/unistd.h>
#include <stddef.h>
#include "sys.h"
#include "frame.h"
#include <linux/inotify.h>
#include <linux/falloc.h>
#include <linux/stat.h>
#include <asm/errno.h>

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
    /* Reserve the child protocol descriptors before opening pipes or devices. */
    for (int i = 0; i <= REPLY_FD; ++i)
        if (invoke(__NR_dup2, fd, i, 0, 0, 0, 0) < 0)
            return 0;
    if (fd > REPLY_FD)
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

static int release_on_idle;

static void release_pixels(void)
{
    /* Only the writer knows that drawing and any outstanding request
     * have finished. Discard the pixel prefix of this memfd in both
     * mappings. ARM EABI passes each 64-bit range as low, high.
     * Unsupported hole punching just retains the old backing. */
    invoke(__NR_fallocate, FRAME_FD, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
           0, 0, sizeof(((struct frame *)0)->pixels), 0);
}

/* Hidden renderers already wait on their command pipe. Give a quick
 * refocus a chance to reuse the pages. One timeout, then sleep indefinitely.
 * Poll errors and incoming commands never authorize a discard. */
void os_wait(int fd, int timeout_ms)
{
    struct { int fd; short events, revents; } desc = { fd, 1 /* POLLIN */, 0 };
    int hidden = release_on_idle && fd == 0 && timeout_ms < 0;
    long n = invoke(__NR_poll, (long)&desc, 1, hidden ? 1000 : timeout_ms, 0, 0, 0);
    if (hidden && n == 0) {
        release_pixels();
        release_on_idle = 0;
    }
}

long os_entries(int fd, void *ptr, unsigned size)
{
    return invoke(__NR_getdents64, fd, (long)ptr, size, 0, 0, 0);
}

long os_pid(void)
{
    return invoke(__NR_getpid, 0, 0, 0, 0, 0, 0);
}

long os_openat(int directory, const char *name, int flags)
{
    return invoke(__NR_openat, directory, (long)name, flags, 0, 0, 0);
}

int os_regular(int fd)
{
    struct statx info;
    return invoke(__NR_statx, fd, (long)"", 0x1000 /* AT_EMPTY_PATH */,
                  STATX_TYPE, (long)&info, 0) == 0 && (info.stx_mask & STATX_TYPE)
           && (info.stx_mode & 0170000) == 0100000;
}

int os_watch_input(void)
{
    int fd = invoke(__NR_inotify_init1, IN_NONBLOCK | IN_CLOEXEC, 0, 0, 0, 0, 0);
    if (fd < 0)
        return -1;
    if (invoke(__NR_inotify_add_watch, fd, (long)"/dev/input",
               IN_CREATE | IN_MOVED_TO | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF,
               0, 0, 0) < 0) {
        os_close(fd);
        return -1;
    }
    return fd;
}

int os_boot_options(char *buffer, unsigned capacity)
{
    if (!capacity || invoke(__NR_mount, (long)"proc", (long)"/proc", (long)"proc",
                            14, 0, 0) < 0)
        return 0;
    int fd = os_open("/proc/cmdline", 02000000);
    if (fd < 0)
        return 0;
    long length = os_read(fd, buffer, capacity);
    os_close(fd);
    if (length < 0 || length >= (long)capacity)
        return 0;
    buffer[length] = 0;
    return 1;
}

/* Only the explicitly designated public virtio volume. No fallback to userdata.
 * MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC. */
int os_mount_files(void)
{
    return invoke(__NR_mount, (long)"/dev/vda", (long)"/Files", (long)"ext2",
                  15, 0, 0) == 0;
}

void os_poll(struct poll_slot *slots, unsigned count, int timeout)
{
    invoke(__NR_poll, (long)slots, count, timeout, 0, 0, 0);
}

/* One writer per pipe. Each packet fits PIPE_BUF. Only the renderer may
 * block on a reply, and only after making exactly one request. */
static int packet(int call, int fd, void *data, unsigned size)
{
    long n;
    do {
        n = invoke(call, fd, (long)data, size, 0, 0, 0);
    } while (n == -EINTR);
    return n == (long)size;
}

int os_send(int fd, struct command message)
{
    return packet(__NR_write, fd, &message, sizeof message);
}

static uint32_t generation;

int os_receive(struct command *message)
{
    if (!packet(__NR_read, 0, message, sizeof *message))
        return 0;
    if (message->op == '+') {
        generation = message->generation;
        release_on_idle = 0;
    } else if (message->op == '-') {
        release_on_idle = message->x == RELEASE_IDLE;
        if (message->x == RELEASE_NOW)
            release_pixels();
    }
    return 1;
}

uint32_t os_generation(void)
{
    return generation;
}

int os_ack(int fd, int status)
{
    return packet(__NR_write, fd, &status, sizeof status);
}

int os_flip(uint32_t token, uint64_t timestamp, uint32_t operation)
{
    struct request request = {timestamp, token, operation};
    int status;
    if (!packet(__NR_write, REQUEST_FD, &request, sizeof request)
        || !packet(__NR_read, REPLY_FD, &status, sizeof status))
        return FAILED;
    return status;
}

/* Snapshot a shared file once, not once per address space. The ARM virt
 * experiment uses 4 KiB pages. No demand fault or pixel read is needed. */
long os_frame_pages(struct frame *frame)
{
    unsigned char pages[(sizeof(*frame) + 4095) / 4096];
    if (invoke(__NR_mincore, (long)frame, sizeof(*frame), (long)pages, 0, 0, 0) < 0)
        return -1;
    long count = 0;
    for (unsigned i = 0; i < sizeof(pages); ++i)
        count += pages[i] & 1;
    return count;
}

void os_release(struct child *child)
{
    os_unmap(child->frame, sizeof(struct frame));
    os_close(child->pipe);
    os_close(child->requests);
    os_close(child->replies);
    *child = (struct child){0};
}

long os_start(const char *path, struct child *child)
{
    int ends[3][2] = {{-1,-1},{-1,-1},{-1,-1}};
    struct frame *frame = NULL;
    long pid = -1;
    int mem = invoke(__NR_memfd_create, (long)"app-pixels", 1 /* CLOEXEC */, 0, 0, 0, 0);
    if (mem < 0)
        return -1;
    if (invoke(__NR_ftruncate, mem, sizeof(*frame), 0, 0, 0, 0) < 0)
        goto done;
    frame = os_map(mem, sizeof(*frame), 0);
    if (!frame)
        goto done;
    for (int i = 0; i < 3; ++i) {
        int flags = 02000000 | (i == 2 ? 0 : 04000); /* CLOEXEC, NONBLOCK except reply */
        if (invoke(__NR_pipe2, (long)ends[i], flags, 0, 0, 0, 0) < 0)
            goto done;
    }
    pid = invoke(__NR_fork, 0, 0, 0, 0, 0, 0);
    if (!pid) {
        const char *argv[] = {path, NULL};
        const char *envp[] = {NULL};
        if (invoke(__NR_dup2, ends[0][0], 0, 0, 0, 0, 0) == 0
            && invoke(__NR_dup2, mem, FRAME_FD, 0, 0, 0, 0) == FRAME_FD
            && invoke(__NR_dup2, ends[1][1], REQUEST_FD, 0, 0, 0, 0) == REQUEST_FD
            && invoke(__NR_dup2, ends[2][0], REPLY_FD, 0, 0, 0, 0) == REPLY_FD)
            invoke(__NR_execve, (long)path, (long)argv, (long)envp, 0, 0, 0);
        mark("exec_failed", now_ns());
        invoke(__NR_exit, 127, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    if (pid > 0) {
        *child = (struct child){pid, ends[0][1], ends[1][0], ends[2][1], frame};
        ends[0][1] = ends[1][0] = ends[2][1] = -1;
    }
done:
    if (pid < 0 && frame)
        os_unmap(frame, sizeof(*frame));
    os_close(mem);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j)
            if (ends[i][j] >= 0)
                os_close(ends[i][j]);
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
