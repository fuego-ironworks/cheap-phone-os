/* Start the sensor only while this renderer has focus. */
#include "sys.h"
#include "live.h"
#include "screen.h"

__attribute__((noreturn)) void _start(void)
{
    uint64_t start = now_ns(), panel = 0;
    struct live state = { .last_ns = start };
    int fd = -1, first = 1, recovering = 0;
    int active = 0, wake_seen = 0;
    mark("app_ns", start);
    mark("app_pid", os_pid());
    if (!start) {
        mark("clock_failed", 0);
        for (;;)
            os_wait(-1, -1);
    }
    int unshown = 0, warned_sensor = 0, waiting = 0;
    for (;;) {
        struct command message;
        while (os_receive(&message)) {
            if (message.op == '-') {
                state.visible = 0;
                active = 0;
                if (fd >= 0)
                    os_close(fd);
                fd = -1;
            } else if (message.op == '+') {
                active = 1;
                panel = 0;
                wake_seen = 0;
                state.last_ns = now_ns();
            } else if (message.op == DISPLAY_READY && active && !panel) {
                wake_seen = 1;
            }
        }
        if (!active) {
            os_wait(0, -1);
            continue;
        }
        if (fd < 0) {
            fd = (int)os_open("/dev/accelerometer", 04000); /* O_RDONLY | O_NONBLOCK */
            if (fd < 0 && !warned_sensor) {
                mark("missing_sensor", now_ns());
                warned_sensor = 1;
            }
        }
        struct sample s;
        if (!screen_open()) {
            /* Report a working source independently of the panel. Discard
             * this record. Only a fresh read after screen_open may draw. */
            if (fd >= 0 && !unshown && os_read(fd, &s, sizeof s) == sizeof s &&
                s.format == FORMAT_ACC1 && s.boottime_ns > start) {
                uint64_t now = now_ns();
                if (s.boottime_ns <= now && now - s.boottime_ns < MAX_AGE_NS) {
                    mark("unshown_sample_ns", s.boottime_ns);
                    unshown = 1;
                }
            }
            os_wait(0, 10);
            continue;
        }
        if (!panel)
            panel = now_ns();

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
            mark("buffers_ns", panel);
            mark("sample_ns", state.last_ns);
            mark("drawn_ns", state.drawn_ns);
            mark("wake_seen", wake_seen);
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
            os_wait(0, 20);
            continue;
        }
        /* The first sample incurs no sleep. The source returns the latest
         * value, so rendering can never accumulate a queue of old frames. */
        os_wait(0, fd < 0 ? 10 : 5);
    }
}
