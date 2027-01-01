/* Standalone instrument mode. The entire executable is PID 1. */
#include "sys.h"
#include "live.h"
#include "screen.h"

__attribute__((noreturn)) void _start(void)
{
    uint64_t start = now_ns(), panel = 0;
    struct live state = { .last_ns = start };
    int fd = -1, first = 1, recovering = 0;
    if (!mount_devices()) {
        mark("mount_failed", now_ns());
        for (;;)
            sleep_ms(1000);
    }

    if (!start) {
        mark("clock_failed", 0);
        for (;;)
            sleep_ms(1000);
    }
    int warned_screen = 0, warned_sensor = 0, waiting = 0;
    for (;;) {
        if (fd < 0) {
            fd = (int)os_open("/dev/accelerometer", 04000); /* O_RDONLY | O_NONBLOCK */
            if (fd < 0 && !warned_sensor) {
                mark("missing_sensor", now_ns());
                warned_sensor = 1;
            }
        }
        if (!screen_open()) {
            if (!warned_screen) {
                mark("missing_screen", now_ns());
                warned_screen = 1;
            }
            sleep_ms(10);
            continue;
        }
        if (!panel)
            panel = now_ns();

        struct sample s;
        long n = fd < 0 ? -11 : os_read(fd, &s, sizeof s);
        if (n != (long)sizeof s && n != -11 /* EAGAIN */ && n != -4 /* EINTR */) {
            os_close(fd);
            fd = -1;
        }
        enum action result = update(&state, n == (long)sizeof s ? &s : 0);
        if (result == WAITING && first && !waiting && now_ns() - panel >= 1000000000u) {
            mark("waiting_for_sample_ns", now_ns());
            waiting = 1;
        }
        if (result == PRESENTED && first) {
            uint64_t commit = now_ns();
            /* Hold serial output until after the first successful modeset. */
            mark("pid1_ns", start);
            mark("buffers_ns", panel);
            mark("sample_ns", state.last_ns);
            mark("first_commit_ns", commit);
            first = 0;
        } else if (result == EXPIRED) {
            mark("expired_ns", now_ns());
            recovering = 1;
        } else if (result == PRESENTED && recovering) {
            mark("recovered_ns", now_ns());
            recovering = 0;
        } else if (result == DISPLAY_FAILED) {
            mark("commit_failed", now_ns());
            sleep_ms(20);
        }
        /* The first sample incurs no sleep. The source returns the latest
         * value, so rendering can never accumulate a queue of old frames. */
        sleep_ms(fd < 0 ? 10 : 5);
    }
}
