/* Run the actual selector, routing and KMS submission policy on the host. */
#include <assert.h>
#include <string.h>
#define _start guest_init
#include "init.c"
#undef _start

static struct frame frames[COUNT];
static unsigned slots[2][1280 * 724], started, flips, cold_swipes;
static uint64_t tick;
static struct command last[COUNT];
static int fail, full, wakes;
static uint64_t clock_ns = MAX_AGE_NS+10;
long os_start(const char *path, struct child *child)
{
    unsigned i = child - children;
    assert(i < COUNT && !strcmp(path, i == HOME ? "/home" : app_paths[i]));
    *child = (struct child){i+10, i, -1, -1, &frames[i]};
    ++started;
    return child->pid;
}
int os_send(int fd, struct command message)
{
    if (message.op == DISPLAY_READY) {
        assert((unsigned)fd == foreground && frames[fd].ready);
        assert(generation == message.generation);
        ++wakes;
    }
    if (full)
        return 0;
    last[fd] = message;
    return 1;
}
long os_frame_pages(struct frame *frame) { (void)frame; assert(0); }
uint64_t now_ns(void) { uint64_t t = clock_ns; clock_ns += tick; return t; }
void mark(const char *key, uint64_t value)
{
    if (!strcmp(key, "home_swipe_ns")) {
        assert(!children[HOME].pid && value == clock_ns);
        ++cold_swipes;
        return;
    }
    assert(value && ((fail && !strcmp(key, "commit_failed")) ||
           (full && !strcmp(key, "send_failed")) || !strcmp(key, "pending_clear_ns")));
}
struct surface screen_back(void) { return (struct surface){slots[flips % 2], 724}; }
int screen_present(void) { if (fail) return 0; ++flips; return 1; }

int main(void)
{
    assert(first_program("test.keep test.full") == ACCEL_PAGE && retention == RELEASE_IDLE && !trace_full);
    assert(first_program("test.keep test.display test.full") == ACCEL_PAGE && retention == KEEP_PIXELS && trace_full);
    assert(first_program("test.display test.drop") == ACCEL_PAGE && retention == RELEASE_NOW);
    assert(first_program("test.display") == ACCEL_PAGE && trace_display);
    assert(first_program("test.displayX") == ACCEL_PAGE && !trace_display);
    assert(first_program("cheap.first=home") == HOME);
    assert(first_program("") == ACCEL_PAGE && !public_disk);
    assert(first_program("aa cheap.first=material-files cheap.files=vda\n") == FILES_PAGE && public_disk);
    assert(first_program("cheap.files=vda cheap.files=vda") == ACCEL_PAGE && !public_disk);
    assert(first_program("cheap.first=../../init") == HOME);
    assert(first_program("cheap.first=fastchatXYZ") == HOME);
    assert(first_program("cheap.first=fastchat cheap.first=accelerometer") == HOME);
    assert(first_program("cheap.first=fastchat -- cheap.first=accelerometer") == CHAT_PAGE);
    assert(first_program("test.poll_display") == ACCEL_PAGE && poll_display);
    assert(first_program("test.poll_displayx") == ACCEL_PAGE && !poll_display);
    display_ready(); /* No live child yet. */
    assert(!wakes);
    display = 0;
    assert(focus(CHAT_PAGE, CHAT_PAGE) && started == 1 && !frames[CHAT_PAGE].ready);
    route('T', 432, 1000);
    assert(last[CHAT_PAGE].op == '+'); /* Input before first frame is ignored. */
    uint32_t token = generation;
    display_ready();
    assert(wakes == 1 && last[CHAT_PAGE].op == DISPLAY_READY && generation == token);
    assert(!visible && frames[CHAT_PAGE].ready);
    assert(present(CHAT_PAGE, (struct request){0, generation, 0}) == COMMITTED);
    route('T', 432, 1000);
    assert(last[CHAT_PAGE].op == 'T' && last[CHAT_PAGE].x == 432);
    struct request old = {0, generation, 0};
    full = 1;
    route('U', 0, 0);
    assert(foreground == CHAT_PAGE && cold_swipes == 1);
    full = 0;
    route('U', 0, 0);
    assert(started == 2 && last[CHAT_PAGE].op == '-' && last[CHAT_PAGE].x == RELEASE_IDLE && last[HOME].x == CHAT_PAGE);
    assert(present(CHAT_PAGE, old) == SUPERSEDED);
    assert(!visible && clear_at);
    clear_stalled_handoff();
    assert(flips == 1);
    clock_ns += MAX_AGE_NS;
    clear_stalled_handoff();
    assert(flips == 2 && !visible && !clear_at && slots[1][1] == 0xff181818);
    assert(present(HOME, (struct request){0, generation, 0}) == COMMITTED);
    flips = 0;
    route('T', 0, 0);
    assert(started == 2 && last[CHAT_PAGE].op == '+');
    assert(present(CHAT_PAGE, old) == SUPERSEDED && !flips);
    struct request current = {0, generation, 0};
    frames[CHAT_PAGE].pixels[720] = 3;
    assert(present(CHAT_PAGE, current) == COMMITTED && flips == 1);
    assert(!slots[0][720] && slots[0][724] == 3);
    assert(present(CHAT_PAGE, (struct request){0, generation, CLEAR_READING}) == FAILED);
    current.sample_ns = 10;
    assert(present(CHAT_PAGE, current) == SUPERSEDED && flips == 1);
    current.sample_ns = now_ns();
    fail = 1;
    assert(present(CHAT_PAGE, current) == FAILED && !display && !frames[CHAT_PAGE].ready);
    fail = 0;
    poll_display = 1;
    display_ready();
    assert(wakes == 1 && frames[CHAT_PAGE].ready);
    poll_display = 0;
    full = 1;
    display_ready();
    assert(wakes == 2 && frames[CHAT_PAGE].ready && frames[HOME].ready);
    full = 0;
    route('U', 0, 0);
    assert(present(HOME, (struct request){0, generation, 0}) == COMMITTED);
    route('R', 0, 0);
    assert(present(HOME, (struct request){0, generation, 0}) == COMMITTED);
    route('T', 0, 0);
    assert(foreground == FILES_PAGE && started == 3 && !children[ACCEL_PAGE].pid);
    assert(cold_swipes == 1); /* Home already exists on the later attempts. */

    assert(focus(ACCEL_PAGE, ACCEL_PAGE) && started == 4);
    struct request pose = {clock_ns, generation, FRAME_PIXELS};
    struct request blank = {0, generation, CLEAR_READING};
    assert(present(ACCEL_PAGE, (struct request){clock_ns, generation, CLEAR_READING}) == FAILED);
    assert(present(ACCEL_PAGE, (struct request){0, generation, FRAME_PIXELS}) == FAILED);
    assert(present(ACCEL_PAGE, (struct request){0, generation, 17}) == FAILED);
    unsigned *source = frames[ACCEL_PAGE].pixels;
    memset(slots, 0x55, sizeof slots);
    source[0] = 13;
    pose.sample_ns = clock_ns - MAX_AGE_NS;
    assert(present(ACCEL_PAGE, pose) == SUPERSEDED && !seeded);
    assert(screen_back().pixels[0] == 0x55555555); /* no copy on arrival */
    pose.sample_ns = clock_ns;
    tick = MAX_AGE_NS;
    assert(present(ACCEL_PAGE, pose) == SUPERSEDED && !seeded);
    assert(screen_back().pixels[0] == 13); /* expired while copying */
    tick = 0;
    pose.sample_ns = clock_ns;
    for (unsigned i = 0; i < 4; ++i) {
        struct surface back = screen_back();
        source[0] = i < 2 ? 33 : 44; /* poison outside bands after seeding */
        source[512*720] = i;
        source[1138*720-1] = 60+i;
        assert(present(ACCEL_PAGE, pose) == COMMITTED);
        assert(back.pixels[0] == 33 && back.pixels[720] == 0x55555555);
        assert(back.pixels[512*724] == i && back.pixels[1137*724+719] == 60+i);
    }
    assert(seeded == 2);
    struct surface back = screen_back();
    assert(present(ACCEL_PAGE, blank) == COMMITTED && !seeded);
    assert(back.pixels[0] == 0xff181818 && back.pixels[720] == 0x55555555);
    assert(present(ACCEL_PAGE, pose) == COMMITTED);
    assert(present(ACCEL_PAGE, pose) == COMMITTED && back.pixels[0] == 44 && seeded == 2);
    fail = 1;
    assert(present(ACCEL_PAGE, pose) == FAILED && !seeded && !display);
    fail = 0;
    display = 1;
    assert(present(ACCEL_PAGE, pose) == COMMITTED && seeded == 1);
    assert(focus(HOME, ACCEL_PAGE) && !seeded);
    assert(focus(ACCEL_PAGE, ACCEL_PAGE) && !seeded);
    assert(present(ACCEL_PAGE, blank) == SUPERSEDED);
    assert(present(ACCEL_PAGE, pose) == SUPERSEDED);
    pose.generation = generation;
    assert(present(ACCEL_PAGE, pose) == COMMITTED && seeded == 1);
}
