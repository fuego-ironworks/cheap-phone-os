#include "home_draw.h"
#include "catalog.h"

void home_draw(unsigned *pixels, unsigned stride, unsigned page)
{
    if (!pixels || stride < 720 || stride > 0xffffffffu / (1280 * 4) || page >= APP_COUNT)
        return;
    for (unsigned y = 0; y < 1280; ++y) {
        unsigned *row = pixels + y * stride;
        for (unsigned x = 0; x < 720; ++x)
            row[x] = HOME_BG;
    }
    /* The build has already rasterized each icon and its labels into runs.
     * Skip the empty space between them, including all row padding. */
    const struct home_run *run = home_pages[page];
    for (; run->length; ++run) {
        unsigned *dest = pixels + (run->y + HOME_ORIGIN) * stride + run->x;
        unsigned color = home_colors[page][run->color];
        for (unsigned x = 0; x < run->length; ++x)
            dest[x] = color;
    }
}
