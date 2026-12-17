// Production synth object, strict IEEE checks in this separate translation unit.
#include "../src/synth.h"
#include "../src/score.h"
#include "../src/limiter.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifdef __FAST_MATH__
#error signal checks need finite/NaN semantics
#endif

static void limiter_test(void)
{
    Limiter l;
    limiter_reset(&l);
    float history[LOOK] = {0};
    for (unsigned i = 0; i < 200000; i++) {
        const float x = i < 500 ? 0 : i == 999 ? -4 : i < 1050 ? 0 : i < 3000 ? 1.5f : 2 * sinf(i * .1234f);
        const simd_float2 y = limit_peak(&l, (simd_float2){x, -.25f * x});
        assert(isfinite(y.x) && fabsf(y.x) <= CEILING + 2e-7f);
        assert(y.x * -.25f == y.y);
        if (i < 999 + LIMIT_DELAY) assert(y.x == 0);
        if (i == 999 + LIMIT_DELAY) assert(fabsf(y.x + CEILING) < 2e-7f);
        history[i % LOOK] = fabsf(x) > CEILING ? CEILING / fabsf(x) : 1;
        float least = 1;
        for (unsigned j = 0; j < LOOK && j <= i; j++) least = fminf(least, history[j]);
        assert(least == (l.size ? l.need[l.first] : 1));
    }
}

int main(void)
{
    limiter_test();
    static float reference[2 * TRACK_FRAMES], block[2 * 4096];
    score_init();
    synth_init();
    synth_render(reference, TRACK_FRAMES);
    synth_init();
    const unsigned chunks[] = {1, 39, 40, 95, 96, 97, 511, 1000, 4096};
    for (unsigned i = 0, k = 0; i < TRACK_FRAMES; k++) {
        unsigned n = chunks[k % (sizeof chunks / sizeof *chunks)];
        if (n > TRACK_FRAMES - i) n = TRACK_FRAMES - i;
        synth_render(block, n);
        assert(!memcmp(reference + 2 * i, block, n * 2 * sizeof(float)));
        for (unsigned j = 0; j < n * 2; j++) assert(isfinite(block[j]) && fabsf(block[j]) <= CEILING + 2e-7f);
        i += n;
    }
    puts("DSP: silence, impulse, step, linked channels, scan equivalence, reset, whole track bit-identical across chunks");
}
