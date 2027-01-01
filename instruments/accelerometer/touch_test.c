/* Host tests replace all device calls with synthetic evdev records. */
#include <asm/errno.h>
#include <asm/fcntl.h>
#include <assert.h>
#include <linux/input.h>
#include <string.h>
#include "sys.h"
#include "touch.h"

enum device { SENSOR, TABLET, MULTITOUCH };
static int device, closed;
static struct input_event events[64];
static unsigned head, tail;

long os_open(const char *path, int flags)
{
    assert(flags & O_NONBLOCK);
    assert(!strcmp(path, device == SENSOR ? "/dev/input/event0" : "/dev/input/event1"));
    return 3;
}

void os_close(int fd)
{
    assert(fd == 3);
    ++closed;
}

static void set_bit(unsigned char *bits, unsigned code)
{
    bits[code / 8] |= 1u << (code % 8);
}

long os_ioctl(int fd, unsigned long request, void *arg)
{
    assert(fd == 3);
    if (request == EVIOCGPROP(INPUT_PROP_CNT/8)) {
        if (device == SENSOR)
            set_bit(arg, INPUT_PROP_ACCELEROMETER);
    } else if (request == EVIOCGBIT(EV_KEY, KEY_CNT/8)) {
        if (device != MULTITOUCH) {
            set_bit(arg, BTN_LEFT);
            set_bit(arg, BTN_TOUCH);
        }
    } else if (request == EVIOCGBIT(EV_ABS, ABS_CNT/8)) {
        if (device == MULTITOUCH) {
            set_bit(arg, ABS_MT_SLOT);
            set_bit(arg, ABS_MT_TRACKING_ID);
            set_bit(arg, ABS_MT_POSITION_X);
            set_bit(arg, ABS_MT_POSITION_Y);
        } else {
            set_bit(arg, ABS_X);
            set_bit(arg, ABS_Y);
        }
    } else {
        struct input_absinfo axis = { .maximum = 32767 };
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
    assert(fd == 3 && size == sizeof events[0]);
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
    assert(!touch_next(&x, &y) && closed == 1);
    device = TABLET;
    assert(!touch_next(&x, &y));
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
    assert(!touch_next(&x, &y) && closed == 2);
    frame(0, 0, 0);
    assert(!touch_next(&x, &y));
    emit(EV_SYN, SYN_DROPPED, 0);
    assert(!touch_next(&x, &y));
    device = MULTITOUCH;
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
    assert(!touch_next(&x, &y));
    return 0;
}
