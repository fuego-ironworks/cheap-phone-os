/* QEMU init variant only. Keep the real ARM syscall implementation and init.
 * Wrap the point after mounting procfs but before spawning any renderers. */
#include "sys.c"

int __real_os_boot_options(char *, unsigned);

static int token(const char *line, const char *key)
{
    while (*line) {
        while (*line == ' ')
            ++line;
        unsigned n = 0;
        while (key[n] && line[n] == key[n])
            ++n;
        if (!key[n] && (line[n] == 0 || line[n] == ' '))
            return 1;
        while (*line && *line != ' ')
            ++line;
    }
    return 0;
}

static void settle(unsigned ms)
{
    uint64_t end = now_ns() + 1000000u * ms;
    while (1) {
        uint64_t now = now_ns();
        if (now >= end)
            return;
        os_wait(-1, (end - now + 999999u) / 1000000u);
    }
}

static int load_input(int delay)
{
    mark("worker_ns", now_ns());
    if (delay) {
        /* Same two synthetic delays in both schedules. No GPIO is touched. */
        settle(10);
        settle(200);
    }
    mark("load_ns", now_ns());
    long fd = os_open("/virtio_input.ko", 0);
    long result = fd;
    if (fd >= 0) {
        result = invoke(__NR_finit_module, fd, (long)"", 0, 0, 0, 0);
        os_close(fd);
    }
    if (result < 0) {
        mark("module_errno", -result);
        return 1;
    }
    mark("loaded_ns", now_ns());
    return 0;
}

int __wrap_os_boot_options(char *line, unsigned capacity)
{
    if (!__real_os_boot_options(line, capacity))
        return 0;
    int parallel = token(line, "input.overlap=1");
    int delay = token(line, "input.delay=210");
    mark("overlap", parallel);
    mark("delay_ms", delay ? 210 : 0);
    long worker = invoke(__NR_fork, 0, 0, 0, 0, 0, 0);
    if (!worker) {
        int status = load_input(delay);
        invoke(__NR_exit, status, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    if (worker < 0) {
        mark("spawn_failed", now_ns());
        return 0;
    }
    /* PID 1 reaps the independent worker in the ordinary event loop.
     * In the serial control only, finish loading before starting any app. */
    if (!parallel) {
        int status;
        long r;
        do {
            r = invoke(__NR_wait4, worker, (long)&status, 0, 0, 0, 0);
        } while (r == -EINTR);
        if (r != worker || status)
            mark("worker_failed", now_ns());
    }
    return 1;
}
