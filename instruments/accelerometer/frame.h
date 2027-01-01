#ifndef CHEAP_PHONE_FRAME_H
#define CHEAP_PHONE_FRAME_H
#include <stdint.h>

/* One private mapping shared between PID 1 and a single renderer.
 * A request freezes the pixels until the matching reply. */
enum { FRAME_FD = 3, REQUEST_FD = 4, REPLY_FD = 5 };
struct frame {
    /* A page-aligned prefix can be discarded without touching readiness. */
    unsigned pixels[720 * 1280];
    unsigned ready;
};
enum { KEEP_PIXELS, RELEASE_NOW, RELEASE_IDLE };
enum { FRAME_PIXELS, CLEAR_READING };
struct request { uint64_t sample_ns; uint32_t generation, operation; };
_Static_assert(sizeof(struct request) == 16, "frame request ABI");
enum { FAILED = 0, COMMITTED = 1, SUPERSEDED = -1 };
#endif
