#include <stdio.h>
#include <stdlib.h>
#include "platform.h"

void replay(void);

void fatal(void) { abort(); }
int publish(unsigned *pixels) { return pixels != NULL; }

void checkpoint(const char *phase, const unsigned *pixels)
{
    char path[64];
    snprintf(path, sizeof(path), "host-%s.ppm", phase);
    FILE *out = fopen(path, "wb");
    if (!out)
        fatal();
    fprintf(out, "P6\n720 1280\n255\n");
    for (unsigned i = 0; i < 720 * 1280; ++i)
        for (int shift = 16; shift >= 0; shift -= 8)
            fputc((pixels[i] >> shift) & 255, out);
    if (ferror(out) || fclose(out))
        fatal();
}

int main(void) { replay(); }
