#include "browser.h"
#include "sys.h"
#include <asm/fcntl.h>

/* Stage 0 reads an immutable initramfs. O_NOFOLLOW checks the final
 * component only. Don't use this path walker to confine writable trees. */
enum { MAX_ITEMS = 32, NAME_BYTES = 64, MAX_DEPTH = 8, PATH_BYTES = 512,
       COLUMNS = 26, PAGE_LINES = 21, PREVIEW_BYTES = 2048, VISIBLE = 9 };
struct item {
    char name[NAME_BYTES];
    unsigned folder;
};
struct listing {
    struct item items[MAX_ITEMS];
    unsigned count, partial;
};
static struct listing list;
static char path[PATH_BYTES];
static unsigned length, depth, parent_length[MAX_DEPTH], selected[MAX_DEPTH+1];
static unsigned reading, lines, first_line, clipped;
static char preview[PREVIEW_BYTES+1];

static int before(const struct item *a, const struct item *b)
{
    if (a->folder != b->folder)
        return a->folder > b->folder;
    unsigned i = 0;
    while (a->name[i] && a->name[i] == b->name[i])
        ++i;
    return a->name[i] < b->name[i];
}

static void copy_item(struct item *to, const struct item *from)
{
    to->folder = from->folder;
    unsigned i = 0;
    do {
        to->name[i] = from->name[i];
    } while (from->name[i++]);
}

static void add_item(struct listing *next, unsigned type, const unsigned char *name, unsigned room)
{
    if (type != 4 && type != 8) /* DT_DIR or DT_REG only */
        return;
    if (name[0] == '.' && (!name[1] || (name[1] == '.' && room > 2 && !name[2])))
        return;
    struct item item;
    item.folder = type == 4;
    unsigned n = 0;
    while (n < room && name[n]) {
        if (n == NAME_BYTES-1 || name[n] < 32 || name[n] > 126 || name[n] == '/') {
            next->partial = 1;
            return;
        }
        item.name[n] = (char)name[n];
        ++n;
    }
    if (!n || n == room || next->count == MAX_ITEMS) {
        next->partial = 1;
        return;
    }
    item.name[n] = 0;
    unsigned i = next->count++;
    while (i && before(&item, &next->items[i-1])) {
        copy_item(&next->items[i], &next->items[i-1]);
        --i;
    }
    copy_item(&next->items[i], &item);
}

static int load_directory(const char *directory)
{
    struct listing next;
    next.count = next.partial = 0;
    int fd = (int)os_open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0)
        return 0;
    unsigned char buf[1024];
    long bytes;
    for (;;) {
        bytes = os_entries(fd, buf, sizeof buf);
        if (bytes <= 0 || bytes > (long)sizeof buf)
            break;
        for (unsigned pos = 0; pos < (unsigned)bytes;) {
            /* Linux getdents64 on little-endian ARM and the host. */
            unsigned left = (unsigned)bytes - pos;
            if (left < 21)
                goto bad;
            unsigned size = buf[pos+16] | (unsigned)buf[pos+17] << 8;
            if (size < 21 || size > left)
                goto bad;
            add_item(&next, buf[pos+18], &buf[pos+19], size-19);
            if (next.count == MAX_ITEMS && next.partial)
                goto complete;
            pos += size;
        }
    }
    if (bytes)
        goto bad;
complete:
    os_close(fd);
    list.count = next.count;
    list.partial = next.partial;
    for (unsigned i = 0; i < next.count; ++i)
        copy_item(&list.items[i], &next.items[i]);
    return 1;
bad:
    os_close(fd);
    return 0;
}

static const char *line_end(const char *start)
{
    const char *p = start;
    while (*p && *p != '\n' && p-start < COLUMNS)
        ++p;
    return p;
}

static const char *next_line(const char *start)
{
    const char *p = line_end(start);
    return *p == '\n' ? p+1 : p;
}

static int open_text(void)
{
    int fd = (int)os_open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return 0;
    unsigned size = 0;
    while (size < sizeof preview) {
        long got = os_read(fd, preview+size, sizeof preview-size);
        if (got < 0) {
            os_close(fd);
            return 0;
        }
        if (!got)
            break;
        size += (unsigned)got;
    }
    os_close(fd);
    clipped = size > PREVIEW_BYTES;
    if (clipped)
        size = PREVIEW_BYTES;
    for (unsigned i = 0; i < size; ++i) {
        if (preview[i] == '\r' || preview[i] == '\t')
            preview[i] = ' ';
        if (preview[i] != '\n' && ((unsigned char)preview[i] < 32 ||
                                   (unsigned char)preview[i] > 126))
            return 0;
    }
    preview[size] = 0;
    first_line = lines = 0;
    for (const char *p = preview; *p; p = next_line(p))
        lines++;
    return 1;
}

int browser_open(const char *root)
{
    if (!root || *root != '/')
        return 0;
    unsigned n = 0;
    while (n < sizeof path-1 && root[n])
        ++n;
    if (root[n] || !load_directory(root))
        return 0;
    while (n > 1 && root[n-1] == '/')
        --n;
    for (unsigned i = 0; i < n; ++i)
        path[i] = root[i];
    path[n] = 0;
    length = n;
    depth = selected[0] = reading = 0;
    return 1;
}

int browser_key(char key)
{
    unsigned *cursor = &selected[depth];
    if (reading) {
        if (key == 'b')
            reading = 0;
        else if (key == 'j' && first_line + PAGE_LINES < lines)
            ++first_line;
        else if (key == 'k' && first_line)
            --first_line;
        else
            return 0;
    } else if (key == 'j' && *cursor + 1 < list.count) {
        ++*cursor;
    } else if (key == 'k' && *cursor) {
        --*cursor;
    } else if (key == 'b' && depth) {
        unsigned parent = parent_length[depth-1];
        char saved = path[parent];
        path[parent] = 0;
        if (!load_directory(path)) {
            path[parent] = saved;
            return 0;
        }
        length = parent;
        --depth;
        if (selected[depth] >= list.count)
            selected[depth] = 0;
    } else if (key == 'o' && *cursor < list.count) {
        const struct item *chosen = &list.items[*cursor];
        unsigned start = length + (path[length-1] != '/');
        unsigned n = 0;
        while (chosen->name[n])
            ++n;
        if (start + n >= sizeof path)
            return 0;
        path[start-1] = '/';
        for (unsigned i = 0; i <= n; ++i)
            path[start+i] = chosen->name[i];
        if (chosen->folder && depth < MAX_DEPTH && load_directory(path)) {
            parent_length[depth++] = length;
            length = start + n;
            selected[depth] = 0;
            return 1;
        }
        if (!chosen->folder)
            reading = open_text();
        path[length] = 0;
        return reading;
    } else {
        return 0;
    }
    return 1;
}

enum { ROW_X = 24, ROW_Y = 220, ROW_PITCH = 101, ROW_H = 92,
       BUTTON_W = 180, BUTTON_Y = 1176 };

static unsigned first_item(void)
{
    unsigned cursor = selected[depth];
    return cursor < VISIBLE ? 0 : cursor+1-VISIBLE;
}

int browser_tap(unsigned x, unsigned y)
{
    if (x >= 720 || y >= 1280)
        return 0;
    if (y >= BUTTON_Y)
        return browser_key("jkob"[x/BUTTON_W]);
    if (reading || x < ROW_X || x >= 720-ROW_X || y < ROW_Y)
        return 0;
    unsigned row = (y-ROW_Y)/ROW_PITCH;
    if (row >= VISIBLE || (y-ROW_Y)%ROW_PITCH >= ROW_H)
        return 0;
    unsigned index = first_item() + row;
    if (index >= list.count)
        return 0;
    unsigned old = selected[depth];
    selected[depth] = index;
    return browser_key('o') || index != old;
}

/* Printable ASCII, five columns per glyph, least significant bit at top. */
static const unsigned char glyph[95][5] = {
    {0}, {0,0,95,0,0}, {0,7,0,7,0}, {20,127,20,127,20},
    {36,42,127,42,18}, {35,19,8,100,98}, {54,73,85,34,80}, {0,0,7,0,0},
    {0,28,34,65,0}, {0,65,34,28,0}, {20,8,62,8,20}, {8,8,62,8,8},
    {0,64,48,0,0}, {8,8,8,8,8}, {0,96,96,0,0}, {32,16,8,4,2},
    {62,81,73,69,62}, {0,66,127,64,0}, {98,81,73,73,70}, {34,65,73,73,54},
    {24,20,18,127,16}, {39,69,69,69,57}, {62,73,73,73,50}, {1,113,9,5,3},
    {54,73,73,73,54}, {38,73,73,73,62}, {0,54,54,0,0}, {0,64,54,0,0},
    {8,20,34,65,0}, {20,20,20,20,20}, {0,65,34,20,8}, {2,1,81,9,6},
    {62,65,93,85,30}, {126,9,9,9,126}, {127,73,73,73,54}, {62,65,65,65,34},
    {127,65,65,34,28}, {127,73,73,73,65}, {127,9,9,9,1}, {62,65,73,73,122},
    {127,8,8,8,127}, {0,65,127,65,0}, {32,64,64,64,63}, {127,8,20,34,65},
    {127,64,64,64,64}, {127,2,12,2,127}, {127,4,8,16,127}, {62,65,65,65,62},
    {127,9,9,9,6}, {62,65,81,33,94}, {127,9,25,41,70}, {38,73,73,73,50},
    {1,1,127,1,1}, {63,64,64,64,63}, {31,32,64,32,31}, {63,64,56,64,63},
    {99,20,8,20,99}, {3,4,120,4,3}, {97,81,73,69,67}, {0,127,65,65,0},
    {2,4,8,16,32}, {0,65,65,127,0}, {4,2,1,2,4}, {64,64,64,64,64},
    {0,1,2,0,0}, {32,84,84,84,120}, {127,72,68,68,56}, {56,68,68,68,40},
    {56,68,68,72,127}, {56,84,84,84,24}, {8,126,9,1,2}, {12,82,82,82,62},
    {127,8,4,4,120}, {0,68,125,64,0}, {32,64,68,61,0}, {127,16,40,68,0},
    {0,65,127,64,0}, {124,4,24,4,120}, {124,8,4,4,120}, {56,68,68,68,56},
    {124,20,20,20,8}, {8,20,20,24,124}, {124,8,4,4,8}, {72,84,84,84,36},
    {4,63,68,64,32}, {60,64,64,32,124}, {28,32,64,32,28}, {60,64,48,64,60},
    {68,40,16,40,68}, {12,80,80,80,60}, {68,100,84,76,68}, {0,8,54,65,0},
    {0,0,127,0,0}, {0,65,54,8,0}, {8,4,8,16,8}
};

enum { BG = 0x121419, FG = 0xf1f3fa, MUTED = 0xb9c3d2, ACCENT = 0xa2ceff,
       ACTIVE = 0x234466, LINE = 0x343944 };
static unsigned *screen, pitch;

static void box(unsigned x, unsigned y, unsigned w, unsigned h, unsigned color)
{
    for (unsigned row = 0; row < h; ++row) {
        unsigned *p = screen + (y+row)*pitch + x;
        for (unsigned col = 0; col < w; ++col)
            p[col] = color;
    }
}

static void label(unsigned x, unsigned y, const char *s, unsigned scale,
                  unsigned color, unsigned limit)
{
    unsigned n = 0;
    while (n < limit && s[n] && s[n] != '\n')
        ++n;
    int truncate = n == limit && limit != COLUMNS && s[n];
    for (unsigned i = 0; i < n; ++i) {
        unsigned c = (unsigned char)s[i];
        if (truncate && i+3 >= limit)
            c = '.';
        if (c < 32 || c > 126)
            c = '?';
        for (unsigned col = 0; col < 5; ++col)
            for (unsigned row = 0; row < 7; ++row)
                if ((glyph[c-32][col] >> row) & 1)
                    box(x+scale*col, y+scale*row, scale, scale, color);
        x += scale*6;
    }
}

static void rounded_box(unsigned x, unsigned y, unsigned w, unsigned h, unsigned color)
{
    for (unsigned r = 0; r < h; ++r) {
        unsigned edge = r < h/2 ? r : h-1-r;
        unsigned inset = edge < 21 ? (21-edge)*(21-edge)/27 : 0;
        box(x+inset, y+r, w-2*inset, 1, color);
    }
}

static void icon(unsigned y, unsigned folder, unsigned bg)
{
    if (folder) {
        box(55, y+6, 24, 12, ACCENT);
        box(55, y+14, 54, 32, ACCENT);
    } else {
        box(62, y, 40, 52, MUTED);
        for (unsigned i = 0; i < 14; ++i)
            box(88+i, y+i, 14-i, 1, bg);
        box(70, y+23, 24, 4, bg);
        box(70, y+33, 18, 4, bg);
    }
}

void browser_draw(unsigned *pixels, unsigned stride)
{
    if (!pixels || stride < 720)
        return;
    screen = pixels;
    pitch = stride;
    box(0, 0, 720, 1280, BG);
    if (reading)
        label(48, 61, list.items[selected[depth]].name, 5, FG, 20);
    else
        label(48, 47, "Files", 7, FG, 10);
    if (length > 34) {
        label(48, 142, "...", 3, ACCENT, 3);
        label(102, 142, path+length-31, 3, ACCENT, 31);
    } else {
        label(48, 142, path, 3, ACCENT, 34);
    }
    box(48, 198, 624, 2, LINE);
    if (reading) {
        const char *p = preview;
        for (unsigned i = 0; i < first_line; ++i)
            p = next_line(p);
        for (unsigned i = 0; *p && i < PAGE_LINES; ++i) {
            label(48, 232+i*43, p, 4, FG, COLUMNS);
            p = next_line(p);
        }
        if (!lines)
            label(48, 232, "Empty file", 4, MUTED, 20);
        if (*p || clipped)
            label(48, 1140, *p ? "More below" : "Preview ends at 2 KiB", 3, ACCENT, 32);
    } else {
        unsigned cursor = selected[depth];
        unsigned first = first_item();
        for (unsigned i = first; i < list.count && i < first+VISIBLE; ++i) {
            unsigned y = ROW_Y + (i-first)*ROW_PITCH;
            if (i == cursor)
                rounded_box(ROW_X, y, 720-2*ROW_X, ROW_H, ACTIVE);
            icon(y+20, list.items[i].folder, i == cursor ? ACTIVE : BG);
            label(145, y+32, list.items[i].name, 4, FG, 22);
        }
        if (!list.count)
            label(48, 250, "No files to show", 4, MUTED, 20);
        if (list.partial || first+VISIBLE < list.count)
            label(48, 1140, list.partial ? "Partial listing" : "More below", 3, ACCENT, 32);
    }
    static const char *const actions[] = {"j Down", "k Up", "o Open", "b Back"};
    unsigned enabled[] = {
        reading ? first_line+PAGE_LINES < lines : selected[depth]+1 < list.count,
        reading ? first_line : selected[depth],
        !reading && list.count, reading || depth
    };
    for (unsigned i = 0; i < 4; ++i) {
        unsigned x = i*BUTTON_W;
        rounded_box(x+8, BUTTON_Y+9, BUTTON_W-16, 82, enabled[i] ? LINE : 0x1b1e24);
        label(x+(i == 1 ? 54 : 36), BUTTON_Y+39, actions[i], 3,
              enabled[i] ? ACCENT : 0x818891, 6);
    }
}
