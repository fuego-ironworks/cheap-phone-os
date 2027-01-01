#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "home_draw.h"
#include "catalog.h"

enum { STRIDE = 733 };
static unsigned image[1280 * STRIDE];

static void check_page(unsigned page, const char *filename)
{
    home_draw(image, STRIDE, page);
    FILE *f = fopen(filename, "wb");
    assert(f);
    fprintf(f, "P6\n720 1280\n255\n");
    unsigned icon = 0, label = 0;
    for (unsigned y = 0; y < 1280; ++y) {
        for (unsigned x = 0; x < STRIDE; ++x) {
            unsigned c = image[y * STRIDE + x];
            if (x >= 720) {
                assert(c == 0);
                continue;
            }
            assert(c && (c >> 24) == 0xff);
            icon += y > 300 && y < 750 && c == home_colors[page][1];
            label += y > 750 && y < 860 && c != HOME_BG;
            for (int s = 16; s >= 0; s -= 8)
                fputc((c >> s) & 255, f);
        }
    }
    assert(icon > 10000 && label > 400);
    assert(!ferror(f) && fclose(f) == 0);
}

int main(void)
{
    assert(!strcmp(app_paths[ACCEL_PAGE], "/accelerometer"));
    assert(!strcmp(app_paths[FILES_PAGE], "/material-files"));
    assert(!strcmp(app_paths[CHAT_PAGE], "/fastchat"));
    home_draw(image, 719, ACCEL_PAGE);
    home_draw(image, STRIDE, APP_COUNT);
    assert(!image[0]);
    check_page(ACCEL_PAGE, "home.ppm");
    check_page(FILES_PAGE, "home-files.ppm");
    check_page(CHAT_PAGE, "home-chat.ppm");
    return 0;
}
