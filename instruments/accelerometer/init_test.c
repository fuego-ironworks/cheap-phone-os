/* Run the actual selector, routing and KMS submission policy on the host. */
#include <assert.h>
#include <string.h>
#define _start guest_init
#include "init.c"
#undef _start

static struct frame frames[COUNT];
static unsigned pixels[1280 * 724], started, flips;
static struct command last[COUNT];
static int fail;
long os_start(const char *path, struct child *child)
{
    unsigned i = child - children;
    assert(i < COUNT && !strcmp(path, i == HOME ? "/home" : app_paths[i]));
    *child = (struct child){i+10, i, -1, -1, &frames[i]};
    ++started;
    return child->pid;
}
int os_send(int fd, struct command message) { last[fd] = message; return 1; }
uint64_t now_ns(void) { return MAX_AGE_NS+10; }
void mark(const char *key, uint64_t value)
{
    assert(fail && !strcmp(key, "commit_failed") && value);
}
struct surface screen_back(void) { return (struct surface){pixels, 724}; }
int screen_present(void) { ++flips; return !fail; }

int main(void)
{
    assert(first_program("") == ACCEL_PAGE && !public_disk);
    assert(first_program("aa cheap.first=material-files cheap.files=vda\n") == FILES_PAGE && public_disk);
    assert(first_program("cheap.files=vda cheap.files=vda") == ACCEL_PAGE && !public_disk);
    assert(first_program("cheap.first=../../init") == HOME);
    assert(first_program("cheap.first=fastchatXYZ") == HOME);
    assert(first_program("cheap.first=fastchat cheap.first=accelerometer") == HOME);
    assert(first_program("cheap.first=fastchat -- cheap.first=accelerometer") == CHAT_PAGE);
    display = 1;
    assert(focus(CHAT_PAGE, CHAT_PAGE) && started == 1 && frames[CHAT_PAGE].ready);
    route('T', 432, 1000);
    assert(last[CHAT_PAGE].op == 'T' && last[CHAT_PAGE].x == 432);
    struct request old = {0, generation, 0};
    route('U', 0, 0);
    assert(started == 2 && last[CHAT_PAGE].op == '-' && last[HOME].x == CHAT_PAGE);
    assert(present(CHAT_PAGE, old) == SUPERSEDED);
    route('T', 0, 0);
    assert(started == 2 && last[CHAT_PAGE].op == '+');
    assert(present(CHAT_PAGE, old) == SUPERSEDED && !flips);
    struct request current = {0, generation, 0};
    frames[CHAT_PAGE].pixels[720] = 3;
    assert(present(CHAT_PAGE, current) == COMMITTED && flips == 1);
    assert(!pixels[720] && pixels[724] == 3);
    current.sample_ns = 10;
    assert(present(CHAT_PAGE, current) == SUPERSEDED && flips == 1);
    current.sample_ns = now_ns();
    fail = 1;
    assert(present(CHAT_PAGE, current) == FAILED && !display && !frames[CHAT_PAGE].ready);
    route('U', 0, 0);
    route('R', 0, 0);
    route('T', 0, 0);
    assert(foreground == FILES_PAGE && started == 3 && !children[ACCEL_PAGE].pid);
}
