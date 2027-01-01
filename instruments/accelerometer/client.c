/* Renderer side. Neither a DRM descriptor nor a KMS buffer leaves PID 1. */
#include "frame.h"
#include "screen.h"
#include "sys.h"

static struct frame *frame;

int screen_open(void)
{
    if (!frame)
        frame = os_map(FRAME_FD, sizeof(*frame), 0);
    return frame && __atomic_load_n(&frame->ready, __ATOMIC_ACQUIRE);
}

struct surface screen_back(void)
{
    return (struct surface){frame->pixels, 720};
}

int screen_submit(uint64_t sample_ns)
{
    return os_flip(os_generation(), sample_ns, FRAME_PIXELS);
}

int screen_clear_reading(void)
{
    return os_flip(os_generation(), 0, CLEAR_READING);
}

int screen_present(void)
{
    return screen_submit(0);
}
