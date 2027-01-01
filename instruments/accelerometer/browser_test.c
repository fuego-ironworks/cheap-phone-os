#define _GNU_SOURCE
#include "browser.h"
#include "sys.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Map the guest's /Files to a temporary tree. Use actual Linux directory
 * records and short reads. Output images use the guest path verbatim. */
static char root[] = "./files-test-XXXXXX";
static unsigned open_count;
long os_open(const char *path, int flags)
{
    char host[600];
    assert(!strncmp(path, "/Files", 6) && (!path[6] || path[6] == '/'));
    int n = snprintf(host, sizeof host, "%s%s", root, path+6);
    assert(n > 0 && n < (int)sizeof host);
    int fd = open(host, flags);
    if (fd >= 0)
        ++open_count;
    return fd;
}

long os_read(int fd, void *ptr, unsigned n)
{
    return read(fd, ptr, n > 7 ? 7 : n);
}

long os_entries(int fd, void *ptr, unsigned n)
{
    return syscall(SYS_getdents64, fd, ptr, n > 128 ? 128 : n);
}

void os_close(int fd)
{
    assert(open_count && !close(fd));
    --open_count;
}

enum { WIDTH = 720, HEIGHT = 1280, STRIDE = WIDTH+7 };
static unsigned frame[HEIGHT][STRIDE];

static void shot(const char *filename)
{
    memset(frame, 0xcc, sizeof frame);
    browser_draw(&frame[0][0], STRIDE);
    FILE *f = fopen(filename, "wb");
    assert(f && fprintf(f, "P6\n720 1280\n255\n") > 0);
    unsigned char row[WIDTH*3];
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            unsigned pixel = frame[y][x];
            assert(pixel != 0xccccccccu);
            row[3*x] = pixel >> 16;
            row[3*x+1] = pixel >> 8;
            row[3*x+2] = pixel;
        }
        for (unsigned x = WIDTH; x < STRIDE; ++x)
            assert(frame[y][x] == 0xccccccccu);
        assert(fwrite(row, 1, sizeof row, f) == sizeof row);
    }
    assert(!fclose(f));
    assert(!open_count);
}

static void fixture(int dir, const char *path, const char *text)
{
    int fd = openat(dir, path, O_WRONLY|O_CREAT|O_TRUNC, 0600);
    assert(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text));
    assert(!close(fd));
}

int main(void)
{
    assert(mkdtemp(root));
    int dir = open(root, O_RDONLY|O_DIRECTORY);
    assert(dir >= 0 && !mkdirat(dir, "Notes", 0700));
    fixture(dir, "welcome.txt", "Welcome to Cheap Phone OS.\n");
    fixture(dir, "Notes/level.txt", "Place the phone flat.\nTilt it to check the axes.\n");
    assert(!symlinkat("Notes", dir, "alias"));
    assert(!mkfifoat(dir, "pipe", 0600));
    assert(!browser_open("relative"));
    assert(!browser_open("/Files/no-such-folder"));
    assert(browser_open("/Files"));
    assert(!browser_key('b') && !browser_key('k') && !browser_key('?'));
    shot("files.ppm");
    assert(browser_key('o'));
    shot("notes.ppm");
    assert(!browser_key('j') && browser_key('o'));
    shot("level.ppm");
    assert(!browser_key('o') && !browser_key('j'));
    assert(browser_key('b') && browser_key('b') && !browser_key('b'));
    assert(browser_key('j') && !browser_key('j'));
    shot("selected.ppm");
    assert(browser_key('o'));
    shot("welcome.ppm");
    assert(browser_key('b') && !browser_key('j') && browser_key('k'));

    assert(!browser_tap(720, 266) && !browser_tap(360, 1280));
    assert(!browser_tap(360, 315) && !browser_tap(360, 468));
    assert(browser_tap(360, 266) && browser_tap(360, 266));
    assert(!browser_tap(360, 266) && !browser_tap(450, 1225));
    assert(browser_tap(630, 1225) && browser_tap(630, 1225));
    assert(!browser_tap(630, 1225) && browser_tap(360, 367));
    assert(browser_tap(630, 1225) && !browser_tap(90, 1225));
    assert(browser_tap(270, 1225) && browser_tap(90, 1225));
    assert(browser_tap(450, 1225) && browser_tap(630, 1225));
    assert(browser_key('k'));

    char long_text[2400];
    memset(long_text, 'X', sizeof long_text-1);
    long_text[sizeof long_text-1] = 0;
    fixture(dir, "welcome.txt", long_text);
    assert(browser_key('j') && browser_key('o'));
    assert(browser_tap(90, 1225) && browser_tap(270, 1225));
    for (unsigned i = 0; i < 58; ++i)
        assert(browser_key('j'));
    assert(!browser_key('j') && browser_key('k') && browser_key('b'));
    fixture(dir, "welcome.txt", "\001binary");
    assert(!browser_key('o'));
    assert(!unlinkat(dir, "welcome.txt", 0));
    assert(!unlinkat(dir, "Notes/level.txt", 0));
    assert(!unlinkat(dir, "Notes", AT_REMOVEDIR));
    assert(!unlinkat(dir, "alias", 0) && !unlinkat(dir, "pipe", 0));
    assert(browser_open("/Files") && !browser_key('o') && !browser_key('j'));
    char name[32];
    for (unsigned i = 0; i < 40; ++i) {
        snprintf(name, sizeof name, "item-%02u", i);
        fixture(dir, name, "");
    }
    assert(browser_open("/Files/"));
    for (unsigned i = 1; i < 32; ++i)
        assert(browser_key('j'));
    assert(!browser_key('j') && browser_tap(360, 1074) && !browser_key('j'));
    for (unsigned i = 0; i < 40; ++i) {
        snprintf(name, sizeof name, "item-%02u", i);
        assert(!unlinkat(dir, name, 0));
    }
    assert(!close(dir) && !rmdir(root) && !open_count);
    puts("Files: directory, preview, keys, taps, bounds and stride OK");
    return 0;
}
