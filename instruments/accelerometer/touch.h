#ifndef CHEAP_PHONE_TOUCH_H
#define CHEAP_PHONE_TOUCH_H

/* Only the first descriptor signifies an identified evdev device.
 * Poll the second for input or device arrival. While disconnected keep
 * a 10 ms timeout, even if inotify or /dev/input is unavailable. */
int touch_descriptor(void);
int touch_wait_descriptor(void);

/* Poll once. Return 0 or a completed gesture (L, R, U, D, T for tap).
 * On success x and y receive the release position in a 720 x 1280 view. */
int touch_next(unsigned *x, unsigned *y);

#endif
