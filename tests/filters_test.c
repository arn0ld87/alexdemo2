// Deliberately test private DSP mathematics without exposing a production API.
#include "../src/synth.c"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    for (int i = 0; i <= 100; i++) {
        const float f = i * .01f;
        assert(fabsf(interpolate(-1, 0, 1, 2, f) - f) < 1e-6f);
        // Fractional delay of a 1 kHz sinusoid. Bound both quadratures.
        const float w = TAU * 1000 / RATE;
        assert(fabsf(interpolate(-sinf(w), 0, sinf(w), sinf(2*w), f) - sinf(f*w)) < 5e-5f);
        assert(fabsf(interpolate(cosf(w), 1, cosf(w), cosf(2*w), f) - cosf(f*w)) < 5e-5f);
    }
    score_init();
    synth_init();
    Bank *banks[] = { &body, &reed, &treadle, &pawl, &glint };
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < MODES; j++) {
            const float a = banks[i]->a1[j], b = banks[i]->a2[j];
            assert(fabsf(b) < 1 && 1 - b > fabsf(a));   // both poles inside unit circle
        }
    float top = 0;
    for (int k = 0; k < TRACK_FRAMES; k += CONTROL) {
        const float t = (float)k / RATE;
        room_control(t);
        for (int i = 0; i < LINES; i++) assert(hall.gain[i] > 0 && hall.gain[i] < 1);
        for (int i = 0; i < BOW_COUNT; i++) {
            const float age = t - bows[i].beat * BEAT_SEC;
            if (age < 0 || age > bows[i].beats * BEAT_SEC + bows[i].release) continue;
            pull = score_tension(t);
            bow_control(i, age);
            const int highest = (int)fminf(90, floorf(17000 / (D3 * bows[i].ratio)));
            for (int j = 0; j < PLAYERS; j++) top = fmaxf(top, bowing[i].step[j] * RATE * highest);
        }
    }
    assert(top < RATE / 2);
    printf("filters: cubic phase, stable modal poles, room gain, bowed table upper bound %.1f Hz\n", top);
}
