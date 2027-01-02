#include "live.h"
#include "instrument.h"
#include "screen.h"
#include "sys.h"

static int current(uint64_t timestamp, uint64_t now)
{
    return timestamp && timestamp <= now && now - timestamp < MAX_AGE_NS;
}

enum action update(struct live *state, const struct sample *sample)
{
    uint64_t now = now_ns();
    struct surface back = screen_back();
    if (sample && sample->format == FORMAT_ACC1 &&
        sample->boottime_ns > state->last_ns && current(sample->boottime_ns, now)) {
        unsigned candidate;
        int reuse = state->visible &&
            (back.pixels == state->painted[0] || back.pixels == state->painted[1]);
        int result = instrument_update(back.pixels, 720, 1280, back.stride,
            sample->micro[0] / 1000000.0f, sample->micro[1] / 1000000.0f,
            sample->micro[2] / 1000000.0f,
            reuse, state->visible ? &state->code : 0, &candidate);
        now = now_ns();
        if (result != REJECTED && current(sample->boottime_ns, now)) {
            int status = result == DRAWN ? screen_submit(sample->boottime_ns) : 1;
            if (status < 0) {
                now = now_ns();
                goto check_expiry;
            }
            if (!status) {
                state->visible = 0;
                return DISPLAY_FAILED;
            }
            if (result == DRAWN) {
                state->drawn_ns = now;
                state->painted[1] = state->visible ? state->painted[0] : 0;
                state->painted[0] = back.pixels;
            }
            state->code = candidate;
            state->visible = 1;
            state->last_ns = sample->boottime_ns;
            return result == DRAWN ? PRESENTED : RENEWED;
        }
    }
check_expiry:
    /* A stalled or faulty source cannot leave a frozen reading on screen. */
    if (state->visible && !current(state->last_ns, now)) {
        state->visible = 0;
        int status = screen_clear_reading();
        return status < 0 ? WAITING : status ? EXPIRED : DISPLAY_FAILED;
    }
    return WAITING;
}
