/* PID 1. Start two independent ELF programs, then route gestures.
 * Only these built-in, trusted programs can run in the experiment. */
#include "catalog.h"
#include "sys.h"
#include "touch.h"

enum { HOME = APP_COUNT };
static struct child { long pid; int pipe; } children[APP_COUNT + 1];
static unsigned foreground = ACCEL_PAGE, page = ACCEL_PAGE;

static int start(unsigned target)
{
    struct child *child = &children[target];
    if (child->pid > 0)
        return 1;
    const char *path = target == HOME ? "/home" : app_paths[target];
    child->pid = os_start(path, &child->pipe);
    if (child->pid <= 0)
        mark("spawn_failed", now_ns());
    return child->pid > 0;
}

static int send(unsigned target, unsigned op, unsigned x, unsigned y)
{
    if (children[target].pid > 0 &&
        os_send(children[target].pipe, (struct command){ op, x, y }))
        return 1;
    mark("send_failed", now_ns());
    return 0;
}

static void focus(unsigned target)
{
    if (!start(target))
        return;
    if (target != foreground && children[foreground].pid > 0 &&
        !send(foreground, '-', 0, 0))
        return;
    if (send(target, '+', page, 0))
        foreground = target;
    else if (children[foreground].pid > 0)
        send(foreground, '+', page, 0);
}

static void route(int gesture, unsigned x, unsigned y)
{
    if (foreground == HOME) {
        if (gesture == 'T') {
            focus(page);
            return;
        }
        unsigned next = page;
        if (gesture == 'L' && page + 1 < APP_COUNT)
            ++next;
        if (gesture == 'R' && page > 0)
            --next;
        if (next != page && send(HOME, '+', next, 0))
            page = next;
    } else if (gesture == 'U') {
        page = foreground;
        focus(HOME);
    } else if (foreground == FILES_PAGE && (gesture == 'T' || gesture == 'D')) {
        send(FILES_PAGE, gesture, x, y);
    }
}

__attribute__((noreturn)) void _start(void)
{
    uint64_t entry = now_ns();
    if (!mount_devices()) {
        mark("mount_failed", entry);
        for (;;)
            os_wait(-1, -1);
    }
    mark("pid1_ns", entry);
    int started = start(ACCEL_PAGE);
    start(FILES_PAGE);
    if (!started)
        focus(HOME);
    int listening = 0;
    for (;;) {
        long pid;
        while ((pid = os_reap()) > 0) {
            for (unsigned i = 0; i <= HOME; ++i) {
                if (children[i].pid != pid)
                    continue;
                mark("child_exited", pid);
                os_close(children[i].pipe);
                children[i].pid = 0;
                if (i == foreground) {
                    if (i != HOME)
                        focus(HOME);
                    else if (children[page].pid > 0)
                        focus(page);
                }
                break;
            }
        }
        unsigned x = 0, y = 0;
        int gesture = touch_next(&x, &y);
        if (gesture)
            route(gesture, x, y);
        int device = touch_descriptor();
        if (!listening && device >= 0) {
            mark("input_ready_ns", now_ns());
            listening = 1;
        }
        /* Recheck children on timeout. A touch wakes us immediately. */
        os_wait(device, device < 0 ? 10 : 250);
    }
}
