#ifndef CHEAP_PHONE_TOUCH_H
#define CHEAP_PHONE_TOUCH_H

/* Poll both descriptors. The first is an identified evdev device. The
 * second watches for a better device even while a tablet works. Keep
 * a 10 ms timeout while disconnected, even without inotify or /dev/input. */
int touch_descriptor(void);
int touch_watch_descriptor(void);

/* Poll once. Return 0 or a completed gesture (L, R, U, D, T for tap).
 * On success x and y receive the release position in a 720 x 1280 view. */
int touch_next(unsigned *x, unsigned *y);

#endif
