/* Linux PID 1 only, QEMU virt handoff experiment. The single inherited
 * scanout is already active. Keep rejected frames out of it entirely. */
#include <linux/fb.h>
#include "screen.h"
#include "sys.h"

enum { width = 720, height = 1280, pitch = width * 4, bytes = pitch * height };
_Static_assert(sizeof(unsigned) == 4, "XRGB8888 words");
static unsigned staging[width * height];
static volatile unsigned *scanout;

static int channel(struct fb_bitfield field, unsigned offset)
{
    return field.length == 8 && field.offset == offset && !field.msb_right;
}

static int expected_framebuffer(int fd)
{
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    if (os_ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 ||
        os_ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0)
        return 0;
    static const char driver[] = "simple";
    for (unsigned i = 0; i < sizeof driver; ++i)
        if (fix.id[i] != driver[i])
            return 0;
    return fix.smem_start == 0x4e000000UL && fix.smem_len >= bytes &&
           fix.type == FB_TYPE_PACKED_PIXELS && fix.visual == FB_VISUAL_TRUECOLOR &&
           fix.line_length == pitch && var.bits_per_pixel == 32 &&
           var.xres == width && var.yres == height &&
           var.xres_virtual == width && var.yres_virtual == height &&
           !var.xoffset && !var.yoffset && !var.grayscale && !var.nonstd &&
           !var.rotate && var.vmode == FB_VMODE_NONINTERLACED &&
           channel(var.red, 16) && channel(var.green, 8) && channel(var.blue, 0) &&
           !var.transp.length;
}

int screen_open(void)
{
    if (scanout)
        return 1;
    int fd = os_open("/dev/fb0", 2 | 02000000); /* O_RDWR | O_CLOEXEC */
    if (fd < 0)
        return 0;
    if (expected_framebuffer(fd))
        scanout = os_map(fd, bytes, 0);
    os_close(fd); /* mmap retains its own reference */
    return scanout != 0;
}

void screen_report(void)
{
    /* One fixed scanout and a private staging array, no KMS pair. */
    mark("simplefb_pitch_bytes", pitch);
    mark("simplefb_map_bytes", bytes);
    mark("staging_bytes", sizeof(staging));
}

struct surface screen_back(void)
{
    return (struct surface){staging, width};
}

int screen_present(void)
{
    if (!scanout)
        return 0;
    /* PID 1 has a complete staged image and has checked generation and age.
     * simplefb has no page flip. This copy can tear during active scanout. */
    for (unsigned i = 0; i < width * height; ++i)
        scanout[i] = staging[i];
#if defined(__arm__)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    return 1;
}
