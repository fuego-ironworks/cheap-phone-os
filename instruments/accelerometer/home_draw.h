#ifndef CHEAP_PHONE_HOME_DRAW_H
#define CHEAP_PHONE_HOME_DRAW_H

/* Paint one Home page in a 720 x 1280 XRGB8888 surface. Stride is in pixels. */
void home_draw(unsigned *pixels, unsigned stride, unsigned page);

#endif
