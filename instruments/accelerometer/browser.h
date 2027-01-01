#ifndef CHEAP_PHONE_BROWSER_H
#define CHEAP_PHONE_BROWSER_H

/* Native Material Files subset. The caller supplies a public, immutable,
 * read-only, nodev volume at /Files, separate from private device storage.
 * A failed open clears the view. Retry once the mount is available. */
int browser_open(const char *root);
int browser_key(char key); /* j/k down/up, n/p next/previous, o open, b back. */
/* Tap a visible row to open it, a page control or one of four footer controls.
 * Coordinates are display pixels. The caller debounces touch events. */
int browser_tap(unsigned x, unsigned y); /* 1 if changed */
void browser_draw(unsigned *pixels, unsigned stride); /* 720 x 1280 XRGB8888 */

#endif
