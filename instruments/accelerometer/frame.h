#ifndef CHEAP_PHONE_FRAME_H
#define CHEAP_PHONE_FRAME_H
#include <stdint.h>

/* One private mapping shared between PID 1 and a single renderer.
 * A request freezes the pixels until the matching reply. */
enum { FRAME_FD = 3, REQUEST_FD = 4, REPLY_FD = 5 };
struct frame {
    unsigned ready;
    unsigned pixels[720 * 1280];
};
struct request { uint64_t sample_ns; uint32_t generation, reserved; };
enum { FAILED = 0, COMMITTED = 1, SUPERSEDED = -1 };
#endif
