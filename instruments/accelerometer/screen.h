#ifndef CHEAP_PHONE_SCREEN_H
#define CHEAP_PHONE_SCREEN_H

/* Stage 0 owns the primary DRM node. No scanout until the first present.
 * Paint the entire 720 x 1280 XRGB8888 surface before each present. Stride
 * counts 32-bit pixels. Reacquire the surface after every present. A failed
 * present invalidates both surfaces and requires another screen_open().
 */
struct surface {
    unsigned *pixels;
    unsigned stride;
};

int screen_open(void);
void screen_close(void);
struct surface screen_back(void);
int screen_present(void);

#endif
