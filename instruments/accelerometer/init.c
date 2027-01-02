/* PID 1 owns touch and the only KMS session. Renderers supply pixels. */
#include "catalog.h"
#include "frame.h"
#include "live.h"
#include "screen.h"
#include "sys.h"
#include "touch.h"
#include "transfer.h"

enum { HOME = APP_COUNT, COUNT, NONE = COUNT };
static struct child children[COUNT];
static unsigned foreground = NONE, page;
static uint32_t generation;
static int display, public_disk, visible;
static uint64_t clear_at;
static int trace_display, trace_full;
static int poll_display;
static unsigned retention;
static uint64_t sample_pages_at;
static unsigned seeded; /* consecutive acknowledged poses in this view, capped at two */

static int prefix(const char *s, const char *key)
{
    int n = 0;
    while (key[n] && s[n] == key[n])
        ++n;
    return key[n] ? 0 : n;
}

/* Only compiled entries are selectable. Invalid or ambiguous input goes
 * to Home. No token from the command line becomes a path. */
static unsigned first_program(const char *line)
{
    unsigned result = ACCEL_PAGE;
    int seen = 0, volumes = 0;
    public_disk = trace_display = trace_full = poll_display = 0;
    retention = RELEASE_IDLE;
    while (*line) {
        if (*line <= ' ') {
            ++line;
            continue;
        }
        const char *end = line;
        while (*end > ' ')
            ++end;
        if (end - line == 2 && prefix(line, "--"))
            break;
        if (end-line == 12 && prefix(line, "test.display"))
            trace_display = 1;
        if (end-line == 17 && prefix(line, "test.poll_display"))
            poll_display = 1;
        if (end-line == 9 && prefix(line, "test.full"))
            trace_full = 1;
        if (end-line == 9 && prefix(line, "test.keep"))
            retention = KEEP_PIXELS;
        if (end-line == 9 && prefix(line, "test.drop"))
            retention = RELEASE_NOW;
        int n = prefix(line, "cheap.first=");
        if (n) {
            result = HOME;
            if (++seen == 1 && !(end-line == n+4 && prefix(line+n, "home"))) {
                for (unsigned i = 0; i < APP_COUNT; ++i) {
                    const char *name = app_paths[i] + 1;
                    int len = prefix(line + n, name);
                    if (len && line + n + len == end)
                        result = i;
                }
            }
        }
        n = prefix(line, "cheap.files=");
        if (n)
            public_disk = ++volumes == 1 && end-line == n+3 && prefix(line+n, "vda");
        line = end;
    }
    /* Controls apply only to the separate measured replay. */
    trace_full &= trace_display;
    if (!trace_display)
        retention = RELEASE_IDLE;
    return result;
}

static void publish_status(void)
{
    for (unsigned i = 0; i < COUNT; ++i)
        if (children[i].pid)
            __atomic_store_n(&children[i].frame->ready, (unsigned)display, __ATOMIC_RELEASE);
}

static void display_ready(void)
{
    seeded = 0;
    display = 1;
    publish_status();
    /* The child may already be polling its command pipe. The ready word
     * stays authoritative. A full pipe already wakes poll, and the old
     * timeout remains a fallback. Never repeat a focus command here. */
    if (!poll_display && foreground < COUNT && children[foreground].pid)
        os_send(children[foreground].pipe, (struct command){DISPLAY_READY, 0, 0, generation});
}

static int send(unsigned target, unsigned op, unsigned x, unsigned y, uint32_t token)
{
    if (children[target].pid &&
        os_send(children[target].pipe, (struct command){op, x, y, token}))
        return 1;
    mark("send_failed", now_ns());
    return 0;
}

static int focus(unsigned target, unsigned selection)
{
    struct child *child = &children[target];
    if (trace_display)
        mark("focus_ns", now_ns());
    if (!child->pid) {
        const char *path = target == HOME ? "/home" : app_paths[target];
        if (os_start(path, child) <= 0) {
            mark("spawn_failed", now_ns());
            return 0;
        }
        if (trace_display)
            mark("new_pages", os_frame_pages(child->frame));
        publish_status();
    }
    int switching = foreground != NONE && foreground != target && children[foreground].pid;
    if (switching && !send(foreground, '-', retention, 0, generation))
        return 0;
    if (!send(target, '+', selection, target == FILES_PAGE && public_disk, generation+1)) {
        if (switching)
            send(foreground, '+', page, foreground == FILES_PAGE && public_disk, generation);
        return 0;
    }
    /* Keep the old frame only for a fast handoff. If a source stalls (for
     * example a missing sensor), it must not leave a false Home screen. */
    if (visible)
        clear_at = now_ns() + MAX_AGE_NS;
    visible = 0;
    seeded = 0;
    foreground = target;
    page = selection;
    ++generation;
    return 1;
}

static void route(int gesture, unsigned x, unsigned y)
{
    if (!visible && gesture != 'U')
        return;
    if (foreground == HOME) {
        if (gesture == 'T')
            focus(page, page);
        else if (gesture == 'L' && page + 1 < APP_COUNT)
            focus(HOME, page+1);
        else if (gesture == 'R' && page)
            focus(HOME, page-1);
    } else if (gesture == 'U') {
        if (!children[HOME].pid)
            mark("home_swipe_ns", now_ns());
        focus(HOME, foreground == NONE ? 0 : foreground);
    } else if (foreground != NONE) {
        send(foreground, gesture, x, y, generation);
    }
}

static void clear_surface(struct surface dst)
{
    seeded = 0;
    for (unsigned y = 0; y < 1280; ++y)
        for (unsigned x = 0; x < 720; ++x)
            dst.pixels[y*dst.stride+x] = 0xff181818;
}

static unsigned resident_pages(void)
{
    unsigned pages = 0;
    for (unsigned i = 0; i < COUNT; ++i) {
        if (!children[i].pid)
            continue;
        long n = os_frame_pages(children[i].frame);
        if (n < 0)
            mark("mincore_failed", i);
        else
            pages += n;
    }
    return pages;
}

static int expired(uint64_t sample)
{
    uint64_t now = now_ns();
    return sample > now || now - sample >= MAX_AGE_NS;
}

#ifdef OVERLAP
/* Only the two-core handoff has to ask another writer to stop. */
int screen_can_handoff(uint64_t sample_ns);
#endif

static int present(unsigned target, struct request request)
{
    if (target != foreground || request.generation != generation)
        return SUPERSEDED;
    if (!display)
        return FAILED;
    int clear = request.operation == CLEAR_READING;
    if ((clear && (target != ACCEL_PAGE || request.sample_ns)) ||
        (!clear && (request.operation != FRAME_PIXELS ||
                    (target == ACCEL_PAGE && !request.sample_ns))))
        return FAILED;
    if (request.sample_ns && expired(request.sample_ns))
        return SUPERSEDED;
    int pose = target == ACCEL_PAGE && request.sample_ns;
    const unsigned *src = children[target].frame->pixels;
    struct surface dst = screen_back();
    uint64_t start = trace_display ? now_ns() : 0;
    unsigned bytes = 0;
    if (clear)
        clear_surface(dst);
    else
        bytes = transfer_pixels(dst, src, pose && seeded == 2 && !trace_full);
    uint64_t elapsed = trace_display ? now_ns() - start : 0;
    /* The writer is frozen until acknowledgement. A copy can still take
     * a fresh sample over its deadline. Only a KMS success rotates slots. */
    if (request.sample_ns && expired(request.sample_ns))
        return SUPERSEDED;
#ifdef OVERLAP
    if (pose && !screen_can_handoff(request.sample_ns))
        return SUPERSEDED;
#endif
    if (screen_present()) {
        if (!pose)
            seeded = 0;
        else if (seeded < 2)
            ++seeded;
        if (trace_display) {
            mark("commit_ns", now_ns());
            mark("renderer", target);
            mark("copy_bytes", bytes);
            mark("copy_ns", elapsed);
            mark("resident_pages", resident_pages());
            /* A hidden client may still be finishing its previous request.
             * Sample again on an idle turn without delaying the ack. */
            sample_pages_at = now_ns() + (retention == RELEASE_IDLE ? 1250000000 : 50000000);
        }
        visible = 1;
        clear_at = 0;
        return COMMITTED;
    }
    seeded = 0;
    visible = display = 0;
    publish_status();
    mark("commit_failed", now_ns());
    return FAILED;
}

static void clear_stalled_handoff(void)
{
    if (!display || !clear_at || now_ns() < clear_at)
        return;
    clear_surface(screen_back());
    if (!screen_present()) {
        display = 0;
        publish_status();
        mark("commit_failed", now_ns());
        return;
    }
    clear_at = 0;
    mark("pending_clear_ns", now_ns());
}

static void reap(void)
{
    long pid;
    while ((pid = os_reap()) > 0) {
        for (unsigned i = 0; i < COUNT; ++i) {
            if (children[i].pid != pid)
                continue;
            mark("child_exited", pid);
            os_release(&children[i]);
            if (i == foreground) {
                foreground = NONE;
                if (visible)
                    clear_at = now_ns() + MAX_AGE_NS;
                visible = 0;
                if (i != HOME)
                    focus(HOME, page);
                else if (children[page].pid)
                    focus(page, page);
            }
            break;
        }
    }
}

__attribute__((noreturn)) void _start(void)
{
    uint64_t entry = now_ns();
    if (!mount_devices()) {
        mark("mount_failed", entry);
        for (;;)
            os_wait(-1, -1);
    }
    mark("pid1_ns", entry);
    char options[4096];
    unsigned first = os_boot_options(options, sizeof options) ? first_program(options) : HOME;
    mark("first_page", first);
    if (!focus(first, first == HOME ? 0 : first) && first != HOME)
        focus(HOME, 0);

    int listening = 0, warned = 0;
    for (;;) {
        reap();
        unsigned x = 0, y = 0;
        int gesture = touch_next(&x, &y);
        if (gesture)
            route(gesture, x, y);
        int device = touch_descriptor();
        if (!listening && device >= 0)
            mark("input_ready_ns", now_ns());
        listening = device >= 0;
        if (!display) {
            if (screen_open()) {
                mark("display_open_ns", now_ns());
                if (trace_display)
                    screen_report();
                display_ready();
            } else if (!warned) {
                mark("missing_screen", now_ns());
                warned = 1;
            }
        }
        clear_stalled_handoff();
        if (sample_pages_at && now_ns() >= sample_pages_at) {
            mark("idle_pages", resident_pages());
            sample_pages_at = 0;
        }
        struct poll_slot slots[COUNT+2];
        for (unsigned i = 0; i < COUNT; ++i)
            slots[i] = (struct poll_slot){children[i].pid ? children[i].requests : -1, 1, 0};
        slots[COUNT] = (struct poll_slot){device, 1, 0};
        slots[COUNT+1] = (struct poll_slot){touch_watch_descriptor(), 1, 0};
        os_poll(slots, COUNT+2, !listening || !display || clear_at ? 10 : 250);
        for (unsigned i = 0; i < COUNT; ++i) {
            if (!(slots[i].revents & 1))
                continue;
            struct request request;
            if (os_read(slots[i].fd, &request, sizeof request) != sizeof request)
                continue;
            int status = present(i, request);
            if (trace_display && status != COMMITTED)
                mark("skipped_request", i);
            if (!os_ack(children[i].replies, status))
                mark("send_failed", now_ns());
        }
    }
}
