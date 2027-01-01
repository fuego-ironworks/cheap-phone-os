#include "chat.h"
#include "glyph.h"

enum { WIDTH = 720, HEIGHT = 1280, X = 48, Y = 160, COLS = 26, ROWS = 13,
       CELL = 24, LINE = 46, KEYS = 850, ROW = 100, UNIT = 36 };
static char draft[CHAT_CAPACITY + 1];
static unsigned length, cursor, top, shift, symbols;

const char *chat_draft(void)
{
    return draft;
}

/* Adjacent half-key boundaries determine both drawing and hit testing.
 * A letter shift lasts for one key. Symbol pages stay until switched. */
enum { SHIFT = 1, MODE = 2 };
struct key { char code; unsigned units; };

static struct key key_at(unsigned row, unsigned unit)
{
    static const char *const layout[4][3] = {
        {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
        {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
        {"1234567890", "@#$%&-+()", "!?'\":;/"},
        {"`~^*_=<>|\\", "[]{}#%+()", "!?'\":;/"}
    };
    if (row == 3) {
        if (unit < 4) return (struct key){ MODE, 4 };
        if (unit < 6) return (struct key){ ',', 2 };
        if (unit < 14) return (struct key){ ' ', 8 };
        if (unit < 16) return (struct key){ '.', 2 };
        return (struct key){ '\n', 4 };
    }
    if (row == 2) {
        if (unit < 3) return (struct key){ SHIFT, 3 };
        if (unit >= 17) return (struct key){ '\b', 3 };
        unit -= 3;
    } else if (row == 1) {
        if (unit == 0 || unit == 19) return (struct key){ 0, 1 };
        --unit;
    }
    return (struct key){ layout[symbols*2+shift][row][unit/2], 2 };
}

struct position { unsigned row, column; };

/* An explicit newline after the last column consumes the wrap. */
static void advance(struct position *p, unsigned i)
{
    if (draft[i] == '\n' || (++p->column == COLS && draft[i+1] != '\n')) {
        p->column = 0;
        ++p->row;
    }
}

static void reveal(void)
{
    struct position p = {0, 0};
    for (unsigned i = 0; i < cursor; ++i)
        advance(&p, i);
    if (p.row < top)
        top = p.row;
    if (p.row >= top + ROWS)
        top = p.row + 1 - ROWS;
}

static int place_cursor(unsigned x, unsigned y)
{
    unsigned row = top + (y - Y)/LINE;
    unsigned column = x < X ? 0 : (x - X + CELL/2)/CELL;
    struct position p = {0, 0};
    unsigned i = 0;
    while (i < length && (p.row < row || (p.row == row && p.column < column))) {
        if (p.row == row && draft[i] == '\n')
            break;
        advance(&p, i);
        ++i;
    }
    if (cursor == i)
        return 0;
    cursor = i;
    /* Let the user reach more text by tapping the top or bottom line. */
    if (p.row == top && top)
        --top;
    else if (p.row == top + ROWS - 1 && i < length)
        ++top;
    reveal();
    return 1;
}

int chat_tap(unsigned x, unsigned y)
{
    if (x >= WIDTH || y >= HEIGHT)
        return 0;
    if (y >= Y && y < Y + ROWS*LINE)
        return place_cursor(x, y);
    if (y < KEYS || y >= KEYS + ROW*4)
        return 0;
    char key = key_at((y-KEYS)/ROW, x/UNIT).code;
    if (!key)
        return 0;
    if (key == SHIFT) {
        shift ^= 1;
    } else if (key == MODE) {
        symbols ^= 1;
        shift = 0;
    } else if (key == '\b') {
        if (!cursor)
            return 0;
        --cursor;
        for (unsigned i = cursor; i < length; ++i)
            draft[i] = draft[i+1];
        --length;
        reveal();
    } else {
        if (length == CHAT_CAPACITY)
            return 0;
        for (unsigned i = length; i > cursor; --i)
            draft[i] = draft[i-1];
        draft[cursor++] = key;
        draft[++length] = 0;
        if (!symbols)
            shift = 0;
        reveal();
    }
    return 1;
}

enum { BG = 0x191a1c, TEXT = 0xf3f4f6, MUTED = 0xb4b8c1, DIVIDER = 0x36383d,
       BOARD = 0x222326, CAP = 0x393b40, SPECIAL = 0x515661, ACCENT = 0xb2d3fc };

static unsigned *screen, pitch;

static void box(unsigned x, unsigned y, unsigned w, unsigned h, unsigned color)
{
    for (unsigned row = 0; row < h; ++row) {
        unsigned *p = screen + (y+row)*pitch + x;
        for (unsigned col = 0; col < w; ++col)
            p[col] = color;
    }
}

static void letter(unsigned x, unsigned y, char c, unsigned scale, unsigned color)
{
    for (unsigned col = 0; col < 5; ++col)
        for (unsigned row = 0; row < 7; ++row)
            if ((glyph[(unsigned)c-32][col] >> row) & 1)
                box(x+col*scale, y+row*scale, scale, scale, color);
}

static void label(unsigned x, unsigned y, const char *s, unsigned scale, unsigned color)
{
    while (*s) {
        letter(x, y, *s++, scale, color);
        x += 6*scale;
    }
}

static void draw_key(unsigned x, unsigned y, struct key key)
{
    unsigned w = key.units * UNIT;
    char c = key.code;
    unsigned fill = c == SHIFT && shift ? ACCENT : c < ' ' ? SPECIAL : CAP;
    unsigned ink = fill == ACCENT ? BG : TEXT;
    for (unsigned i = 0; i < 86; ++i) {
        unsigned edge = i < 43 ? i : 85-i;
        unsigned gap = 4 + (edge < 14 ? (14-edge)*(14-edge)/19 : 0);
        box(x+gap, y+7+i, w-gap*2, 1, fill);
    }
    unsigned cx = x+w/2, cy = y+ROW/2;
    if (c == '\b') {
        box(cx-9, cy-14, 29, 28, ink);
        for (unsigned n = 0; n < 14; ++n)
            box(cx-23+n, cy-n-1, 14-n, 2*n+2, ink);
        letter(cx-4, cy-10, 'x', 3, fill);
    } else if (c == SHIFT && !symbols) {
        for (unsigned n = 0; n < 18; ++n)
            box(cx-n, cy-16+n, n*2+1, 1, ink);
        box(cx-8, cy+2, 16, 13, ink);
    } else if (c == '\n') {
        box(cx+16, cy-13, 5, 19, ink);
        box(cx-10, cy+1, 26, 5, ink);
        for (unsigned n = 0; n < 12; ++n)
            box(cx-21+n, cy+3-n, 1, n*2+1, ink);
    } else if (c == MODE || c == SHIFT || c == ' ') {
        const char *name = c == ' ' ? "space" : c == MODE ? (symbols ? "ABC" : "123")
                                                        : (shift ? "123" : "#+=");
        label(cx-(c == ' ' ? 44 : 26), cy-10, name, 3, ink);
    } else {
        letter(cx-10, cy-14, c, 4, ink);
    }
}

void chat_draw(unsigned *pixels, unsigned stride)
{
    if (!pixels || stride < WIDTH)
        return;
    screen = pixels;
    pitch = stride;
    box(0, 0, WIDTH, KEYS-10, BG);
    label(40, 42, "FastChat", 6, TEXT);
    label(450, 54, "Unsaved draft", 3, MUTED);
    box(32, 124, 656, 2, DIVIDER);
    if (!length)
        label(X+8, Y+8, "Type a message", 4, MUTED);
    struct position p = {0, 0};
    for (unsigned i = 0; i <= length && p.row < top + ROWS; ++i) {
        if (p.row >= top) {
            unsigned x = X + p.column*CELL, y = Y + (p.row-top)*LINE;
            if (i == cursor)
                box(x-4, y+3, 3, 38, ACCENT);
            if (i < length && draft[i] != '\n')
                letter(x, y+8, draft[i], 4, TEXT);
        }
        if (i < length)
            advance(&p, i);
    }
    label(40, 790, "Swipe up for Home", 3, MUTED);
    char count[6];
    unsigned start = sizeof count-1, n = length;
    count[start] = 0;
    do {
        count[--start] = '0' + n%10;
        n /= 10;
    } while (n);
    unsigned color = length == CHAT_CAPACITY ? 0xffbbbb : MUTED;
    label(590-(sizeof count-1-start)*18, 790, count+start, 3, color);
    label(590, 790, "/2048", 3, color);
    box(0, KEYS-10, WIDTH, HEIGHT-KEYS+10, BOARD);
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned unit = 0; unit < WIDTH/UNIT;) {
            struct key key = key_at(row, unit);
            if (key.code)
                draw_key(unit*UNIT, KEYS+row*ROW, key);
            unit += key.units;
        }
    }
}
