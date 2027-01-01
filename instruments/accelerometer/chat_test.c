#include "chat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 720, HEIGHT = 1280, STRIDE = WIDTH+7 };
static unsigned frame[HEIGHT][STRIDE];

/* Host reference images for the guest's initial state and touch events. */
static void draw(const char *path)
{
    memset(frame, 0xcc, sizeof frame);
    chat_draw(frame[0], STRIDE);
    FILE *out = path ? fopen(path, "wb") : NULL;
    if (path)
        assert(out && fprintf(out, "P6\n720 1280\n255\n") > 0);
    for (unsigned y = 0; y < HEIGHT; ++y) {
        unsigned char row[WIDTH*3];
        for (unsigned x = 0; x < WIDTH; ++x) {
            unsigned color = frame[y][x];
            assert(color != 0xccccccccu);
            row[3*x] = color >> 16;
            row[3*x+1] = color >> 8;
            row[3*x+2] = color;
        }
        for (unsigned x = WIDTH; x < STRIDE; ++x)
            assert(frame[y][x] == 0xccccccccu);
        if (out)
            assert(fwrite(row, 1, sizeof row, out) == sizeof row);
    }
    if (out)
        assert(!fclose(out));
}

static void erase(void)
{
    while (chat_tap(666,1100))
        ;
    assert(!*chat_draft());
}

int main(void)
{
    chat_draw(NULL, STRIDE);
    frame[0][0] = 123;
    chat_draw(frame[0], WIDTH-1);
    assert(frame[0][0] == 123);
    assert(!chat_tap(720,900) && !chat_tap(36,1280) && !chat_tap(~0u,~0u));
    assert(!chat_tap(18,1000) && !chat_tap(702,1000));
    assert(!chat_tap(36,849) && !chat_tap(36,1250) && !chat_tap(666,1100));
    assert(!*chat_draft());
    draw("chat.ppm");
    assert(frame[165][44] == 0xb2d3fc);
    assert(chat_tap(432,1000));
    assert(!strcmp(chat_draft(),"h"));
    draw("chat-h.ppm");
    assert(frame[165][68] == 0xb2d3fc);
    assert(chat_tap(540,900));
    assert(!strcmp(chat_draft(),"hi"));
    draw("chat-hi.ppm");
    assert(frame[165][92] == 0xb2d3fc);
    assert(chat_tap(72,180) && chat_tap(666,1100));
    assert(!strcmp(chat_draft(),"i") && !chat_tap(666,1100));
    assert(chat_tap(54,1100) && chat_tap(432,1000));
    assert(!strcmp(chat_draft(),"Hi"));
    assert(chat_tap(660,180) && chat_tap(360,1200) && chat_tap(432,1000));
    assert(chat_tap(180,1200) && chat_tap(540,1200) && chat_tap(648,1200));
    assert(!strcmp(chat_draft(),"Hi h,.\n"));
    assert(chat_tap(72,1200) && chat_tap(36,900) && chat_tap(180,1100));
    draw(NULL);
    assert(chat_tap(54,1100) && chat_tap(684,900) && chat_tap(72,1200));
    assert(!strcmp(chat_draft(),"Hi h,.\n1?\\"));
    erase();

    for (unsigned i = 0; i < 26; ++i)
        assert(chat_tap(36,900));
    draw(NULL);
    assert(frame[211][44] == 0xb2d3fc);
    assert(chat_tap(648,1200));
    draw(NULL);
    assert(frame[211][44] == 0xb2d3fc); /* One wrap including newline. */
    assert(chat_tap(684,900) && chat_tap(48,215) && chat_tap(432,1000));
    assert(!strcmp(chat_draft()+26,"\nhp"));
    assert(chat_tap(480,215));
    erase();
    for (unsigned i = 0; i < CHAT_CAPACITY; ++i)
        assert(chat_tap(36,900));
    assert(strlen(chat_draft()) == CHAT_CAPACITY && !chat_tap(432,1000));
    draw(NULL);
    assert(frame[165+12*46][44+24*(CHAT_CAPACITY%26)] == 0xb2d3fc);
    assert(chat_tap(666,1100) && chat_tap(540,900));
    assert(strlen(chat_draft()) == CHAT_CAPACITY && chat_draft()[CHAT_CAPACITY-1] == 'i');
    erase();
    draw(NULL);
    assert(frame[165][44] == 0xb2d3fc);
    puts("FastChat draft, touch, case, symbols, cursor, wrap, capacity and stride OK");
    return 0;
}
