#ifndef CHEAP_PHONE_INSTRUMENT_H
#define CHEAP_PHONE_INSTRUMENT_H

/* One complete, calibrated sample (m/s², Android screen axes, gravity included).
 * The caller owns freshness, scanout and a writable, aligned portrait surface
 * of height * stride words. Stride counts pixels including any row padding.
 * Return 1 after rendering, or 0 without touching the destination on rejection.
 */
int instrument_draw(unsigned *pixels, unsigned width, unsigned height, unsigned stride,
                    float x, float y, float z);

/* Repeated compact readings advance freshness without repainting. Never
 * promote candidate to visible until screen_present has succeeded.
 * reuse_title requires a back buffer previously fully painted by this layout. */
enum { REJECTED, DRAWN, UNCHANGED };
int instrument_update(unsigned *pixels, unsigned width, unsigned height, unsigned stride,
                      float x, float y, float z, int reuse_title,
                      const unsigned *visible, unsigned *candidate);

#endif
