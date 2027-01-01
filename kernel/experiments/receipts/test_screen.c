/* Exercise the Linux handoff adapter without mapping a physical framebuffer. */
#include <assert.h>
#include <string.h>
#include "../handoff/screen_fb.c"

static struct fb_fix_screeninfo fixed;
static struct fb_var_screeninfo mode;
static unsigned mapped[width * height];
static unsigned maps, closes, reports;

void mark(const char *event, uint64_t value)
{
    static const char *const names[] = {
        "simplefb_pitch_bytes", "simplefb_map_bytes", "staging_bytes"
    };
    assert(reports < 3 && !strcmp(event, names[reports]));
    assert(value == (reports ? 3686400u : 2880u));
    ++reports;
}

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
        *(struct fb_var_screeninfo *)value = mode;
    else
        return -1;
    return 0;
}

void os_close(int fd) { assert(fd == 7); ++closes; }

void *os_map(int fd, unsigned size, unsigned long long offset)
{
    assert(fd == 7 && size == bytes && !offset);
    ++maps;
    return mapped;
}

static void setup(void)
{
    fixed = (struct fb_fix_screeninfo){ .id="simple", .smem_start=0x4e000000,
        .smem_len=bytes, .type=FB_TYPE_PACKED_PIXELS, .visual=FB_VISUAL_TRUECOLOR,
        .line_length=pitch };
    mode = (struct fb_var_screeninfo){ .xres=width, .xres_virtual=width,
        .yres=height, .yres_virtual=height, .bits_per_pixel=32,
        .red={16,8,0}, .green={8,8,0}, .blue={0,8,0} };
}

#define REJECT(change) do { setup(); change; assert(!screen_open()); } while (0)

int main(void)
{
    assert(!screen_present());
    REJECT(fixed.smem_start += 4096);
    REJECT(fixed.smem_len--);
    REJECT(fixed.id[0] = 'S');
    REJECT(fixed.type = FB_TYPE_PLANES);
    REJECT(fixed.visual = FB_VISUAL_PSEUDOCOLOR);
    REJECT(fixed.line_length += 4);
    REJECT(mode.xres_virtual++);
    REJECT(mode.yres--);
    REJECT(mode.xoffset++);
    REJECT(mode.bits_per_pixel = 16);
    REJECT(mode.red.offset = 0);
    REJECT(mode.green.length--);
    REJECT(mode.blue.msb_right = 1);
    REJECT(mode.transp.length = 8);
    REJECT(mode.vmode = FB_VMODE_INTERLACED);
    assert(!maps && closes == 15);
    setup();
    assert(screen_open() && screen_open() && maps == 1 && closes == 16);
    screen_report();
    assert(reports == 3);
    struct surface back = screen_back();
    assert(back.stride == width);
    for (unsigned i = 0; i < width * height; ++i)
        back.pixels[i] = i + 1;
    for (unsigned i = 0; i < width * height; ++i)
        assert(mapped[i] == 0);
    assert(screen_present());
    assert(!memcmp(mapped, back.pixels, bytes));
    return 0;
}
