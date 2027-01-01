#ifndef CHEAP_PHONE_CHAT_H
#define CHEAP_PHONE_CHAT_H

/* Three built-in examples plus five local chats. A full history leaves
 * the draft intact. Nothing is queued for delivery or stored on disk. */
enum { CHAT_CAPACITY = 2048, CHAT_LIMIT = 8, CHAT_SENDS = 16, CHAT_HISTORY = 4096 };
const char *chat_draft(void);
const char *chat_message(unsigned index); /* active thread, oldest first, NULL at end */
int chat_tap(unsigned x, unsigned y);  /* 1 if a redraw is needed */
void chat_draw(unsigned *pixels, unsigned stride);  /* 720 x 1280 XRGB8888 */

#endif
