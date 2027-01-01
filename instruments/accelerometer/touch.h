#ifndef CHEAP_PHONE_TOUCH_H
#define CHEAP_PHONE_TOUCH_H

/* Poll once. Return 0 or a completed gesture (L, R, U, D, T for tap).
 * On success x and y receive the release position in a 720 x 1280 view. */
int touch_descriptor(void);
int touch_next(unsigned *x, unsigned *y);

#endif
