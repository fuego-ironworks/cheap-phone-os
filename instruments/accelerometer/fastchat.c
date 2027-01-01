#include "chat.h"
#include "screen.h"
#include "sys.h"

__attribute__((noreturn)) void _start(void)
{
    mark("chat_ns", now_ns());
    mark("chat_pid", os_pid());
    int active = 0, dirty = 0;
    for (;;) {
        struct command message;
        while (os_receive(&message)) {
            if (message.op == '-')
                active = 0;
            else if (message.op == '+')
                active = dirty = 1;
            else if (active && message.op == 'T')
                dirty |= chat_tap(message.x, message.y);
        }
        if (active && dirty && screen_open()) {
            struct surface back = screen_back();
            chat_draw(back.pixels, back.stride);
            if (screen_present() == 1) {
                dirty = 0;
                mark("chat_commit_ns", now_ns());
            }
        }
        os_wait(0, active && dirty ? 5 : -1);
    }
}
