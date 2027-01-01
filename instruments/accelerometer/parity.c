/* Host only. Compare the port with the pinned APK's own C draw_screen on
 * the same input and surface geometry. No device or Android services here. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "instrument.h"
#include "transfer.h"
#include "model.inc"

/* The host gives draw_screen a present sensor and an offscreen window. */
typedef struct { unsigned *bits; int width, height, stride; } ANativeWindow_Buffer;
struct android_app { ANativeWindow_Buffer *window; };
struct android_accelerometer { int present; };
#define android_accelerometer_is_available(sensor) ((sensor)->present)
#define ANativeWindow_setBuffersGeometry(window, width, height, format) 0
#define ANativeWindow_lock(window, buffer, dirty) (*(buffer) = *(window), 0)
#define ANativeWindow_unlockAndPost(window) 0
#include "oracle.inc"

enum { width = 720, height = 1280, stride = 741, frames = 256 };
static unsigned original[2 + height * stride], port[2 + height * stride];
static ANativeWindow_Buffer surface = { original + 1, width, height, stride };
static struct android_app app = { &surface };
static struct accelerometer_state stock = { .app = &app, .android_sensor = {1} };

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "parity.c:%d failed %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static uint64_t now_ns(void)
{
    struct timespec instant;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &instant) == 0);
    return (uint64_t)instant.tv_sec * 1000000000u + instant.tv_nsec;
}

static int compare_time(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void report(const char *name, uint64_t time_ns[frames])
{
    /* Pre-touched ordinary host memory. Both scanouts need seeding before
     * the steady-state comparison. Exclude IPC, KMS and validation. */
    enum { warm = frames - 2 };
    uint64_t *sorted = time_ns + 2;
    qsort(sorted, warm, sizeof(*sorted), compare_time);
    printf("host\t%s\tfirst_ns=%llu\tsecond_ns=%llu\twarm_median_ns=%llu\twarm_p95_ns=%llu\n",
           name, (unsigned long long)time_ns[0], (unsigned long long)time_ns[1],
           (unsigned long long)((sorted[(warm-1)/2] + sorted[warm/2]) / 2),
           (unsigned long long)sorted[(warm * 95 + 99) / 100 - 1]);
}

static void verify(const unsigned *pixels, int i, const char *name)
{
    if (memcmp(original, pixels, sizeof(original))) {
        fprintf(stderr, "%s pixel mismatch on frame %d\n", name, i);
        exit(EXIT_FAILURE);
    }
    CHECK(pixels[0] == 0x55555555 && pixels[1 + height * stride] == 0x55555555);
    for (int row = 0; row < height; row++)
        for (int x = width; x < stride; x++)
            CHECK(pixels[1 + row * stride + x] == 0x55555555);
}

/* Identical changing samples, padded alternating destinations, no drops.
 * Only the two centralized paths have a persistent, tightly packed source. */
enum { DIRECT, FULL, BANDED, PATHS };
static const char *const names[PATHS] = {"direct", "full", "banded"};
static unsigned scanout[PATHS][2][2 + height * stride];
static unsigned shared[2][2 + height * width];
static uint64_t total_ns[PATHS][frames], copy_ns[2][frames], payload[2];

static void compare_paths(int i, struct physical_acceleration sample)
{
    /* Rotate the first treatment. Check all pixels outside the timers. */
    for (int offset = 0; offset < PATHS; ++offset) {
        int path = (i + offset) % PATHS;
        struct surface back = {scanout[path][i % 2] + 1, stride};
        struct surface draw = path == DIRECT ? back :
                              (struct surface){shared[path-FULL] + 1, width};
        int reuse = i >= (path == BANDED ? 1 : 2);
        unsigned candidate;
        uint64_t start = now_ns();
        CHECK(instrument_update(draw.pixels, width, height, draw.stride,
                                sample.x, sample.y, sample.z, reuse, NULL, &candidate) == DRAWN);
        if (path == DIRECT) {
            total_ns[path][i] = now_ns() - start;
            continue;
        }
        int bands = path == BANDED && i >= 2;
        uint64_t painted = now_ns();
        unsigned bytes = transfer_pixels(back, draw.pixels, bands);
        uint64_t end = now_ns();
        total_ns[path][i] = end - start;
        copy_ns[path-FULL][i] = end - painted;
        CHECK(bytes == (bands ? 984960u : 3686400u));
        payload[path-FULL] += bytes;
    }
    for (int path = 0; path < PATHS; ++path)
        verify(scanout[path][i % 2], i, names[path]);
    for (int j = 0; j < 2; ++j) {
        CHECK(shared[j][0] == 0x55555555 && shared[j][1 + height * width] == 0x55555555);
        for (int y = 0; y < height; ++y)
            CHECK(!memcmp(shared[j] + 1 + y * width, original + 1 + y * stride,
                          width * sizeof(unsigned)));
    }
}

static float component(void)
{
    static uint32_t seed = 1;
    seed = seed * 1664525u + 1013904223u;
    return ((int)(seed % 20001) - 10000) / 1000.0f;
}

int main(void)
{
    const struct physical_acceleration examples[] = {
        {-8.9508009f, -1.89360011f, -3.33120012f}, /* historical MIRO A1 */
        {0, 0, 9.80665f}, {9.80665f, 0, 0}, {0, 9.80665f, 0},
        {0, 0, 0}, {0, 0, -41}, {-25, -25, -25},
        compact_acceleration_balanced_reference()
    };
    uint64_t stock_ns[frames], port_ns[frames];
    accelerometer_model_initialize(&stock.model);
    memset(original, 0x55, sizeof(original));
    memset(port, 0x55, sizeof(port));
    memset(scanout, 0x55, sizeof(scanout));
    memset(shared, 0x55, sizeof(shared));
    for (int i = 0; i < frames; ++i) {
        struct physical_acceleration sample;
        if ((size_t)i < sizeof(examples) / sizeof(*examples)) {
            sample = examples[i];
        } else {
            sample.x = component();
            sample.y = component();
            sample.z = component();
        }
        uint64_t t = now_ns();
        CHECK(accelerometer_model_accept(&stock.model, sample) == COMPACT_ACCELERATION_ENCODE_OK);
        draw_screen(&stock);
        stock_ns[i] = now_ns() - t;
        t = now_ns();
        unsigned candidate;
        CHECK(instrument_update(port + 1, width, height, stride, sample.x, sample.y, sample.z,
                                i > 0, NULL, &candidate) == DRAWN);
        port_ns[i] = now_ns() - t;
        verify(port, i, "stage0");
        compare_paths(i, sample);
    }
    clear_glyph_mask_cache();
    CHECK(!instrument_draw(port + 1, width, height, stride, NAN, 0, 0));
    CHECK(!instrument_draw(port + 1, width, height, stride, 0, INFINITY, 0));
    CHECK(!instrument_draw(port + 1, width, height, stride, 0, 0, -INFINITY));
    CHECK(!instrument_draw(port + 1, width, height, stride, 256, 0, 0));
    CHECK(!instrument_draw(port + 1, width, height, width - 1, 0, 0, 1));
    CHECK(!instrument_draw(port + 1, 0, 0, stride, 0, 0, 1));
    CHECK(!memcmp(original, port, sizeof(port)));
    printf("host\tframes=%d\tpixel_parity=PASS\tpadding=PASS\trejection=PASS\n", frames);
    report("upstream", stock_ns);
    report("stage0", port_ns);
    for (int path = 0; path < PATHS; ++path)
        report(names[path], total_ns[path]);
    report("full_copy", copy_ns[0]);
    report("banded_copy", copy_ns[1]);
    printf("host\tstride_bytes=%zu\tdirect_bytes=0\tfull_bytes=%llu\tbanded_bytes=%llu\n",
           stride * sizeof(unsigned), (unsigned long long)payload[0], (unsigned long long)payload[1]);
    return 0;
}
