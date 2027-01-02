#ifndef ACCEL_LIVE_H
#define ACCEL_LIVE_H
#include <stdint.h>

/* Local ARM little-endian ABI. Read one latest complete calibrated sample
 * with gravity, in millionths of m/s², timestamped at acquisition. */
struct sample {
    uint64_t boottime_ns;
    int32_t micro[3];
    uint32_t format;
};
_Static_assert(sizeof(struct sample) == 24, "sample ABI");

enum { MAX_AGE_NS = 100000000, FORMAT_ACC1 = 0x31434341 };
struct live {
    uint64_t last_ns;
    uint64_t drawn_ns; /* End of drawing for the last acknowledged pose. */
    unsigned code;
    int visible;
    /* The Linux renderer reuses one surface. The direct replay alternates two. */
    unsigned *painted[2];
};

enum action { WAITING, RENEWED, PRESENTED, EXPIRED, DISPLAY_FAILED };

enum action update(struct live *state, const struct sample *sample);
#endif
