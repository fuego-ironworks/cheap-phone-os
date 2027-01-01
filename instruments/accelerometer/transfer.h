#ifndef CHEAP_PHONE_TRANSFER_H
#define CHEAP_PHONE_TRANSFER_H
#include "screen.h"

/* The pinned layout in prepare.py repaints three complete reading rows.
 * Only use bands when this particular destination already holds the same
 * static image. Copy every dynamic row, even if the last frame looked alike. */
static inline unsigned transfer_pixels(struct surface dst, const unsigned *src, int bands)
{
    unsigned bytes = 0;
    for (unsigned i = 0; i < (bands ? 3u : 1u); ++i) {
        unsigned start = bands ? 512 + i * 256 : 0;
        unsigned end = start + (bands ? 114 : 1280);
        for (unsigned y = start; y < end; ++y)
            for (unsigned x = 0; x < 720; ++x)
                dst.pixels[y*dst.stride+x] = src[y*720+x];
        bytes += (end - start) * 720 * sizeof(*src);
    }
    return bytes;
}
#endif
