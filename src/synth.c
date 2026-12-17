// Stage 1 placeholder: one string, plucked on every beat. It sounds one partial of D3 at a time,
// and the picture shows the same number of loops. The fifth partial (F sharp) stays away until the reveal.
// Stage 2 replaces this file and keeps the interface.
#include "synth.h"
#include "config.h"

#include <math.h>
#include <string.h>

#define ROOT_HZ   146.832f               // D3
#define VOICES    4                      // a pluck rings for up to four beats
#define TAU       6.28318530717958647692

static uint32_t position;                // absolute frame of the next sample

// Must match partial() in shader.metal.
static int partial_of(int beat)
{
    return beat * BEAT_SEC < REVEAL_SEC ? beat % 4 + 1 : beat % 5 + 1;
}

void synth_init(void)
{
    position = 0;
}

static float pluck(int beat, uint32_t age)
{
    const float  t     = (float)age / RATE;
    const int    n     = partial_of(beat);
    const double cycle = (double)age * ROOT_HZ * n / RATE;                // exact phase, no drift
    const float  phase = (float)((cycle - floor(cycle)) * TAU);
    const float  open  = 1.0f - expf(-t * 900.0f);                       // click-free attack
    const float  left  = (float)(VOICES * BEAT_FRAMES - age) / BEAT_FRAMES;
    const float  close = left < 1.0f ? left : 1.0f;                      // click-free end of the voice
    const float  tone  = sinf(phase) + 0.25f * sinf(2.0f * phase) * expf(-t * 9.0f);
    return 0.16f * open * close * expf(-t * 2.4f) * tone;
}

void synth_render(float *out, uint32_t frames)
{
    memset(out, 0, frames * 2 * sizeof *out);
    for (uint32_t i = 0; i < frames; i++, position++) {
        const int newest = (int)(position / BEAT_FRAMES);
        float mono = 0.0f;
        for (int v = 0; v < VOICES; v++) {
            const int beat = newest - v;
            if (beat >= 0 && beat < BEATS - 3)                            // the last beats ring out
                mono += pluck(beat, position - (uint32_t)beat * BEAT_FRAMES);
        }
        out[2 * i] = out[2 * i + 1] = mono;
    }
}
