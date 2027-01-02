/* Simulate the other CPU at deterministic points in PID 1's wait loop. */
#include <assert.h>
#include <string.h>
#include "screen_fb.c"

static struct {
    unsigned pixels[width * height];
    struct mailbox control;
    unsigned char padding[MAILBOX_BYTES - sizeof(struct mailbox)];
} memory;
_Static_assert(sizeof memory == map_bytes, "one trailing control page");
static struct fb_fix_screeninfo fixed;
static unsigned maps, closes, unmaps, reports, ticks;
enum reply { NORMAL, SILENT, LATE, CORRUPT, FAULT, CLOCK_ERROR };
static enum reply response;

long os_open(const char *name, int flags)
{
    assert(!strcmp(name, "/dev/fb0") && flags == (2 | 02000000));
    return 7;
}

long os_ioctl(int fd, unsigned long request, void *value)
{
    assert(fd == 7);
    if (request == FBIOGET_FSCREENINFO)
        *(struct fb_fix_screeninfo *)value = fixed;
    else if (request == FBIOGET_VSCREENINFO)
        *(struct fb_var_screeninfo *)value = (struct fb_var_screeninfo){
            .xres=width, .xres_virtual=width, .yres=height, .yres_virtual=height,
            .bits_per_pixel=32, .red={16,8,0}, .green={8,8,0}, .blue={0,8,0}
        };
    else
        return -1;
    return 0;
}

void os_close(int fd) { assert(fd == 7); ++closes; }

void *os_map(int fd, unsigned size, unsigned long long offset)
{
    assert(fd == 7 && size == VIDEO_BYTES + 4096 && !offset);
    ++maps;
    return &memory;
}

void os_unmap(void *ptr, unsigned size)
{
    assert(ptr == &memory && size == sizeof memory);
    ++unmaps;
}

static void unchanged(void)
{
    for (unsigned i = 0; i < width * height; ++i)
        assert(memory.pixels[i] == 0x5a5a5a5a);
}

uint64_t now_ns(void)
{
    ++ticks;
    if (ticks == 1) {
        assert(!box->request);
        return response == CLOCK_ERROR ? 0 : 100;
    }
    assert(box->request == (ticks == 4 ? LINUX_OWNS : LINUX_REQUEST));
    if (ticks == 2) {
        unchanged();
        if (response == SILENT)
            return 100 + timeout_ns;
        box->changes++;
        box->release_tick = 40;
        box->fault = response == FAULT;
        box->stopped = response == CORRUPT ? 1 : WRITER_STOPPED;
    }
    if (ticks == 3 && response == LATE)
        return 100 + timeout_ns;
    return 99 + ticks;
}

void mark(const char *name, uint64_t value)
{
    const struct { const char *name; unsigned value; } expected[] = {
        {"overlap_open_changes", 2}, {"overlap_open_blanks", 0},
        {"overlap_changes", 3}, {"overlap_blanks", 0},
        {"overlap_first_tick", 10}, {"overlap_kernel_seen_tick", 20},
        {"overlap_changed_tick", 30}, {"overlap_release_tick", 40},
        {"overlap_hz", 62500000}, {"overlap_wait_ns", 2},
        {"overlap_request_ns", 100}, {"overlap_ack_ns", 102}, {"overlap_written_ns", 103}
    };
    assert(reports < sizeof expected / sizeof expected[0]);
    assert(!strcmp(name, expected[reports].name) && value == expected[reports].value);
    if (!reports)
        assert(!memcmp(memory.pixels, staging, bytes));
    ++reports;
}

static void reset(void)
{
    scanout = 0;
    box = 0;
    failed = linux_owns = 0;
    maps = closes = unmaps = reports = ticks = 0;
    response = NORMAL;
    fixed = (struct fb_fix_screeninfo){
        .id="simple", .smem_start=PIXEL_ADDRESS, .smem_len=sizeof memory,
        .type=FB_TYPE_PACKED_PIXELS, .visual=FB_VISUAL_TRUECOLOR, .line_length=pitch
    };
    memset(memory.pixels, 0x5a, sizeof memory.pixels);
    memory.control = (struct mailbox){
        .ready=INSTRUMENT_READY, .mode=UPDATE_POSES, .changes=2,
        .first_tick=10, .kernel_seen_tick=20, .changed_tick=30, .hz=62500000
    };
}

#define REJECT(change) do { reset(); memory.control.change; \
    assert(!screen_open() && maps == 1 && closes == 1 && unmaps == 1); \
    assert(!screen_present() && !reports); unchanged(); } while (0)

int main(void)
{
    reset();
    fixed.smem_len = VIDEO_BYTES;
    assert(!screen_open() && !maps);
    fixed.smem_len = sizeof memory + 1;
    assert(!screen_open() && !maps);
    REJECT(ready = 0);
    REJECT(mode = PRE_KERNEL);
    REJECT(mode = 99);
    REJECT(stopped = WRITER_STOPPED);
    REJECT(request = LINUX_REQUEST);
    REJECT(fault = 1);
    REJECT(hz = 0);

    reset();
    memory.control.mode = DROP_SOURCE;
    assert(screen_open());
    box->mode = UPDATE_POSES;
    assert(!screen_present() && !box->request);
    unchanged();
    for (int fault = SILENT; fault <= CLOCK_ERROR; ++fault) {
        reset();
        response = fault;
        assert(screen_open() && !box->request);
        assert(!screen_present() && !reports && !linux_owns);
        assert(box->request == (response == CLOCK_ERROR ? 0 : LINUX_CANCELLED));
        box->stopped = WRITER_STOPPED;
        assert(!screen_present() && !screen_open());
        unchanged();
    }

    reset();
    assert(screen_open() && screen_open() && maps == 1 && closes == 1 && !unmaps);
    struct surface back = screen_back();
    for (unsigned i = 0; i < width * height; ++i)
        back.pixels[i] = i + 1;
    assert(!box->request && !reports);
    assert(screen_present() && linux_owns && reports == 13);
    assert(!memcmp(memory.pixels, staging, bytes));
    back.pixels[0] = 999;
    assert(screen_present() && memory.pixels[0] == 999 && ticks == 4 && reports == 13);
    box->fault = 1;
    back.pixels[0] = 777;
    assert(!screen_present() && memory.pixels[0] == 999);
    return 0;
}
