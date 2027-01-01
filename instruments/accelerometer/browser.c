#include "browser.h"
#include "glyph.h"
#include "sys.h"
#include <asm/fcntl.h>

/* Render a public, read-only /Files export. Sort folders first, then names.
 * Keep one small window of the ordering in RAM, even for large directories. */
enum { MAX_ITEMS = 32, NAME_BYTES = 256, MAX_DEPTH = 12, PATH_BYTES = 4096,
       COLUMNS = 26, PAGE_LINES = 21, PREVIEW_BYTES = 2048, VISIBLE = 9 };
struct item {
    char name[NAME_BYTES];
    unsigned folder;
};
struct listing {
    struct item items[MAX_ITEMS];
    unsigned count, partial, previous, next;
};
static struct listing list;
static struct item parent_first[MAX_DEPTH];
static int available, failed;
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

/* Only the mount point is an absolute open. Rewalk each component with
 * O_NOFOLLOW so a replaced parent cannot redirect a later open. The boot
 * process provides one immutable, nodev volume without nested mounts. */
static int open_entry(unsigned levels, const char *name, int folder)
{
    const int flags = O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC;
    int fd = (int)os_open("/Files", flags | O_DIRECTORY);
    for (unsigned i = 0; fd >= 0 && i < levels; ++i) {
        char component[NAME_BYTES];
        unsigned start = parent_length[i] + 1;
        unsigned end = i+1 == depth ? length : parent_length[i+1];
        unsigned n = end-start;
        if (!n || n >= NAME_BYTES) {
            os_close(fd);
            return -1;
        }
        for (unsigned j = 0; j < n; ++j)
            component[j] = path[start+j];
        component[n] = 0;
        int child = (int)os_openat(fd, component, flags | O_DIRECTORY);
        os_close(fd);
        fd = child;
    }
    if (fd >= 0 && name) {
        int child = (int)os_openat(fd, name, flags | (folder ? O_DIRECTORY : 0));
        os_close(fd);
        fd = child;
    }
    return fd;
}

enum window { FIRST, BEFORE, AFTER, RESTORE };

static void add_item(struct listing *next, unsigned type, const unsigned char *name,
                     unsigned room, enum window which, const struct item *anchor)
{
    if (name[0] == '.') /* Skip hidden names including . and .. */
        return;
    if (type != 4 && type != 8) { /* Linux DT_DIR and DT_REG only */
        if (!type)
            next->partial = 1;
        return;
    }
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
    if (!n || n == room) {
        next->partial = 1;
        return;
    }
    item.name[n] = 0;
    if (which == BEFORE && !before(&item, anchor)) {
        next->next = 1;
        return;
    }
    if ((which == AFTER && !before(anchor, &item)) ||
        (which == RESTORE && before(&item, anchor))) {
        next->previous = 1;
        return;
    }

    /* Keep the least 32 greater than the last row, or greatest 32 less
     * than the first row when moving backwards, regardless of disk order. */
    if (next->count == MAX_ITEMS) {
        if (which == BEFORE) {
            next->previous = 1;
            if (!before(&next->items[0], &item))
                return;
            for (unsigned i = 1; i < MAX_ITEMS; ++i)
                copy_item(&next->items[i-1], &next->items[i]);
        } else {
            next->next = 1;
            if (!before(&item, &next->items[MAX_ITEMS-1]))
                return;
        }
        --next->count;
    }
    unsigned i = next->count++;
    while (i && before(&item, &next->items[i-1])) {
        copy_item(&next->items[i], &next->items[i-1]);
        --i;
    }
    copy_item(&next->items[i], &item);
}

static int load_directory(int fd, enum window which, const struct item *anchor)
{
    if (fd < 0)
        return 0;
    struct listing next;
    next.count = next.partial = next.previous = next.next = 0;
    unsigned char buf[2048];
    for (;;) {
        long bytes = os_entries(fd, buf, sizeof buf);
        if (!bytes)
            break;
        if (bytes < 0 || bytes > (long)sizeof buf)
            goto bad;
        for (unsigned pos = 0; pos < (unsigned)bytes;) {
            /* Linux getdents64 on little-endian ARM and the host. */
            unsigned left = (unsigned)bytes - pos;
            if (left < 21)
                goto bad;
            unsigned size = buf[pos+16] | (unsigned)buf[pos+17] << 8;
            if (size < 21 || size > left)
                goto bad;
            add_item(&next, buf[pos+18], &buf[pos+19], size-19, which, anchor);
            pos += size;
        }
    }
    if (!next.count && (which == BEFORE || which == AFTER))
        goto bad;
    os_close(fd);
    list.count = next.count;
    list.partial = next.partial;
    list.previous = next.previous;
    list.next = next.next;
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

static int open_text(const char *name)
{
    int fd = open_entry(depth, name, 0);
    if (fd < 0)
        return 0;
    if (!os_regular(fd)) {
        os_close(fd);
        return 0;
    }
    unsigned size = 0;
    while (size < sizeof preview) {
        long got = os_read(fd, preview+size, sizeof preview-size);
        if (got < 0 || (unsigned long)got > sizeof preview-size) {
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
    static const char export[] = "/Files";
    available = failed = 0;
    length = depth = selected[0] = reading = 0;
    if (!root)
        return 0;
    unsigned n = sizeof export-1;
    for (unsigned i = 0; i < n; ++i)
        if (root[i] != export[i])
            return 0;
    if ((root[n] && (root[n] != '/' || root[n+1])) ||
        !load_directory(open_entry(0, 0, 1), FIRST, 0))
        return 0;
    for (unsigned i = 0; i <= n; ++i)
        path[i] = export[i];
    length = n;
    available = 1;
    return 1;
}

static unsigned first_item(void)
{
    unsigned cursor = selected[depth];
    return cursor < VISIBLE ? 0 : cursor+1-VISIBLE;
}

static int change_page(int forward)
{
    unsigned *cursor = &selected[depth];
    unsigned first = first_item();
    if (forward && first+VISIBLE < list.count) {
        unsigned last = first + 2*VISIBLE - 1;
        *cursor = last < list.count ? last : list.count-1;
    } else if (!forward && first) {
        *cursor = first-1;
    } else {
        if (!(forward ? list.next : list.previous) || !list.count)
            return 0;
        const struct item *anchor = &list.items[forward ? list.count-1 : 0];
        if (!load_directory(open_entry(depth, 0, 1), forward ? AFTER : BEFORE, anchor))
            return 0;
        *cursor = forward ? 0 : list.count-1;
    }
    return 1;
}

int browser_key(char key)
{
    if (!available)
        return 0;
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
    } else if (key == 'n' || key == 'p') {
        if (!change_page(key == 'n'))
            return 0;
    } else if (key == 'j' && *cursor + 1 < list.count) {
        ++*cursor;
    } else if (key == 'k' && *cursor) {
        --*cursor;
    } else if (key == 'b' && depth) {
        if (!load_directory(open_entry(depth-1, 0, 1), RESTORE, &parent_first[depth-1]))
            return 0;
        length = parent_length[--depth];
        path[length] = 0;
        if (selected[depth] >= list.count)
            selected[depth] = 0;
    } else if (key == 'o' && *cursor < list.count) {
        const struct item *chosen = &list.items[*cursor];
        if (chosen->folder) {
            unsigned n = 0;
            while (chosen->name[n])
                ++n;
            if (depth == MAX_DEPTH || length+1+n >= sizeof path)
                return 0;
            /* Commit the new path and selection only after a successful read. */
            copy_item(&parent_first[depth], &list.items[0]);
            for (unsigned i = 0; i <= n; ++i)
                path[length+1+i] = chosen->name[i];
            if (!load_directory(open_entry(depth, chosen->name, 1), FIRST, 0))
                return 0;
            parent_length[depth++] = length;
            path[length] = '/';
            length += n+1;
            selected[depth] = 0;
        } else {
            if (!open_text(chosen->name))
                return 0;
            reading = 1;
        }
    } else {
        return 0;
    }
    failed = 0;
    return 1;
}

enum { ROW_X = 24, ROW_Y = 220, ROW_PITCH = 97, ROW_H = 84,
       PAGE_Y = 1092, BUTTON_W = 180, BUTTON_Y = 1176 };

static int activate(void)
{
    if (reading || !list.count)
        return 0;
    failed = !browser_key('o');
    return 1;
}

int browser_tap(unsigned x, unsigned y)
{
    if (!available || x >= 720 || y >= 1280)
        return 0;
    if (y >= BUTTON_Y) {
        char key = "jkob"[x/BUTTON_W];
        return key == 'o' ? activate() : browser_key(key);
    }
    if (reading || x < ROW_X || x >= 720-ROW_X || y < ROW_Y)
        return 0;
    if (y >= PAGE_Y)
        return x < 200 ? browser_key('p') : x >= 520 ? browser_key('n') : 0;
    unsigned row = (y-ROW_Y)/ROW_PITCH;
    if (row >= VISIBLE || (y-ROW_Y)%ROW_PITCH >= ROW_H)
        return 0;
    unsigned index = first_item()+row;
    if (index >= list.count)
        return 0;
    selected[depth] = index;
    return activate();
}

enum { BG = 0x141619, FG = 0xe5e8ec, MUTED = 0xadb5c0, ACCENT = 0xb1d6ff,
       ACTIVE = 0x233d56, LINE = 0x30353c };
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
    /* Preserve the suffix and extension when shortening a long name. */
    char abbreviated[24];
    if (n == limit && limit != COLUMNS && n >= 16 && n <= sizeof abbreviated && s[n]) {
        unsigned total = n;
        while (s[total])
            ++total;
        for (unsigned i = 0; i < n; ++i)
            abbreviated[i] = i < n-10 ? s[i] : i < n-7 ? '.' : s[total-n+i];
        s = abbreviated;
    }
    for (unsigned i = 0; i < n; ++i) {
        unsigned c = (unsigned char)s[i];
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
    if (reading) {
        label(48, 61, list.items[selected[depth]].name, 5, FG, 20);
    } else {
        label(48, 50, "Material Files", 5, FG, 14);
        rounded_box(506, 39, 166, 56, LINE);
        label(536, 60, "Read only", 2, MUTED, 9);
    }
    if (!available) {
        label(48, 142, "Waiting for storage", 3, MUTED, 22);
        return;
    }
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
            icon(y+16, list.items[i].folder, i == cursor ? ACTIVE : BG);
            label(135, y+28, list.items[i].name, 4, FG, 21);
            if (list.items[i].folder)
                label(647, y+31, ">", 3, MUTED, 1);
        }
        if (!list.count)
            label(48, 250, "No files to show", 4, MUTED, 20);
        if (list.previous || first)
            label(43, PAGE_Y+29, "< Prev", 3, ACCENT, 6);
        if (list.next || first+VISIBLE < list.count)
            label(565, PAGE_Y+29, "Next >", 3, ACCENT, 6);
        if (failed || list.partial)
            label(225, PAGE_Y+29, failed ? "Cannot open" : "Partial listing",
                  3, MUTED, 15);
    }
    static const char *const actions[] = {"Down", "Up", "Open", "Back"};
    unsigned enabled[] = {
        reading ? first_line+PAGE_LINES < lines : selected[depth]+1 < list.count,
        reading ? first_line : selected[depth],
        !reading && list.count, reading || depth
    };
    for (unsigned i = 0; i < 4; ++i) {
        unsigned x = i*BUTTON_W;
        rounded_box(x+8, BUTTON_Y+9, BUTTON_W-16, 82, enabled[i] ? LINE : 0x1b1e24);
        label(x+(i == 1 ? 72 : 54), BUTTON_Y+39, actions[i], 3,
              enabled[i] ? ACCENT : 0x818891, 4);
    }
}
