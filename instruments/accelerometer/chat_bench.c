/* Linux host only. No input discovery, IPC, display copy or scanout. */
#define _GNU_SOURCE
#include <chat.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { TRIALS = 31, REDRAWS = 31 };
static unsigned pixels[720 * 1280];
struct samples {
    uint64_t first[TRIALS], key[TRIALS], redraw[TRIALS * REDRAWS];
    uint64_t before[TRIALS], after[TRIALS], anon_before[TRIALS], anon_after[TRIALS];
};

static uint64_t now_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        _exit(1);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

/* Whole harness including libc and the one client pixel buffer. */
struct memory { uint64_t resident, anonymous; };

static struct memory memory_kib(void)
{
    FILE *file = fopen("/proc/self/smaps_rollup", "r");
    char line[256];
    unsigned long rss = 0, anon = 0;
    if (!file) {
        perror("/proc/self/smaps_rollup");
        _exit(1);
    }
    while (fgets(line, sizeof line, file)) {
        if (sscanf(line, "Rss: %lu", &rss) == 1)
            continue;
        if (sscanf(line, "Anonymous: %lu", &anon) == 1)
            break;
    }
    if (fclose(file) || !rss || !anon) {
        fputs("Incomplete /proc/self/smaps_rollup\n", stderr);
        _exit(1);
    }
    return (struct memory){rss, anon};
}

static void trial(struct samples *s, unsigned i)
{
    now_ns();
    memory_kib(); /* Resolve clock and accounting calls before sampling. */
    struct memory before = memory_kib();
    uint64_t start = now_ns();
    chat_draw(pixels, 720);
    uint64_t first = now_ns();
    int changed = chat_tap(432, 1000);
    chat_draw(pixels, 720);
    uint64_t key = now_ns();
    if (!changed || strcmp(chat_draft(), "h")) {
        fputs("First touch did not type h\n", stderr);
        _exit(1);
    }
    struct memory after = memory_kib();
    s->first[i] = first - start;
    s->key[i] = key - first;
    s->before[i] = before.resident;
    s->after[i] = after.resident;
    s->anon_before[i] = before.anonymous;
    s->anon_after[i] = after.anonymous;
    for (unsigned j = 0; j < REDRAWS; ++j) {
        start = now_ns();
        chat_draw(pixels, 720);
        s->redraw[i * REDRAWS + j] = now_ns() - start;
    }
    _exit(0);
}

static int compare(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void report(const char *metric, uint64_t *v, unsigned n)
{
    qsort(v, n, sizeof *v, compare);
    printf("%s\t%u\t%llu\t%llu\n", metric, n, (unsigned long long)v[n/2],
           (unsigned long long)v[(n*95 + 99)/100 - 1]);
}

int main(void)
{
    struct samples *s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE,
                             MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (s == MAP_FAILED)
        return 1;
    /* The parent never draws. Each child starts with pristine renderer state
     * and pays for first writes to the entire 3,686,400-byte buffer. */
    for (unsigned i = 0; i < TRIALS; ++i) {
        int status;
        pid_t child = fork();
        if (!child)
            trial(s, i);
        if (child < 0 || waitpid(child, &status, 0) != child ||
            !WIFEXITED(status) || WEXITSTATUS(status)) {
            fprintf(stderr, "FastChat host trial %u failed\n", i + 1);
            return 1;
        }
    }
    puts("metric\tn\tmedian\tp95");
    report("first_draw_ns", s->first, TRIALS);
    report("first_key_and_draw_ns", s->key, TRIALS);
    report("redraw_ns", s->redraw, TRIALS * REDRAWS);
    report("rss_before_kib", s->before, TRIALS);
    report("rss_after_key_kib", s->after, TRIALS);
    report("anon_before_kib", s->anon_before, TRIALS);
    report("anon_after_key_kib", s->anon_after, TRIALS);
    return 0;
}
