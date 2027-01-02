/* Exercise freshness and failed presentation on the host. Write reference
 * RGB scanouts for the independent QEMU screendump comparison. */
#include <assert.h>
#include <stdio.h>
#include "live.h"
#include "screen.h"
#include "sys.h"

static unsigned shared[1280 * 720], swaps, fail, blank;
static uint64_t time_ns, render_ns;
uint64_t now_ns(void)
{
    uint64_t now = time_ns;
    time_ns += render_ns;
    return now;
}
struct surface screen_back(void)
{
    return (struct surface){ shared, 720 };
}
int screen_present(void)
{
    if (fail)
        return 0;
    ++swaps;
    return 1;
}

int screen_clear_reading(void)
{
    blank = 1;
    return screen_present();
}

int screen_submit(uint64_t timestamp)
{
    assert(timestamp && timestamp <= time_ns);
    blank = 0;
    return screen_present();
}

static void capture(const char *name)
{
    FILE *file = fopen(name, "wb");
    assert(file);
    fprintf(file, "P6\n720 1280\n255\n");
    for (unsigned y = 0; y < 1280; y++) {
        for (unsigned x = 0; x < 720; x++) {
            unsigned c = blank ? 0xff181818 : shared[y * 720 + x];
            for (int shift = 16; shift >= 0; shift -= 8)
                fputc((c >> shift) & 255, file);
        }
    }
    assert(!ferror(file) && fclose(file) == 0);
}

int main(void)
{
    struct live state = {0};
    time_ns = 1000000000;
    struct sample s = {time_ns, {-8950801, -1893600, -3331200}, 0};
    assert(update(&state, NULL) == WAITING);
    assert(update(&state, &s) == WAITING);
    s.format = FORMAT_ACC1;
    s.boottime_ns = time_ns + 1;
    assert(update(&state, &s) == WAITING);
    s.boottime_ns = time_ns - MAX_AGE_NS;
    assert(update(&state, &s) == WAITING);
    s.boottime_ns = time_ns;
    render_ns = MAX_AGE_NS;
    assert(update(&state, &s) == WAITING);
    render_ns = 0;
    fail = 1;
    s.boottime_ns = time_ns;
    assert(update(&state, &s) == DISPLAY_FAILED && !state.visible && !swaps);
    assert(!state.drawn_ns);
    fail = 0;
    s.boottime_ns = ++time_ns;
    render_ns = 10;
    assert(update(&state, &s) == PRESENTED && state.visible && swaps == 1);
    uint64_t first_draw = s.boottime_ns + render_ns;
    assert(state.drawn_ns == first_draw);
    render_ns = 0;
    capture("a1.ppm");
    assert(update(&state, &s) == WAITING);
    --s.boottime_ns;
    assert(update(&state, &s) == WAITING);
    s.boottime_ns = ++time_ns;
    assert(update(&state, &s) == RENEWED && swaps == 1);
    assert(state.drawn_ns == first_draw);
    s = (struct sample){++time_ns, {0, 0, 9806650}, FORMAT_ACC1};
    assert(update(&state, &s) == PRESENTED && swaps == 2);
    capture("flat.ppm");
    time_ns += MAX_AGE_NS - 1;
    s = (struct sample){time_ns, {0, 0, 100000000}, FORMAT_ACC1};
    assert(update(&state, &s) == WAITING && swaps == 2);
    ++time_ns;
    assert(update(&state, NULL) == EXPIRED && !state.visible && swaps == 3);
    capture("expired.ppm");
    s = (struct sample){++time_ns, {9806650, 0, 0}, FORMAT_ACC1};
    assert(update(&state, &s) == PRESENTED && state.visible && swaps == 4);
    capture("tilted.ppm");
    puts("host: freshness, failed commit, duplicate, expiry and recovery PASS");
}
