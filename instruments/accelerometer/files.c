#include "browser.h"
#include "screen.h"
#include "sys.h"

__attribute__((noreturn)) void _start(void)
{
    mark("files_ns", now_ns());
    mark("files_pid", os_pid());
    int active = 0, dirty = 0, public_disk = 0, mounted = 0, loaded = 0;
    uint64_t retry = 0;
    for (;;) {
        struct command message;
        while (os_receive(&message)) {
            if (message.op == '-') {
                active = 0;
            } else if (message.op == '+') {
                public_disk = message.y;
                active = dirty = 1;
            } else if (active && loaded && message.op == 'T') {
                dirty |= browser_tap(message.x, message.y);
            } else if (active && loaded && message.op == 'D') {
                dirty |= browser_key('b');
            }
        }
        if (active && public_disk && !loaded && now_ns() >= retry) {
            if (!mounted)
                mounted = os_mount_files();
            if (mounted && browser_open("/Files")) {
                loaded = dirty = 1;
                mark("files_ready_ns", now_ns());
            } else {
                if (!retry)
                    mark("storage_wait_ns", now_ns());
                retry = now_ns() + 250000000u;
            }
        }
        if (active && dirty && screen_open()) {
            struct surface back = screen_back();
            browser_draw(back.pixels, back.stride);
            if (screen_present() == 1) {
                dirty = 0;
                mark(loaded ? "files_commit_ns" : "files_wait_commit_ns", now_ns());
            }
        }
        os_wait(0, !active ? -1 : dirty ? 5 : public_disk && !loaded ? 250 : -1);
    }
}
