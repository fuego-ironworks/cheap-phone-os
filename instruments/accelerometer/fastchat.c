#include "chat.h"
#include "screen.h"
#include "sys.h"

/* Sample only after the first edit has been acknowledged. Linux statm
 * reports approximate resident pages including the shared pixel mapping. */
static void record_resident_pages(void)
{
    int fd = os_open("/proc/self/statm", 0);
    if (fd < 0)
        return;
    char buf[64];
    long n = os_read(fd, buf, sizeof buf);
    os_close(fd);
    long i = 0;
    while (i < n && buf[i] != ' ')
        ++i;
    unsigned pages = 0;
    while (++i < n && buf[i] >= '0' && buf[i] <= '9')
        pages = pages*10 + buf[i]-'0';
    if (pages && i < n && buf[i] == ' ')
        mark("chat_resident_pages", pages);
}

__attribute__((noreturn)) void _start(void)
{
    mark("chat_ns", now_ns());
    mark("chat_pid", os_pid());
    int active = 0, dirty = 0, first_frame = 1, measured = 0;
    uint64_t tap = 0;
    for (;;) {
        struct command message;
        while (os_receive(&message)) {
            if (message.op == '-') {
                active = 0;
                tap = 0;
            } else if (message.op == '+') {
                active = dirty = 1;
            } else if (active && message.op == 'T') {
                uint64_t received = !measured && !tap ? now_ns() : 0;
                if (chat_tap(message.x, message.y)) {
                    dirty = 1;
                    if (received)
                        tap = received;
                }
            }
        }
        if (active && dirty && screen_open()) {
            struct surface back = screen_back();
            uint64_t start = first_frame || tap ? now_ns() : 0;
            chat_draw(back.pixels, back.stride);
            uint64_t end = first_frame || tap ? now_ns() : 0;
            if (screen_present() == 1) {
                uint64_t ack = now_ns();
                dirty = 0;
                /* Serial writes stay outside both measured intervals. */
                if (tap)
                    mark("chat_first_tap_ns", tap);
                if (first_frame || tap) {
                    mark("chat_draw_start_ns", start);
                    mark("chat_draw_end_ns", end);
                    first_frame = 0;
                }
                mark("chat_commit_ns", ack);
                if (tap) {
                    record_resident_pages();
                    measured = 1;
                    tap = 0;
                }
            }
        }
        os_wait(0, active && dirty ? 5 : -1);
    }
}
