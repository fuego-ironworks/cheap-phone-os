#ifndef CHEAP_PHONE_CHAT_H
#define CHEAP_PHONE_CHAT_H

/* One unsent draft, retained while hidden and lost on process exit.
 * No filesystem, network, Android widgets or keyboard service. */
enum { CHAT_CAPACITY = 2048 };
const char *chat_draft(void);
int chat_tap(unsigned x, unsigned y);  /* 1 if a redraw is needed */
void chat_draw(unsigned *pixels, unsigned stride);  /* 720 x 1280 XRGB8888 */

#endif
