// Linked stereo sample-peak limiter. One worker, one reset per render.
#ifndef LIMITER_H
#define LIMITER_H
#include <simd/simd.h>
#include <math.h>
#include <stdint.h>

enum { LOOK = 96, LIMIT_DELAY = LOOK - 1 };
#define CEILING 0.86f

typedef struct {
    simd_float2 delay[LOOK];
    float smooth[LOOK], held;
    double sum;
    uint32_t head;
    float need[LOOK];
    uint32_t first, size, stamp[LOOK];
} Limiter;

static inline void limiter_reset(Limiter *l)
{
    *l = (Limiter){ .sum = LOOK, .held = 1 };
    for (int i = 0; i < LOOK; i++) l->smooth[i] = 1;
}

static inline float minimum_gain(Limiter *l, float need)
{
    // Monotone queue of active reductions. Unity needs no entry.
    if (l->size && l->head - l->stamp[l->first] >= LOOK) {
        l->first = (l->first + 1) % LOOK;
        l->size--;
    }
    if (need < 1) {
        while (l->size && l->need[(l->first + l->size - 1) % LOOK] >= need) l->size--;
        const uint32_t slot = (l->first + l->size++) % LOOK;
        l->need[slot] = need;
        l->stamp[slot] = l->head;
    }
    return l->size ? l->need[l->first] : 1;
}

static inline simd_float2 limit_peak(Limiter *l, simd_float2 x)
{
    const uint32_t i = l->head % LOOK;
    const float peak = fmaxf(fabsf(x.x), fabsf(x.y));
    const float least = minimum_gain(l, peak > CEILING ? CEILING / peak : 1);
    l->held = least < l->held ? least : l->held + 0.00030f * (least - l->held);

    // Every held gain in [n-95,n] includes the peak at n-95. Their mean
    // protects that sample, not the one at n-190. Accumulate in double.
    l->sum += (double)l->held - (double)l->smooth[i];
    l->smooth[i] = l->held;
    l->delay[i] = x;
    l->head++;
    return l->delay[l->head % LOOK] * (float)(l->sum / LOOK);
}
#endif
