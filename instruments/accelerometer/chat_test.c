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

static void tap(unsigned x, unsigned y, const char *path)
{
    assert(chat_tap(x, y));
    draw(path);
}

static void type(unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        assert(chat_tap(36, 900));
}

static void conversations(void)
{
    assert(!*chat_draft() && !chat_tap(638,735));
    assert(!strcmp(chat_message(0), "When do we start?"));
    assert(chat_message(3) && !chat_message(4) && !chat_message(~0u));
    draw("chat.ppm");
    assert(frame[665][42] == 0xcdbdff);
    assert(frame[335][50] == 0xf3f4f6); /* first fixture reply */
    tap(432,1000,"chat-h.ppm");
    assert(!strcmp(chat_draft(),"h") && frame[665][66] == 0xcdbdff);
    tap(540,900,"chat-hi.ppm");
    assert(!strcmp(chat_draft(),"hi") && frame[665][90] == 0xcdbdff);
    assert(chat_tap(666,1100));
    tap(54,54,"chat-index.ppm");
    assert(frame[228][35] == 0x423958 && frame[348][35] == 0x222326);
    assert(!chat_tap(432,1000)); /* modal, even above a letter key */
    tap(180,380,"chat-second.ppm");
    assert(!*chat_draft() && !strcmp(chat_message(0),"How big is a frame?"));
    assert(!chat_tap(520,150) && !chat_tap(650,150));
    tap(54,54,"chat-second-index.ppm");
    assert(frame[228][35] == 0x222326 && frame[348][35] == 0x423958);
    tap(180,260,NULL);
    assert(!strcmp(chat_draft(),"h"));
    tap(638,735,"chat-sent.ppm");
    assert(frame[599][644] == 0xf3f4f6); /* local h, lower right */
    assert(!*chat_draft() && !strcmp(chat_message(4),"h") && !chat_message(5));
    assert(!chat_tap(638,735) && !chat_tap(650,150));
    tap(520,150,"chat-older.ppm");
    assert(frame[599][644] != 0xf3f4f6);
    assert(!chat_tap(520,150));
    tap(650,150,NULL);
    assert(!chat_tap(650,150));
    assert(chat_tap(520,150));
    tap(320,420,"chat-read.ppm");
    assert(!chat_tap(520,150) && !chat_tap(650,150));
    assert(!chat_tap(432,1000) && !*chat_draft());
    assert(frame[205][600] == 0x423958); /* first bubble visible */
    tap(150,1120,NULL);
    assert(frame[665][42] == 0xcdbdff);

    /* New chat, draft and cursor survive switching. Outside tap dismisses
     * the index without deleting text or firing the key underneath it. */
    tap(666,54,"chat-new.ppm");
    assert(!chat_message(0));
    assert(chat_tap(432,1000) && chat_tap(540,900) && chat_tap(64,678));
    assert(chat_tap(54,54) && chat_tap(666,1100));
    assert(!strcmp(chat_draft(),"hi"));
    assert(chat_tap(54,54) && chat_tap(180,260));
    assert(!*chat_draft() && !strcmp(chat_message(4),"h"));
    assert(chat_tap(54,54) && chat_tap(180,620));
    assert(chat_tap(666,1100) && !strcmp(chat_draft(),"i"));
    assert(chat_tap(480,678) && chat_tap(666,1100) && !chat_tap(666,1100));
    assert(chat_tap(360,1200) && chat_tap(648,1200));
    assert(!chat_tap(638,735) && !strcmp(chat_draft()," \n"));
    erase();
}

static void editor(void)
{
    assert(chat_tap(432,1000) && chat_tap(540,900));
    assert(chat_tap(64,678) && chat_tap(666,1100));
    assert(!strcmp(chat_draft(),"i") && !chat_tap(666,1100));
    assert(chat_tap(54,1100) && chat_tap(432,1000));
    assert(!strcmp(chat_draft(),"Hi"));
    assert(chat_tap(480,678) && chat_tap(360,1200) && chat_tap(432,1000));
    assert(chat_tap(180,1200) && chat_tap(540,1200) && chat_tap(648,1200));
    assert(!strcmp(chat_draft(),"Hi h,.\n"));
    assert(chat_tap(72,1200) && chat_tap(36,900) && chat_tap(180,1100));
    draw(NULL);
    assert(chat_tap(54,1100) && chat_tap(684,900) && chat_tap(72,1200));
    assert(!strcmp(chat_draft(),"Hi h,.\n1?\\"));
    erase();

    type(21);
    draw(NULL);
    assert(frame[701][42] == 0xcdbdff);
    tap(648,1200,NULL);
    assert(frame[701][42] == 0xcdbdff); /* One wrap including newline. */
    assert(chat_tap(684,900) && chat_tap(46,715) && chat_tap(432,1000));
    assert(!strcmp(chat_draft()+21,"\nhp"));
    assert(chat_tap(480,715));
    erase();
    type(CHAT_CAPACITY);
    assert(strlen(chat_draft()) == CHAT_CAPACITY && !chat_tap(432,1000));
    draw(NULL);
    assert(frame[665+2*36][42+24*(CHAT_CAPACITY%21)] == 0xcdbdff);
    assert(chat_tap(666,1100) && chat_tap(540,900));
    assert(strlen(chat_draft()) == CHAT_CAPACITY && chat_draft()[CHAT_CAPACITY-1] == 'i');
    erase();
    draw(NULL);
    assert(frame[665][42] == 0xcdbdff);
}

static void limits(void)
{
    type(CHAT_CAPACITY);
    tap(638,735,NULL);
    assert(strlen(chat_message(0)) == CHAT_CAPACITY && !*chat_draft());
    unsigned pages = 0;
    while (chat_tap(520,150)) {
        draw(NULL);
        assert(++pages < 10);
    }
    assert(pages == 9);
    tap(100,400,NULL);
    assert(!chat_tap(520,150));
    assert(chat_tap(650,150) && chat_tap(150,1120));
    type(CHAT_CAPACITY);
    tap(638,735,NULL);
    assert(!chat_tap(650,150) && strlen(chat_message(1)) == CHAT_CAPACITY);
    type(1);
    assert(!chat_tap(638,735) && !strcmp(chat_draft(),"q") && !chat_message(2));
    draw(NULL);

    assert(chat_tap(54,54) && chat_tap(140,150));
    assert(!chat_message(0) && !*chat_draft());
    for (unsigned i = 0; i < CHAT_SENDS; ++i) {
        type(1);
        assert(chat_tap(638,735) && !strcmp(chat_message(i),"q"));
    }
    type(1);
    assert(!chat_tap(638,735) && !strcmp(chat_draft(),"q") && !chat_message(CHAT_SENDS));
    for (unsigned i = 5; i < CHAT_LIMIT; ++i) {
        assert(chat_tap(666,54) && !*chat_draft());
        type(1);
    }
    assert(!chat_tap(666,54));
    tap(54,54,NULL);
    assert(!chat_tap(180,150));
    tap(180,1100,NULL);
    erase();
    assert(chat_tap(666,54) && !*chat_draft());
    assert(chat_tap(54,54) && chat_tap(180,620));
    assert(!strcmp(chat_draft(),"q") && strlen(chat_message(1)) == CHAT_CAPACITY);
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
    conversations();
    editor();
    limits();
    puts("FastChat drawer, drafts, editing, local Send, paging, limits and stride OK");
    return 0;
}
