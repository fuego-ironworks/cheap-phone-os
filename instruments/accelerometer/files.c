#include "browser.h"
#include "screen.h"
#include "sys.h"

__attribute__((noreturn)) void _start(void)
{
    mark("files_ns", now_ns());
    mark("files_pid", os_pid());
    if (browser_open("/Files"))
        mark("files_ready_ns", now_ns());
    else
        mark("directory_failed", now_ns());
    int active = 0, dirty = 0;
    for (;;) {
        struct command message;
        while (os_receive(&message)) {
            if (message.op == '-') {
                screen_close();
                active = 0;
            } else if (message.op == '+') {
                active = dirty = 1;
            } else if (active && message.op == 'T') {
                dirty |= browser_tap(message.x, message.y);
            } else if (active && message.op == 'D') {
                dirty |= browser_key('b');
            }
        }
        if (active && dirty && screen_open()) {
            struct surface back = screen_back();
            browser_draw(back.pixels, back.stride);
            if (screen_present()) {
                dirty = 0;
                mark("files_commit_ns", now_ns());
            }
        }
        os_wait(0, active && dirty ? 5 : -1);
    }
}
