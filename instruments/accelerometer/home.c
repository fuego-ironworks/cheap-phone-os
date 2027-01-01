#include "home_draw.h"
#include "screen.h"
#include "sys.h"

__attribute__((noreturn)) void _start(void)
{
    mark("home_ns", now_ns());
    unsigned page = 0;
    int dirty = 0;
    for (;;) {
        struct command message;
        while (os_receive(&message)) {
            if (message.op == '-') {
                screen_close();
                dirty = 0;
            } else if (message.op == '+') {
                page = message.x;
                dirty = 1;
            }
        }
        if (dirty && screen_open()) {
            struct surface back = screen_back();
            home_draw(back.pixels, back.stride, page);
            if (screen_present()) {
                dirty = 0;
                mark("home_commit_ns", now_ns());
            }
        }
        os_wait(0, dirty ? 5 : -1);
    }
}
