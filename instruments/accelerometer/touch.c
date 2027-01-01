/* One evdev pointer. Accept absolute tablets, touchscreens, or slot zero
 * on a type B multitouch screen. The driver supplies portrait coordinates. */
#include <asm/errno.h>
#include <asm/fcntl.h>
#include <linux/input.h>
#include "sys.h"
#include "touch.h"

static int fd = -1;
static struct {
    struct input_absinfo x, y;
    int axes, button, slot, down, held, moved, start_x, start_y;
} p;

static int bit(const unsigned char *bits, unsigned code)
{
    return bits[code / 8] & (1u << (code % 8));
}

static int identify(int dev)
{
    unsigned char props[INPUT_PROP_CNT/8] = {0};
    unsigned char keys[KEY_CNT/8] = {0}, axes[ABS_CNT/8] = {0};
    if (os_ioctl(dev, EVIOCGPROP(sizeof props), props) < 0 ||
        bit(props, INPUT_PROP_ACCELEROMETER) ||
        os_ioctl(dev, EVIOCGBIT(EV_ABS, sizeof axes), axes) < 0 ||
        os_ioctl(dev, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0)
        return 0;
    p.slot = p.held = p.down = 0;
    if (bit(axes, ABS_X) && bit(axes, ABS_Y) &&
        (bit(keys, BTN_TOUCH) || bit(keys, BTN_LEFT))) {
        p.axes = ABS_X;
        p.button = bit(keys, BTN_TOUCH) ? BTN_TOUCH : BTN_LEFT;
    } else if (bit(axes, ABS_MT_POSITION_X) && bit(axes, ABS_MT_POSITION_Y) &&
               bit(axes, ABS_MT_SLOT) && bit(axes, ABS_MT_TRACKING_ID)) {
        struct input_absinfo slot;
        if (os_ioctl(dev, EVIOCGABS(ABS_MT_SLOT), &slot) < 0)
            return 0;
        p.slot = slot.value;
        p.axes = ABS_MT_POSITION_X;
        p.button = 0;
    } else {
        return 0;
    }
    return os_ioctl(dev, EVIOCGABS(p.axes), &p.x) == 0 &&
           os_ioctl(dev, EVIOCGABS(p.axes + 1), &p.y) == 0 &&
           p.x.maximum > p.x.minimum && p.y.maximum > p.y.minimum;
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

int touch_next(unsigned *x, unsigned *y)
{
    if (fd < 0) {
        /* Probe one node per call, including when devices arrive late. */
        static unsigned next;
        char path[] = "/dev/input/event00";
        unsigned n = next++ % 32, i = sizeof path - 3;
        if (n >= 10)
            path[i++] = '0' + n / 10;
        path[i++] = '0' + n % 10;
        path[i] = 0;
        fd = (int)os_open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            return 0;
        if (!identify(fd))
            goto disconnect;
        next = n;
    }

    /* Bound work even if a device emits events continuously. */
    for (unsigned i = 0; i < 32; ++i) {
        struct input_event e;
        long n = os_read(fd, &e, sizeof e);
#ifdef TRACE_VIRTUAL_INPUT
        if (n == sizeof e) {
            mark("event_type", e.type);
            mark("event_code", e.code);
            mark("event_value", (unsigned)e.value);
        } else if (n != -EAGAIN) {
            mark("input_error", (unsigned)-n);
        }
#endif
        if (n == -EAGAIN || n == -EINTR)
            break;
        if (n != sizeof e || (e.type == EV_SYN && e.code == SYN_DROPPED))
            goto disconnect; /* discard partial gesture and query fresh state */
        if (e.type == EV_KEY && p.button && e.code == p.button)
            p.down = e.value != 0;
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
    return 0;
}
