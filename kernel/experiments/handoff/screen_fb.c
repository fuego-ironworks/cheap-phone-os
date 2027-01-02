/* Linux PID 1 only, QEMU virt handoff experiment. The Linux surface is
 * either active on entry or published by CPU 1 after the first copy. */
#include <linux/fb.h>
#include "screen.h"
#include "sys.h"

enum { width = 720, height = 1280, pitch = width * 4, bytes = pitch * height };
_Static_assert(sizeof(unsigned) == 4, "XRGB8888 words");
static unsigned staging[width * height];
static volatile unsigned *scanout;

#ifdef OVERLAP
#include "mailbox.h"
#include "live.h"
_Static_assert(VIDEO_BYTES == bytes && VIDEO_BYTES % 4096 == 0, "scanout layout");
enum { map_bytes = VIDEO_BYTES + MAILBOX_BYTES, timeout_ns = 50000000 };
static volatile struct mailbox *box;
static unsigned boot_mode, method, open_changes, open_blanks;
static int linux_owns, failed;

static void barrier(void)
{
#if defined(__arm__)
    __asm__ volatile("dsb sy" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

static int valid_source(void)
{
    if (box->ready != INSTRUMENT_READY)
        return 0;
    barrier();
    return box->mode == boot_mode && box->method == method && box->hz && !box->fault;
}

/* Once we release the other writer we cannot ask it for another pose.
 * Before that point, reserve one handshake timeout for transfer. A late
 * candidate is superseded while the worker still owns the display. */
static int time_for_transfer(uint64_t sample_ns, uint64_t now)
{
    return sample_ns && sample_ns <= now && now - sample_ns < MAX_AGE_NS - timeout_ns;
}

int screen_can_handoff(uint64_t sample_ns)
{
    if (linux_owns || time_for_transfer(sample_ns, now_ns()))
        return 1;
    mark("handoff_resample_ns", sample_ns);
    return 0;
}

/* The first Linux image is staged before we ask the other CPU to stop.
 * No timeout, malformed acknowledgment or late reply grants ownership. */
static int acquire(uint64_t *request, uint64_t *ack)
{
    if (!valid_source() || box->stopped || box->request)
        return 0;
    *request = now_ns();
    if (!*request)
        return 0;
    barrier();
    box->request = LINUX_REQUEST;
    barrier();
    /* Also bound iterations if the guest clock stalls. */
    for (unsigned polls = 0; polls < (1u << 20); ++polls) {
        unsigned stopped = box->stopped;
        *ack = now_ns();
        if (*ack - *request >= timeout_ns || box->fault)
            return 0;
        if (stopped) {
            barrier();
            return stopped == WRITER_STOPPED && box->request == LINUX_REQUEST &&
                   valid_source() && box->changes >= open_changes && box->blanks >= open_blanks;
        }
    }
    return 0;
}

/* CPU 1 exposes the Linux surface only once the entire image is in RAM.
 * After LINUX_OWNS, a missing reply cannot safely revoke the switch. */
static int activate(uint64_t written, uint64_t *active)
{
    if (!valid_source() || box->stopped != WRITER_STOPPED ||
        box->request != LINUX_REQUEST || !written) {
        if (box->request == LINUX_REQUEST) {
            box->request = LINUX_CANCELLED;
            barrier();
        }
        return 0;
    }
    barrier();
    box->request = LINUX_OWNS;
    barrier();
    for (unsigned polls = 0; polls < (1u << 20); ++polls) {
        unsigned stopped = box->stopped;
        *active = now_ns();
        if (*active - written >= timeout_ns || box->fault)
            return 0;
        if (stopped != WRITER_STOPPED) {
            barrier();
            return stopped == FLIP_DONE && box->request == LINUX_OWNS && valid_source();
        }
    }
    return 0;
}

static void report_takeover(uint64_t request, uint64_t ack, uint64_t written, uint64_t active)
{
    mark("overlap_open_changes", open_changes);
    mark("overlap_open_blanks", open_blanks);
    mark("overlap_changes", box->changes);
    mark("overlap_blanks", box->blanks);
    mark("overlap_first_tick", box->first_tick);
    mark("overlap_kernel_seen_tick", box->kernel_seen_tick);
    mark("overlap_changed_tick", box->changed_tick);
    mark("overlap_release_tick", box->release_tick);
    mark("overlap_hz", box->hz);
    mark("overlap_wait_ns", ack - request);
    mark("overlap_request_ns", request);
    mark("overlap_ack_ns", ack);
    mark("overlap_written_ns", written);
    mark("overlap_method", method);
    mark("overlap_active_ns", active);
}
#else
enum { map_bytes = bytes };
#endif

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
#ifdef OVERLAP
    if (fix.smem_start != PIXEL_ADDRESS || fix.smem_len != map_bytes)
        return 0;
#else
    if (fix.smem_start != 0x4e000000UL || fix.smem_len < bytes)
        return 0;
#endif
    return fix.type == FB_TYPE_PACKED_PIXELS && fix.visual == FB_VISUAL_TRUECOLOR &&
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
#ifdef OVERLAP
    if (failed)
        return 0;
#endif
    if (scanout)
        return 1;
    int fd = os_open("/dev/fb0", 2 | 02000000); /* O_RDWR | O_CLOEXEC */
    if (fd < 0)
        return 0;
    void *mapping = expected_framebuffer(fd) ? os_map(fd, map_bytes, 0) : 0;
    os_close(fd); /* mmap retains its own reference */
    if (!mapping)
        return 0;
#ifdef OVERLAP
    box = (volatile struct mailbox *)((unsigned char *)mapping + VIDEO_BYTES);
    boot_mode = box->mode;
    method = box->method;
    if ((boot_mode != UPDATE_POSES && boot_mode != DROP_SOURCE) ||
        (method != STATIC_SCANOUT && method != FLIP_SCANOUT) ||
        !valid_source() || box->request || box->stopped) {
        os_unmap(mapping, map_bytes);
        box = 0;
        return 0;
    }
    open_changes = box->changes;
    open_blanks = box->blanks;
    /* A first submission used up its sensor age budget faulting in
     * the staging area and copying. Touch each private page before
     * advertising readiness. The early worker still owns scanout. */
    for (unsigned i = 0; i < bytes / sizeof(unsigned); i += 4096 / sizeof(unsigned))
        ((volatile unsigned *)staging)[i] = 0;
    ((volatile unsigned *)staging)[width * height - 1] = 0;
#endif
    scanout = mapping;
    return 1;
}

void screen_report(void)
{
    /* One fixed scanout and a private staging array, no KMS pair. */
    mark("simplefb_pitch_bytes", pitch);
    mark("simplefb_map_bytes", map_bytes);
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
#ifdef OVERLAP
    uint64_t request = 0, ack = 0;
    if (failed)
        return 0;
    unsigned final_state = method == FLIP_SCANOUT ? FLIP_DONE : WRITER_STOPPED;
    int granted = linux_owns ?
        valid_source() && box->request == LINUX_OWNS && box->stopped == final_state :
        acquire(&request, &ack);
    if (!granted) {
        failed = 1;
        if (!linux_owns && request && box->request == LINUX_REQUEST) {
            box->request = LINUX_CANCELLED;
            barrier();
        }
        return 0;
    }
    if (!linux_owns && method == STATIC_SCANOUT) {
        box->request = LINUX_OWNS;
        barrier();
    }
#endif
    /* PID 1 has a complete staged image and has checked generation and age.
     * simplefb has no page flip. This copy can tear during active scanout. */
    for (unsigned i = 0; i < width * height; ++i)
        scanout[i] = staging[i];
#if defined(__arm__)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
#ifdef OVERLAP
    if (!linux_owns) {
        uint64_t written = now_ns(), active = written;
        if (method == FLIP_SCANOUT && !activate(written, &active)) {
            failed = 1;
            return 0;
        }
        linux_owns = 1;
        report_takeover(request, ack, written, active);
        /* Test-only doorbell. The Linux workqueue handles CPU startup.
         * A failure here must not revoke the completed display transfer. */
        long notify = os_open("/dev/return-core", 1 | 02000000);
        if (notify >= 0)
            os_close(notify);
        else
            mark("reclaim_failed", now_ns());
    }
#endif
    return 1;
}
