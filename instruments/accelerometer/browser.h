#ifndef CHEAP_PHONE_BROWSER_H
#define CHEAP_PHONE_BROWSER_H

/* One read-only view of a trusted, immutable directory tree. No mount,
 * traversal of links or background index. The caller owns the display. */
int browser_open(const char *root);
int browser_key(char key); /* j down, k up, o open, b back. 1 if changed. */
/* Tap a visible row to open it, or one of four footer controls.
 * Coordinates are display pixels. The caller debounces touch events. */
int browser_tap(unsigned x, unsigned y); /* 1 if changed */
void browser_draw(unsigned *pixels, unsigned stride); /* 720 x 1280 XRGB8888 */

#endif
