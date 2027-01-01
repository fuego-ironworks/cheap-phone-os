/* Host tests replace the clock, directory, inotify and evdev calls. */
#include <asm/errno.h>
#include <asm/fcntl.h>
#include <assert.h>
#include <linux/input.h>
#include <string.h>
#include "sys.h"
#include "touch.h"

enum { DIR_FD = 3, WATCH, SENSOR, TABLET, TABLET_PROBE, MULTITOUCH, INVALID_AXES, COUNT };
static int opened[COUNT], directory, watching, notification, unplugged;
static unsigned batches, scans;
static const char *entries[32];
static uint64_t clock_ns = 1;
static struct input_event events[64];
static unsigned head, tail;

uint64_t now_ns(void) { return clock_ns; }

static int acquire(int fd)
{
    assert(!opened[fd]);
    opened[fd] = 1;
    return fd;
}

int os_watch_input(void)
{
    if (!directory || !watching)
        return -1;
    return acquire(WATCH);
}

long os_open(const char *path, int flags)
{
    assert((flags & O_NOFOLLOW) && (flags & O_CLOEXEC));
    if (!strcmp(path, "/dev/input")) {
        assert(flags & O_DIRECTORY);
        if (!directory)
            return -ENOENT;
        assert(!watching || opened[WATCH]); /* installed before scan */
        ++scans;
        batches = 0;
        return acquire(DIR_FD);
    }
    assert((flags & O_NONBLOCK) && opened[DIR_FD]);
    if (!strcmp(path, "/dev/input/event0"))
        return acquire(SENSOR);
    if (!strcmp(path, "/dev/input/event2"))
        return -ENODEV;
    if (!strcmp(path, "/dev/input/event19"))
        return acquire(INVALID_AXES);
    if (!strcmp(path, "/dev/input/event31"))
        return acquire(opened[TABLET] ? TABLET_PROBE : TABLET);
    assert(!strcmp(path, "/dev/input/event407"));
    return acquire(MULTITOUCH);
}

long os_entries(int fd, void *ptr, unsigned size)
{
    assert(fd == DIR_FD && opened[fd] && size >= 64);
    unsigned char *buf = ptr;
    unsigned n = 0;
    /* Return at most two entries per batch, including non-evdev names. */
    while (n < 64 && entries[batches]) {
        const char *name = entries[batches++];
        assert(strlen(name) < 13);
        memset(buf + n, 0, 32);
        buf[n+16] = 32;
        buf[n+18] = 2;
        strcpy((char *)buf + n + 19, name);
        n += 32;
    }
    return n;
}

void os_close(int fd)
{
    assert(fd >= DIR_FD && fd < COUNT && opened[fd]);
    opened[fd] = 0;
}

static void set_bit(unsigned char *bits, unsigned code)
{
    bits[code / 8] |= 1u << (code % 8);
}

long os_ioctl(int fd, unsigned long request, void *arg)
{
    assert(fd >= SENSOR && fd < COUNT && opened[fd]);
    if (request == EVIOCGPROP(INPUT_PROP_CNT/8)) {
        if (fd == SENSOR)
            set_bit(arg, INPUT_PROP_ACCELEROMETER);
        if (fd == MULTITOUCH || fd == INVALID_AXES)
            set_bit(arg, INPUT_PROP_DIRECT);
    } else if (request == EVIOCGBIT(EV_KEY, KEY_CNT/8)) {
        if (fd != MULTITOUCH) {
            set_bit(arg, BTN_LEFT);
            set_bit(arg, BTN_TOUCH);
        }
    } else if (request == EVIOCGBIT(EV_ABS, ABS_CNT/8)) {
        if (fd == MULTITOUCH) {
            set_bit(arg, ABS_MT_SLOT);
            set_bit(arg, ABS_MT_TRACKING_ID);
            set_bit(arg, ABS_MT_POSITION_X);
            set_bit(arg, ABS_MT_POSITION_Y);
        } else {
            set_bit(arg, ABS_X);
            set_bit(arg, ABS_Y);
        }
    } else {
        struct input_absinfo axis = { .maximum = fd == INVALID_AXES ? 0 : 32767 };
        if (request == EVIOCGABS(ABS_MT_POSITION_X))
            axis = (struct input_absinfo){ .minimum = -10, .maximum = 709 };
        else if (request == EVIOCGABS(ABS_MT_POSITION_Y))
            axis = (struct input_absinfo){ .minimum = 50, .maximum = 1329 };
        else
            assert(request == EVIOCGABS(ABS_X) || request == EVIOCGABS(ABS_Y) ||
                   request == EVIOCGABS(ABS_MT_SLOT));
        *(struct input_absinfo *)arg = axis;
    }
    return 0;
}

long os_read(int fd, void *ptr, unsigned size)
{
    assert(fd >= WATCH && fd < COUNT && opened[fd]);
    if (fd == WATCH) {
        if (!notification)
            return -EAGAIN;
        notification = 0;
        memset(ptr, 0, size);
        return size;
    }
    assert((fd == TABLET || fd == MULTITOUCH) && size == sizeof events[0]);
    if (fd == unplugged)
        return -ENODEV;
    if (head == tail)
        return -EAGAIN;
    *(struct input_event *)ptr = events[head++ % 64];
    return size;
}

static void emit(unsigned type, unsigned code, int value)
{
    assert(tail - head < 64);
    events[tail++ % 64] = (struct input_event){ .type = type, .code = code, .value = value };
}

static void frame(int x, int y, int btn)
{
    if (btn >= 0)
        emit(EV_KEY, BTN_LEFT, btn);
    emit(EV_ABS, ABS_X, x);
    emit(EV_ABS, ABS_Y, y);
    emit(EV_SYN, SYN_REPORT, 0);
}

int main(void)
{
    unsigned x, y;
    assert(!touch_next(&x, &y)); /* no /dev/input at startup */
    assert(touch_descriptor() < 0 && touch_watch_descriptor() < 0);
    directory = 1;
    entries[0] = "event0";
    entries[1] = "event2";
    entries[2] = "event19";
    entries[3] = "mouse0";
    entries[4] = "event";
    entries[5] = "event3x";
    entries[6] = "event9/..";
    clock_ns += 10000000;
    assert(!touch_next(&x, &y) && scans == 1);
    assert(touch_descriptor() < 0 && touch_watch_descriptor() < 0);
    /* No inotify: a single timeout, even if the tablet is event31. */
    entries[7] = "event31";
    clock_ns += 10000000;
    assert(!touch_next(&x, &y));
    assert(scans == 2 && touch_descriptor() == TABLET && touch_watch_descriptor() < 0);
    assert(!opened[DIR_FD] && !opened[SENSOR] && !opened[INVALID_AXES]);
    emit(EV_KEY, BTN_TOUCH, 1);
    frame(16384, 16384, 1);
    frame(16384, 16384, 0);
    assert(!touch_next(&x, &y)); /* other contact still held */
    emit(EV_KEY, BTN_TOUCH, 0);
    emit(EV_SYN, SYN_REPORT, 0);
    assert(touch_next(&x, &y) == 'T');
    frame(32767, 16384, 1);
    assert(!touch_next(&x, &y));
    frame(0, 16384, -1);
    emit(EV_KEY, BTN_LEFT, 0);
    assert(!touch_next(&x, &y)); /* incomplete release */
    emit(EV_SYN, SYN_REPORT, 0);
    frame(0, 16384, 1);
    frame(32767, 16384, 0);
    assert(touch_next(&x, &y) == 'L' && x == 0 && y == 640);
    assert(touch_next(&x, &y) == 'R' && x == 719);
    frame(0, 32767, 1);
    frame(0, 0, 0);
    assert(touch_next(&x, &y) == 'U' && y == 0);
    frame(0, 0, 1);
    frame(0, 32767, 0);
    assert(touch_next(&x, &y) == 'D' && y == 1279);
    frame(16384, 16384, 1);
    frame(16384, 16384, 0);
    assert(touch_next(&x, &y) == 'T' && x == 360 && y == 640);
    frame(0, 0, 1);
    frame(32767, 0, -1);
    frame(0, 0, 0);
    assert(!touch_next(&x, &y)); /* drag back is not a tap */
    frame(0, 0, 1);
    emit(EV_SYN, SYN_DROPPED, 0);
    assert(!touch_next(&x, &y) && !opened[TABLET]);
    frame(0, 0, 0);
    assert(!touch_next(&x, &y));
    emit(EV_SYN, SYN_DROPPED, 0);
    assert(!touch_next(&x, &y));
    entries[7] = 0;
    watching = 1;
    assert(!touch_next(&x, &y) && touch_descriptor() < 0);
    assert(touch_watch_descriptor() == WATCH);
    unsigned before = scans;
    clock_ns += 1000000;
    assert(!touch_next(&x, &y) && scans == before);
    /* Arrival 1 ms into the retry interval. Prefer the actual direct screen
     * even when a tablet appears earlier in the same directory. */
    entries[7] = "event31";
    entries[8] = "event407";
    notification = 1;
    emit(EV_ABS, ABS_MT_TRACKING_ID, 5);
    emit(EV_ABS, ABS_MT_POSITION_X, 113);
    emit(EV_ABS, ABS_MT_POSITION_Y, 506);
    emit(EV_SYN, SYN_REPORT, 0);
    emit(EV_ABS, ABS_MT_SLOT, 1);
    emit(EV_ABS, ABS_MT_POSITION_X, 600);
    emit(EV_ABS, ABS_MT_SLOT, 0);
    emit(EV_ABS, ABS_MT_TRACKING_ID, -1);
    emit(EV_SYN, SYN_REPORT, 0);
    assert(touch_next(&x, &y) == 'T' && x == 123 && y == 456);
    assert(scans == before + 1 && touch_descriptor() == MULTITOUCH);
    assert(touch_watch_descriptor() < 0 && !opened[WATCH] && !opened[TABLET]);
    assert(!touch_next(&x, &y));
    emit(EV_SYN, SYN_DROPPED, 0);
    assert(!touch_next(&x, &y));
    entries[7] = 0;
    assert(!touch_next(&x, &y) && touch_watch_descriptor() == WATCH);
    entries[0] = "event31";
    entries[1] = 0;
    clock_ns += 10000000; /* no notification, timed recovery */
    assert(!touch_next(&x, &y) && touch_descriptor() == TABLET);
    assert(touch_watch_descriptor() == WATCH);
    /* An unrelated notification must preserve the tablet's open stream. */
    frame(0, 0, 1);
    assert(!touch_next(&x, &y));
    before = scans;
    clock_ns += 250000000;
    assert(!touch_next(&x, &y) && scans == before);
    notification = 1;
    frame(0, 0, 0);
    assert(touch_next(&x, &y) == 'T' && scans == before + 1);
    assert(touch_descriptor() == TABLET && !opened[TABLET_PROBE]);
    clock_ns += 1000000000;
    assert(!touch_next(&x, &y) && scans == before + 2 && opened[WATCH]);
    /* A late direct screen replaces the fallback even when the tablet is
     * still held. Do not turn a release from the new device into a tap. */
    frame(0, 0, 1);
    assert(!touch_next(&x, &y));
    entries[1] = "event407";
    notification = 1;
    emit(EV_ABS, ABS_MT_TRACKING_ID, -1);
    emit(EV_SYN, SYN_REPORT, 0);
    assert(!touch_next(&x, &y) && touch_descriptor() == MULTITOUCH);
    assert(!opened[TABLET] && !opened[TABLET_PROBE] && !opened[WATCH]);
    entries[1] = 0;
    unplugged = MULTITOUCH;
    assert(!touch_next(&x, &y) && touch_descriptor() < 0);
    watching = 0;
    assert(!touch_next(&x, &y) && touch_descriptor() == TABLET);
    before = scans;
    entries[1] = "event407";
    unplugged = 0;
    clock_ns += 10000000;
    assert(!touch_next(&x, &y) && scans == before);
    clock_ns += 240000000;
    assert(!touch_next(&x, &y) && scans == before + 1);
    assert(touch_descriptor() == MULTITOUCH && !opened[TABLET]);
    emit(EV_SYN, SYN_DROPPED, 0);
    assert(!touch_next(&x, &y));
    for (int i = DIR_FD; i < COUNT; ++i)
        assert(!opened[i]);
    return 0;
}
