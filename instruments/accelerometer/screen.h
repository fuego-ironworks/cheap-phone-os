#ifndef CHEAP_PHONE_SCREEN_H
#define CHEAP_PHONE_SCREEN_H
#include <stdint.h>

/* On Linux, PID 1 owns both KMS surfaces. A renderer gets one shared 720 x 1280
 * surface with stride in 32-bit pixels. Supply a complete image on every
 * submit. Repaint from scratch after loss of focus, clear or failure.
 * The pre-Linux replay instead draws into two alternating direct surfaces. */
struct surface {
    unsigned *pixels;
    unsigned stride;
};

int screen_open(void);
void screen_report(void);
/* A frame that lost focus or expired in transit returns -1. */
int screen_submit(uint64_t sample_ns);
int screen_clear_reading(void);
struct surface screen_back(void);
int screen_present(void);

#endif
