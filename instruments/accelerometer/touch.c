/* One evdev pointer. Accept absolute tablets, touchscreens, or slot zero
 * on a type B multitouch screen. The driver supplies portrait coordinates. */
#include <asm/errno.h>
#include <asm/fcntl.h>
#include <linux/input.h>
#include "sys.h"
#include "touch.h"

static int fd = -1, watch = -1;
static uint64_t retry_ns;
static struct pointer {
    struct input_absinfo x, y;
    int direct, axes, button, slot, down, held, moved, start_x, start_y;
} p;

static int bit(const unsigned char *bits, unsigned code)
{
    return bits[code / 8] & (1u << (code % 8));
}

enum { UNSUITABLE, ABSOLUTE, DIRECT };

static int identify(int dev, struct pointer *trial)
{
    unsigned char props[INPUT_PROP_CNT/8] = {0};
    unsigned char keys[KEY_CNT/8] = {0}, axes[ABS_CNT/8] = {0};
    if (os_ioctl(dev, EVIOCGPROP(sizeof props), props) < 0 ||
        bit(props, INPUT_PROP_ACCELEROMETER) || bit(props, INPUT_PROP_BUTTONPAD) ||
        bit(props, INPUT_PROP_POINTING_STICK) ||
        os_ioctl(dev, EVIOCGBIT(EV_ABS, sizeof axes), axes) < 0 ||
        os_ioctl(dev, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0)
        return 0;
    if (bit(axes, ABS_X) && bit(axes, ABS_Y) &&
        (bit(keys, BTN_TOUCH) || bit(keys, BTN_LEFT))) {
        trial->axes = ABS_X;
        /* Some tablets advertise both buttons but emit only one. */
        trial->button = (bit(keys, BTN_TOUCH) ? 1 : 0) | (bit(keys, BTN_LEFT) ? 2 : 0);
    } else if (bit(axes, ABS_MT_POSITION_X) && bit(axes, ABS_MT_POSITION_Y) &&
               bit(axes, ABS_MT_SLOT) && bit(axes, ABS_MT_TRACKING_ID)) {
        struct input_absinfo slot;
        if (os_ioctl(dev, EVIOCGABS(ABS_MT_SLOT), &slot) < 0)
            return 0;
        trial->slot = slot.value;
        trial->axes = ABS_MT_POSITION_X;
    } else {
        return 0;
    }
    if (os_ioctl(dev, EVIOCGABS(trial->axes), &trial->x) ||
        os_ioctl(dev, EVIOCGABS(trial->axes + 1), &trial->y) ||
        trial->x.maximum <= trial->x.minimum || trial->y.maximum <= trial->y.minimum)
        return UNSUITABLE;
    return bit(props, INPUT_PROP_DIRECT) ? DIRECT : ABSOLUTE;
}

/* Probe only event<number> entries. Numbering can have holes or
 * exceed 31, and devtmpfs need not list the touchscreen first. */
static int probe(const unsigned char *name, unsigned room)
{
    enum { prefix = sizeof "event" - 1, base = sizeof "/dev/input/" - 1 };
    char path[base + prefix + 10 + 1] = "/dev/input/event";
    for (unsigned i = 0; i < prefix; ++i)
        if (i >= room || name[i] != (unsigned char)path[base + i])
            return 0;
    unsigned n = prefix;
    while (n < room && name[n]) {
        if (base + n >= sizeof path - 1 || name[n] < '0' || name[n] > '9')
            return 0;
        path[base + n] = name[n];
        ++n;
    }
    if (n == prefix || n == room)
        return 0;
    int dev = (int)os_open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (dev < 0)
        return 0;
    struct pointer trial = {0};
    int kind = identify(dev, &trial);
    /* Keep an absolute tablet as fallback for QEMU, prefer a direct screen. */
    if (kind == DIRECT || (kind == ABSOLUTE && fd < 0)) {
        if (fd >= 0)
            os_close(fd);
        fd = dev;
        trial.direct = kind == DIRECT;
        p = trial;
    } else {
        os_close(dev);
    }
    return kind == DIRECT;
}

static void stop_watch(void)
{
    if (watch >= 0)
        os_close(watch);
    watch = -1;
    retry_ns = 0;
}

static void discover(void)
{
    /* Subscribe before enumerating, so arrivals during the scan wake poll.
     * Reopening on notification also handles overflow and directory removal.
     * A timeout covers absent watches, unseen changes and transient failures. */
    uint64_t now = now_ns();
    unsigned char buf[1024];
    if (watch >= 0 && os_read(watch, buf, sizeof buf) != -EAGAIN)
        stop_watch();
    if (now && now < retry_ns)
        return;
    if (watch < 0)
        watch = os_watch_input();
    int dir = (int)os_open("/dev/input", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dir < 0)
        goto retry;
    /* Linux getdents64, little-endian. Bound work even under device churn. */
    for (unsigned batch = 0; batch < 64; ++batch) {
        long count = os_entries(dir, buf, sizeof buf);
        if (count <= 0 || count > (long)sizeof buf)
            break;
        for (unsigned at = 0; at < (unsigned)count;) {
            unsigned left = (unsigned)count - at;
            if (left < 21)
                goto done;
            unsigned size = buf[at+16] | (unsigned)buf[at+17] << 8;
            if (size < 21 || size > left)
                goto done;
            unsigned type = buf[at+18]; /* DT_UNKNOWN or DT_CHR */
            if ((type == 0 || type == 2) && probe(&buf[at+19], size-19))
                goto done;
            at += size;
        }
    }
done:
    os_close(dir);
retry:
    if (fd >= 0 && p.direct) {
        stop_watch();
        return;
    }
    /* Keep a working tablet while waiting for a late touchscreen. Poll
     * its events and the directory in parallel, with a slow safety scan. */
    retry_ns = now + (fd < 0 ? 10000000u : watch < 0 ? 250000000u : 1000000000u);
}

static int pixel(struct input_absinfo a, int last)
{
    if (a.value <= a.minimum)
        return 0;
    if (a.value >= a.maximum)
        return last;
    int64_t span = (int64_t)a.maximum - a.minimum;
    return (((int64_t)a.value - a.minimum) * last + span / 2) / span;
}

/* Key and axis order varies within a frame. Only SYN_REPORT commits it. */
static int report(unsigned *x, unsigned *y)
{
    if (!p.held && !p.down)
        return 0;
    int tx = pixel(p.x, 719), ty = pixel(p.y, 1279);
    if (!p.held) {
        p.start_x = tx;
        p.start_y = ty;
        p.held = 1;
        p.moved = 0;
        return 0;
    }
    int dx = tx - p.start_x, dy = ty - p.start_y;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax > 20 || ay > 20)
        p.moved = 1;
    if (p.down)
        return 0;
    p.held = 0;
    if (p.moved && ax < 72 && ay < 72)
        return 0;
    *x = tx;
    *y = ty;
    if (!p.moved)
        return 'T';
    if (ax > ay)
        return dx < 0 ? 'L' : 'R';
    return dy < 0 ? 'U' : 'D';
}

int touch_descriptor(void) { return fd; }
int touch_watch_descriptor(void) { return watch; }

int touch_next(unsigned *x, unsigned *y)
{
    if (fd < 0 || !p.direct)
        discover();
    if (fd < 0)
        return 0;

    /* Bound work even if a device emits events continuously. */
    for (unsigned i = 0; i < 32; ++i) {
        struct input_event e;
        long n = os_read(fd, &e, sizeof e);
        if (n == -EAGAIN || n == -EINTR)
            break;
        if (n != sizeof e || (e.type == EV_SYN && e.code == SYN_DROPPED))
            goto disconnect; /* discard partial gesture and query fresh state */
        if (e.type == EV_KEY && p.button) {
            int mask = e.code == BTN_TOUCH ? 1 : e.code == BTN_LEFT ? 2 : 0;
            if (p.button & mask)
                p.down = e.value ? p.down | mask : p.down & ~mask;
        }
        if (e.type == EV_ABS) {
            if (!p.button && e.code == ABS_MT_SLOT)
                p.slot = e.value;
            if (p.slot)
                continue;
            if (!p.button && e.code == ABS_MT_TRACKING_ID)
                p.down = e.value >= 0;
            if (e.code == p.axes)
                p.x.value = e.value;
            if (e.code == p.axes + 1)
                p.y.value = e.value;
        }
        if (e.type == EV_SYN && e.code == SYN_REPORT) {
            int gesture = report(x, y);
            if (gesture)
                return gesture;
        }
    }
    return 0;
disconnect:
    os_close(fd);
    fd = -1;
    stop_watch();
    return 0;
}
