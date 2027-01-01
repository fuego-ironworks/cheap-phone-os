/* Host-only. Cache the exact masks used by the pinned 720x1280 layout.
 * The original draw_glyph still computes coverage for any cache miss. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "font.inc"

static void emit_masks(int scale, const char *characters)
{
    for (; *characters; ++characters) {
        const uint8_t *rows = glyph_rows(*characters);
        printf("    if (scale == %d && character == '%c') {\n", scale, *characters);
        puts("        static const uint8_t mask[] = {");
        for (int y = 0; y < 7 * scale; ++y) {
            for (int x = 0; x < 5 * scale; ++x)
                printf("%u,", (unsigned)glyph_pixel_coverage(rows, x, y, scale));
            putchar('\n');
        }
        puts("        };\n        return mask;\n    }");
    }
}

int main(void)
{
    puts("static const uint8_t *cached_glyph_mask(char character, int32_t scale)\n{");
    emit_masks(5, "1234567/");
    emit_masks(6, "therainsdyoupm/");
    emit_masks(7, "SPRING");
    emit_masks(10, "+-0123456789XYZ");
    puts("    return NULL;\n}");
    return fflush(stdout) || ferror(stdout);
}
