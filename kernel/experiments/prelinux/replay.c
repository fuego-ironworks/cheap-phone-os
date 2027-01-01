/* Only this fixture supplies time and calibrated samples. Production drawing
 * and expiry live in instruments/accelerometer/{live,instrument}.c. */
#include "live.h"
#include "screen.h"
#include "sys.h"
#include "platform.h"

static unsigned buffers[2][720 * 1280];
static unsigned front, frames;
static uint64_t fixture_ns;

uint64_t now_ns(void) { return fixture_ns; }

struct surface screen_back(void)
{
    return (struct surface){buffers[front ^ 1], 720};
}

int screen_present(void)
{
    if (!publish(buffers[front ^ 1]))
        return 0;
    front ^= 1;
    ++frames;
    return 1;
}

int screen_clear_reading(void)
{
    struct surface back = screen_back();
    for (unsigned i = 0; i < 720 * 1280; ++i)
        back.pixels[i] = 0xff181818;
    return screen_present();
}

int screen_submit(uint64_t timestamp)
{
    if (!timestamp || timestamp > now_ns() || now_ns() - timestamp >= MAX_AGE_NS)
        return -1;
    return screen_present();
}

static void verify(int condition)
{
    if (!condition)
        fatal();
}

void replay(void)
{
    struct live state = {0};
    fixture_ns = 1000000000;
    /* Both direct buffers need their own first complete paint.
     * Only the initial blank is visible until a valid sample arrives. */
    for (unsigned i = 0; i < 720 * 1280; ++i)
        buffers[0][i] = 0xff181818;
    verify(publish(buffers[0]));

    struct sample record = {fixture_ns, {-8950801, -1893600, -3331200}, 0};
    verify(update(&state, 0) == WAITING);
    verify(update(&state, &record) == WAITING);
    record.format = FORMAT_ACC1;
    record.boottime_ns = fixture_ns + 1;
    verify(update(&state, &record) == WAITING);
    record.boottime_ns = fixture_ns - MAX_AGE_NS;
    verify(update(&state, &record) == WAITING && frames == 0 && !state.visible);
    checkpoint("missing", buffers[front]);

    record.boottime_ns = fixture_ns;
    verify(update(&state, &record) == PRESENTED && frames == 1 && state.visible);
    verify(update(&state, &record) == WAITING);
    record.boottime_ns = ++fixture_ns;
    verify(update(&state, &record) == RENEWED && frames == 1);
    checkpoint("a1", buffers[front]);

    record = (struct sample){++fixture_ns, {0, 0, 9806650}, FORMAT_ACC1};
    verify(update(&state, &record) == PRESENTED && frames == 2);
    checkpoint("flat", buffers[front]);

    fixture_ns += MAX_AGE_NS - 1;
    verify(update(&state, 0) == WAITING && state.visible && frames == 2);
    ++fixture_ns;
    verify(update(&state, 0) == EXPIRED && frames == 3 && !state.visible);
    checkpoint("expired", buffers[front]);

    record = (struct sample){++fixture_ns, {9806650, 0, 0}, FORMAT_ACC1};
    verify(update(&state, &record) == PRESENTED && frames == 4 && state.visible);
    checkpoint("tilted", buffers[front]);
    /* No Linux image is present. Quiesce here without leaving a stale value. */
    fixture_ns += MAX_AGE_NS;
    verify(update(&state, 0) == EXPIRED && frames == 5 && !state.visible);
    checkpoint("stopped", buffers[front]);
}
