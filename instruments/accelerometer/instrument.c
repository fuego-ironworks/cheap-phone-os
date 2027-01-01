#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "instrument.h"

_Static_assert(sizeof(unsigned) == 4 && sizeof(float) == 4, "32-bit pixels and samples");

/* These are the only math operations needed by the pinned headers.
 * Compile with hardware floating point and FP contraction disabled. */
#define isfinite __builtin_isfinite
#define fabsf __builtin_fabsf

static inline float sqrtf(float value)
{
#if defined(__arm__)
    float result;
    __asm__("vsqrt.f32 %0, %1" : "=t"(result) : "t"(value));
    return result;
#elif defined(__SSE__)
    float result;
    __asm__("sqrtss %1, %0" : "=x"(result) : "x"(value));
    return result;
#else
    return __builtin_sqrtf(value);
#endif
}

/* Inputs to fmaxf are absolute values of finite coordinates. floorf is
 * used only on a nonnegative, bounded magnitude code. roundf rounds ties
 * away from zero. Split first to avoid rounding just under 0.5 up to 1. */
static inline float fmaxf(float a, float b) { return a > b ? a : b; }
static inline float floorf(float value) { return (float)(unsigned)value; }
static inline float roundf(float value)
{
    int whole = (int)value;
    float remainder = value - (float)whole;
    return (float)(whole + (remainder >= 0.5f) - (remainder <= -0.5f));
}

#include "model.inc"

struct instrument_surface {
    unsigned *bits;
    int32_t width, height, stride;
};

static size_t text_length(const char *text)
{
    size_t size = 0;
    while (text[size])
        ++size;
    return size;
}

/* Quantized components have absolute value <= 64. */
static void write_whole(char *text, unsigned value)
{
    if (value >= 10)
        *text++ = (char)('0' + value / 10);
    *text++ = (char)('0' + value % 10);
    *text = 0;
}

#include "font.inc"
#include "atlas.inc"
#include "drawing.inc"

int instrument_update(unsigned *pixels, unsigned width, unsigned height, unsigned stride,
                      float x, float y, float z, int reuse_title,
                      const unsigned *visible, unsigned *candidate)
{
    if (!pixels || (uintptr_t)pixels % sizeof(unsigned) ||
        width != 720 || height != 1280 || stride < width ||
        stride > UINT32_MAX / (1280 * sizeof(unsigned)))
        return 0;

    struct accelerometer_model model;
    struct physical_acceleration sample = { x, y, z }, reconstructed;
    if (accelerometer_model_accept(&model, sample) != COMPACT_ACCELERATION_ENCODE_OK)
        return 0;

    const struct compact_acceleration *code = &model.retained;
    *candidate = (unsigned)code->direction_low | (unsigned)code->direction_middle << 8 |
                 (unsigned)code->direction_high << 16 | (unsigned)code->magnitude << 24;
    if (visible && *candidate == *visible)
        return UNCHANGED;
    if (!accelerometer_model_reconstruct(&model, &reconstructed))
        return 0;

    float accelerations[3] = { reconstructed.x, reconstructed.y, reconstructed.z };
    struct sevenths_display_value values[3];
    for (int axis = 0; axis < 3; ++axis)
        if (!sevenths_display_quantize(accelerations[axis], &values[axis]))
            return 0;

    struct instrument_surface buffer = {
        pixels, (int32_t)width, (int32_t)height, (int32_t)stride
    };
#include "layout.inc"
    return 1;
}

int instrument_draw(unsigned *pixels, unsigned width, unsigned height, unsigned stride,
                    float x, float y, float z)
{
    unsigned candidate;
    return instrument_update(pixels, width, height, stride, x, y, z, 0, NULL, &candidate);
}
