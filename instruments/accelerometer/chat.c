#include "chat.h"
#include "glyph.h"

/* Portrait display. The left drawer is modal so it never steals text width
 * or lets a tap through to the keyboard. Swipe up still belongs to PID 1. */
enum { WIDTH = 720, HEIGHT = 1280, HEADER = 108, NAV = 198, OLDER = 464, NEWER = 584,
       DRAWER = 592, LIST = 200, ITEM = 120, HISTORY_Y = 202, LINES = 10, STEP = 42,
       COMPOSER = 646, X = 46, Y = 660, COLS = 21, ROWS = 3, CELL = 24, LINE = 36,
       SEND = 566, KEYS = 850, ROW = 100, UNIT = 36 };

struct example {
    const char *title;
    unsigned count;
    const char *turns[4]; /* alternating user and FastChat */
};

static const struct example examples[] = {
    { "A1 startup", 4, {
        "When do we start?",
        "At power on.",
        "What counts as ready?",
        "Type a letter. Stop when it appears on screen."
    }},
    { "Display memory", 2, {
        "How big is a frame?",
        "720 x 1280 pixels at four bytes each take 3,686,400 bytes.\n\nTwo need 7,372,800 bytes before row padding."
    }},
    { "Touch keyboard", 2, {
        "Can I switch chats mid-sentence?",
        "Yes. Open the menu on the left. Your draft and cursor stay with the chat.\n\nClosing FastChat clears them."
    }}
};
enum { EXAMPLES = sizeof examples / sizeof examples[0] };
_Static_assert(EXAMPLES < (int)CHAT_LIMIT && LIST + CHAT_LIMIT*ITEM <= HEIGHT, "drawer");

struct editor {
    char text[CHAT_CAPACITY + 1];
    unsigned length, cursor, top;
};
struct conversation {
    struct editor draft;
    unsigned sent, used, above_bottom, reading;
    unsigned short offset[CHAT_SENDS];
    char history[CHAT_HISTORY + CHAT_SENDS];
};
static struct conversation chats[CHAT_LIMIT];
static unsigned count = EXAMPLES, selected, drawer, shift, symbols;

static unsigned composer_y(void)
{
    return COMPOSER + (chats[selected].reading ? LINES*STEP : 0);
}

static int visible_lines(void)
{
    return chats[selected].reading ? 2*LINES : LINES;
}

const char *chat_draft(void)
{
    return chats[selected].draft.text;
}

static unsigned fixed_turns(unsigned i)
{
    return i < EXAMPLES ? examples[i].count : 0;
}

const char *chat_message(unsigned index)
{
    unsigned fixed = fixed_turns(selected);
    if (index < fixed)
        return examples[selected].turns[index];
    const struct conversation *c = &chats[selected];
    index -= fixed;
    return index < c->sent ? c->history + c->offset[index] : 0;
}

static const char *title(unsigned i)
{
    if (i < EXAMPLES)
        return examples[i].title;
    return chats[i].sent ? chats[i].history : "New chat";
}

/* One byte per terminator is reserved separately from the text budget. */
static int full(const struct conversation *c)
{
    unsigned remaining = CHAT_HISTORY - (c->used - c->sent);
    return c->sent == CHAT_SENDS || !remaining || c->draft.length > remaining;
}

static int can_send(const struct conversation *c)
{
    if (!full(c))
        for (unsigned i = 0; i < c->draft.length; ++i)
            if (c->draft.text[i] > ' ')
                return 1;
    return 0;
}

static int append_local(struct conversation *c)
{
    if (!can_send(c))
        return 0;
    c->offset[c->sent++] = c->used;
    for (unsigned i = 0; i <= c->draft.length; ++i)
        c->history[c->used++] = c->draft.text[i];
    c->draft.text[0] = 0;
    c->draft.length = c->draft.cursor = c->draft.top = c->above_bottom = 0;
    shift = symbols = 0;
    return 1;
}

/* Wrap on a word boundary when possible. Hard-wrap long tokens. Newline
 * consumes an exact-width wrap. Preserve empty and indented lines. */
struct line { unsigned length; const char *next; };

static struct line wrap(const char *s, unsigned width)
{
    unsigned n = 0, space = 0;
    while (n < width && s[n] && s[n] != '\n') {
        if (s[n] == ' ')
            space = n;
        ++n;
    }
    if (!s[n])
        return (struct line){n, 0};
    if (s[n] == '\n' || s[n] == ' ')
        return (struct line){n, s+n+1};
    if (space)
        return (struct line){space, s+space+1};
    return (struct line){n, s+n};
}

/* One blank line between messages and a byline on fixture replies.
 * Count and paint use identical wrapping, without allocating line arrays. */
static unsigned transcript(int first);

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

static void advance(struct position *p, const char *s)
{
    if (*s == '\n' || (++p->column == COLS && s[1] != '\n')) {
        p->column = 0;
        ++p->row;
    }
}

static void reveal(struct editor *d)
{
    struct position p = {0, 0};
    for (unsigned i = 0; i < d->cursor; ++i)
        advance(&p, d->text+i);
    if (p.row < d->top)
        d->top = p.row;
    if (p.row >= d->top + ROWS)
        d->top = p.row + 1 - ROWS;
}

static int place_cursor(struct editor *d, unsigned x, unsigned y)
{
    unsigned row = d->top + (y-Y)/LINE;
    unsigned column = x < X ? 0 : (x-X+CELL/2)/CELL;
    struct position p = {0, 0};
    unsigned i = 0;
    while (i < d->length && (p.row < row || (p.row == row && p.column < column))) {
        if (p.row == row && d->text[i] == '\n')
            break;
        advance(&p, d->text+i);
        ++i;
    }
    unsigned old = d->cursor, top = d->top;
    d->cursor = i;
    if (p.row == d->top && d->top)
        --d->top;
    else if (p.row == d->top + ROWS - 1 && i < d->length)
        ++d->top;
    reveal(d);
    return old != i || top != d->top;
}

static int edit(struct editor *d, char key)
{
    if (!key)
        return 0;
    if (key == SHIFT)
        shift ^= 1;
    else if (key == MODE) {
        symbols ^= 1;
        shift = 0;
    } else if (key == '\b') {
        if (!d->cursor)
            return 0;
        --d->cursor;
        for (unsigned i = d->cursor; i < d->length; ++i)
            d->text[i] = d->text[i+1];
        --d->length;
        reveal(d);
    } else {
        if (d->length == CHAT_CAPACITY)
            return 0;
        for (unsigned i = d->length; i > d->cursor; --i)
            d->text[i] = d->text[i-1];
        d->text[d->cursor++] = key;
        d->text[++d->length] = 0;
        if (!symbols)
            shift = 0;
        reveal(d);
    }
    return 1;
}

static unsigned available_chat(void)
{
    for (unsigned i = EXAMPLES; i < count; ++i)
        if (!chats[i].sent && !chats[i].draft.length)
            return i;
    return count;
}

static int choose(unsigned i)
{
    if (i >= CHAT_LIMIT)
        return 0;
    if (i == count)
        ++count;
    if (selected != i)
        shift = symbols = 0;
    selected = i;
    drawer = 0;
    return 1;
}

int chat_tap(unsigned x, unsigned y)
{
    if (x >= WIDTH || y >= HEIGHT)
        return 0;
    if (drawer) {
        if (x >= DRAWER || (y < HEADER && x >= DRAWER-HEADER)) {
            drawer = 0;
            return 1;
        }
        if (y >= HEADER && y < LIST)
            return choose(available_chat());
        if (y >= LIST && y < LIST + count*ITEM)
            return choose((y-LIST)/ITEM);
        return 0;
    }
    if (y < HEADER) {
        if (x < HEADER) {
            drawer = 1;
            return 1;
        }
        return x >= WIDTH-HEADER && choose(available_chat());
    }
    struct conversation *c = &chats[selected];
    if (y < NAV && x >= OLDER && x < NEWER+120) {
        unsigned limit = transcript(-1);
        unsigned old = c->above_bottom, page = visible_lines()-1;
        if (x < NEWER)
            c->above_bottom = old + page > limit ? limit : old + page;
        else
            c->above_bottom = old > page ? old - page : 0;
        return old != c->above_bottom;
    }
    if (y >= NAV && y < COMPOSER && !c->reading && chat_message(0)) {
        c->reading = 1;
        unsigned limit = transcript(-1);
        if (c->above_bottom > limit)
            c->above_bottom = limit;
        return 1;
    }
    if (x >= SEND && x < WIDTH-16 && y >= composer_y() && y < composer_y()+136)
        return append_local(c);
    if (c->reading) {
        if (x >= SEND || y < composer_y() || y >= composer_y()+136)
            return 0;
        c->reading = 0;
        return 1;
    }
    if (x < SEND && y >= Y && y < Y + ROWS*LINE)
        return place_cursor(&c->draft, x, y);
    if (y < KEYS || y >= KEYS + ROW*4)
        return 0;
    return edit(&c->draft, key_at((y-KEYS)/ROW, x/UNIT).code);
}

enum { BG = 0x191a1c, TEXT = 0xf3f4f6, MUTED = 0xb9bbc4, DIVIDER = 0x37383f,
       BOARD = 0x222326, CAP = 0x393b40, SPECIAL = 0x515661, ACCENT = 0xcdbdff,
       SURFACE = 0x2a2b30, HIGHLIGHT = 0x423958, SUBTLE = 0x77757f, WARN = 0xffb4ab };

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

static void rounded(unsigned x, unsigned y, unsigned w, unsigned h, unsigned radius, unsigned color)
{
    /* Symmetric quarter circles using integer pixel coordinates. */
    unsigned inset = radius;
    for (unsigned i = 0; i < radius; ++i) {
        unsigned dy = radius-1-i;
        while (inset && (radius-inset+1)*(radius-inset+1) + dy*dy <= radius*radius)
            --inset;
        box(x+inset, y+i, w-2*inset, 1, color);
        box(x+inset, y+h-1-i, w-2*inset, 1, color);
    }
    box(x, y+radius, w, h-2*radius, color);
}

static void excerpt(unsigned x, unsigned y, const char *s, unsigned cols,
                    unsigned scale, unsigned color)
{
    while (*s && *s <= ' ')
        ++s;
    for (unsigned i = 0; i < cols && *s; ++i, ++s) {
        char ch = *s == '\n' ? ' ' : *s;
        if (i+3 == cols && s[1] && s[2] && s[3]) {
            label(x, y, "...", scale, color);
            return;
        }
        letter(x, y, ch, scale, color);
        x += 6*scale;
    }
}

/* first = -1 counts only. A page starts on a complete text line, including
 * when a single message spans many pages. No partial glyphs at the edges. */
static unsigned transcript(int first)
{
    int row = 0, lines = visible_lines();
    for (unsigned i = 0; ; ++i) {
        const char *s = chat_message(i);
        if (!s)
            break;
        if (i)
            ++row;
        int reply = i < fixed_turns(selected) && i%2;
        if (reply) {
            if (first >= 0 && row >= first && row < first+lines) {
                unsigned y = HISTORY_Y + (row-first)*STEP;
                label(40, y+7, "FastChat", 3, ACCENT);
            }
            ++row;
        }
        unsigned cols = reply ? 26 : 23, longest = 0;
        int begin = row;
        for (const char *p = s; p; ) {
            struct line line = wrap(p, cols);
            if (line.length > longest)
                longest = line.length;
            ++row;
            p = line.next;
        }
        if (first < 0 || row <= first || begin >= first+lines)
            continue;
        unsigned x = 40;
        if (!reply) {
            unsigned w = longest*24 + 48;
            unsigned y = begin > first ? (begin-first)*STEP : 0;
            unsigned end = row < first+lines ? (row-first)*STEP : lines*STEP;
            x = WIDTH-32-w+24;
            rounded(x-24, HISTORY_Y+y-10, w, end-y+20, 24, HIGHLIGHT);
        }
        for (; begin < row && begin < first+lines; ++begin) {
            struct line line = wrap(s, cols);
            if (begin >= first)
                for (unsigned j = 0; j < line.length; ++j)
                    letter(x+j*24, HISTORY_Y+(begin-first)*STEP+7, s[j], 4, TEXT);
            s = line.next;
        }
    }
    return row > lines ? row-lines : 0;
}

static void plus(unsigned x, unsigned y, unsigned color)
{
    box(x-17, y-2, 35, 5, color);
    box(x-2, y-17, 5, 35, color);
}

static void page_button(unsigned x, int up, int enabled)
{
    rounded(x+8, HEADER+6, 104, 62, 31, enabled ? CAP : BOARD);
    for (unsigned i = 0; i < 17; ++i) {
        unsigned y = up ? HEADER+27+i : HEADER+43-i;
        box(x+57-i, y, 6, 5, enabled ? TEXT : SUBTLE);
        box(x+57+i, y, 6, 5, enabled ? TEXT : SUBTLE);
    }
}

static void draw_thread(const struct conversation *c)
{
    for (unsigned i = 0; i < 3; ++i)
        box(32, 38+i*14, i == 1 ? 32 : 44, 5, TEXT);
    label(110, 37, "FastChat", 5, TEXT);
    rounded(388, 26, 218, 56, 28, SURFACE);
    label(408, 44, "Local only", 3, MUTED);
    plus(666, 54, available_chat() < CHAT_LIMIT ? ACCENT : SUBTLE);
    box(24, HEADER-6, WIDTH-48, 2, DIVIDER);
    excerpt(40, HEADER+24, title(selected), 17, 4, TEXT);
    unsigned limit = transcript(-1);
    page_button(OLDER, 1, c->above_bottom < limit);
    page_button(NEWER, 0, c->above_bottom != 0);
    if (!chat_message(0)) {
        label(192, 358, "New chat", 7, TEXT);
        label(108, 440, "Messages stay in memory only", 3, MUTED);
    } else {
        transcript(limit - c->above_bottom);
    }
}

static void draw_composer(const struct conversation *c)
{
    const struct editor *d = &c->draft;
    unsigned panel = composer_y(), start_y = panel + Y-COMPOSER;
    rounded(20, panel, WIDTH-40, 136, 42, SURFACE);
    if (!d->length)
        label(X+8, start_y+4, "Message", 4, MUTED);
    struct position p = {0, 0};
    for (unsigned i = 0; i <= d->length && p.row < d->top+ROWS; ++i) {
        if (p.row >= d->top) {
            unsigned x = X + p.column*CELL, y = start_y + (p.row-d->top)*LINE;
            if (i == d->cursor && !c->reading)
                box(x-4, y+1, 3, 34, ACCENT);
            if (i < d->length && d->text[i] != '\n')
                letter(x, y+4, d->text[i], 4, TEXT);
        }
        if (i < d->length)
            advance(&p, d->text+i);
    }
    int enabled = can_send(c);
    rounded(SEND+4, panel+23, 114, 90, 45, enabled ? ACCENT : CAP);
    label(SEND+26, panel+58, "Send", 3, enabled ? BG : MUTED);
    int blocked = full(c);
    unsigned footer = panel+156;
    label(40, footer, blocked ? "History full" : c->reading ? "Tap Message to type" :
          "Swipe up for Home", 3, blocked ? WARN : MUTED);
    char units[6];
    unsigned start = sizeof units-1, n = d->length;
    units[start] = 0;
    do {
        units[--start] = '0' + n%10;
        n /= 10;
    } while (n);
    unsigned color = d->length == CHAT_CAPACITY ? WARN : MUTED;
    label(590-(sizeof units-1-start)*18, footer, units+start, 3, color);
    label(590, footer, "/2048", 3, color);
}

static void draw_index(void)
{
    /* Dim the exposed strip of the original frame in place. */
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = DRAWER; x < WIDTH; ++x)
            screen[y*pitch+x] = (screen[y*pitch+x] & 0xfcfcfc) >> 2;
    box(0, 0, DRAWER, HEIGHT, BOARD);
    label(40, 38, "Chats", 5, TEXT);
    for (unsigned i = 0; i < 32; ++i) {
        box(DRAWER-72+i, 38+i, 6, 5, TEXT);
        box(DRAWER-41-i, 38+i, 6, 5, TEXT);
    }
    int enabled = available_chat() < CHAT_LIMIT;
    rounded(24, HEADER, DRAWER-48, 80, 40, enabled ? ACCENT : CAP);
    plus(70, 148, enabled ? BG : SUBTLE);
    label(116, 135, enabled ? "New chat" : "Chat limit reached", 4, enabled ? BG : MUTED);
    for (unsigned i = 0; i < count; ++i) {
        const struct conversation *c = &chats[i];
        unsigned y = LIST+i*ITEM;
        if (i == selected)
            rounded(20, y+6, DRAWER-40, ITEM-12, 36, HIGHLIGHT);
        excerpt(48, y+25, title(i), 20, 4, TEXT);
        if (c->draft.length) {
            label(48, y+68, "Draft", 3, ACCENT);
            excerpt(156, y+68, c->draft.text, 22, 3, MUTED);
        } else if (c->sent) {
            excerpt(48, y+68, c->history+c->offset[c->sent-1], 28, 3, MUTED);
        } else if (i < EXAMPLES) {
            excerpt(48, y+68, examples[i].turns[0], 28, 3, MUTED);
        } else {
            label(48, y+68, "No messages", 3, MUTED);
        }
    }
    box(32, 1172, DRAWER-64, 2, DIVIDER);
    label(42, 1208, "Local chats clear on exit", 3, MUTED);
}

void chat_draw(unsigned *pixels, unsigned stride)
{
    if (!pixels || stride < WIDTH)
        return;
    screen = pixels;
    pitch = stride;
    int keyboard = !chats[selected].reading;
    box(0, 0, WIDTH, keyboard ? KEYS-10 : HEIGHT, BG);
    draw_thread(&chats[selected]);
    draw_composer(&chats[selected]);
    if (keyboard)
        box(0, KEYS-10, WIDTH, HEIGHT-KEYS+10, BOARD);
    for (unsigned row = 0; keyboard && row < 4; ++row) {
        for (unsigned unit = 0; unit < WIDTH/UNIT;) {
            struct key key = key_at(row, unit);
            if (key.code)
                draw_key(unit*UNIT, KEYS+row*ROW, key);
            unit += key.units;
        }
    }
    if (drawer)
        draw_index();
}
