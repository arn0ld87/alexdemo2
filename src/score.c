#include "score.h"
#include "config.h"

#include <math.h>
#include <stdlib.h>

Event score[SCORE_MAX];
int   score_length;

#define BAR(n) (((n) - 1) * BAR_SEC)

// Time, place, shaft. The first glint runs along the thread and plays the question of the piece: D A E B and a gap.
static const float ticks[][3] = {
    { 0.80f, -0.75f, 0 }, { 1.55f, -0.36f, 1 }, { 2.10f, 0.08f, 2 }, { 2.85f, 0.45f, 3 }, { 3.30f, 0.80f, 9 }, { 4.45f, -0.50f, 1 },
    { 4.90f, 0.32f, 2 },  { 5.75f, -0.15f, 0 }, { 6.10f, 0.66f, 3 }, { 6.95f, -0.82f, 2 }, { 7.20f, 0.22f, 1 }, { 7.95f, 0.52f, 3 },
    { 8.30f, -0.30f, 0 }, { 8.50f, 0.02f, 2 },  { 9.10f, -0.62f, 1 }, { 9.30f, 0.76f, 3 }, { 9.60f, 0.36f, 0 }, { 9.80f, -0.10f, 2 },
};
static const float slack[][3] = {                                  // time, shaft, strength
    { 0.80f, 0, 0.55f }, { 2.10f, 1, 0.50f }, { 3.75f, 0, 1.00f }, { 4.90f, 2, 0.60f }, { 5.30f, 1, 0.75f }, { 6.60f, 0, 0.85f },
    { 7.20f, 2, 0.60f }, { 7.65f, 3, 0.60f }, { 8.75f, 1, 0.85f }, { 9.50f, 2, 0.65f },
};
static const float clicks[] = { 10.0f, 11.9f, 13.1f, 14.7f, 15.6f, 16.25f, 16.875f, 17.5f, 18.125f, 18.75f };
static const float pulls[]  = { 0.10f, 0.09f, 0.09f, 0.08f, 0.07f, 0.05f, 0.04f, 0.04f, 0.04f, 0.04f };        // 0.64 in all
#define CLICKS (int)(sizeof clicks / sizeof *clicks)

int score_bar(float time)
{
    const int bar = (int)(time / BAR_SEC) + 1;
    return bar < 1 ? 1 : bar > BARS ? BARS : bar;
}

float score_root(int bar)
{
    switch (bar) {
        case 11: case 15: case 21: return 1.0f / 3.0f;             // G1
        case 12: case 13:          return 9.0f / 16.0f;            // E2
        case 14: case 16: case 17: case 22: return 3.0f / 8.0f;    // A1
        case 20:                   return 5.0f / 12.0f;            // B1
        default:                   return 0.5f;                    // D2
    }
}

// Pure intervals for the chord of the bar. B is a fifth above E or a third above G, never in between.
static float tuned(int shaft, int bar)
{
    static const float open[SHAFTS] = { 1.0f, 1.5f, 2.25f, 27.0f / 8.0f, 5.0f };
    const bool third = bar == 11 || bar == 15 || bar >= 18 ? bar != 22 && bar != 18 : false;
    return shaft == 3 && third ? 10.0f / 3.0f : open[shaft];
}

float score_tension(float t)
{
    if (t < BAR(9)) {
        float tension = 0.0f;
        for (int i = 0; i < CLICKS && t > clicks[i]; i++)          // each click pulls, with a small bounce
            tension += pulls[i] * (1.0f - expf((clicks[i] - t) * 22.0f) * cosf((t - clicks[i]) * 40.0f));
        return tension;
    }
    const float x = t - BAR(9);                                    // the jerk: 0.64 to 1 in 50 ms, overshoot, rest
    return 1.0f - 0.36f * expf(-15.0f * x) * cosf(30.0f * x);
}

static void add(Kind kind, float time, int shaft, int octave, float strength, float place)
{
    if (score_length == SCORE_MAX) abort();                        // a mistake in the score, not a runtime condition
    const int bar = score_bar(time + 0.001f);
    score[score_length++] = (Event){ .time = time, .strength = strength, .place = place, .kind = (uint8_t)kind,
                                     .shaft = (uint8_t)shaft, .octave = (int8_t)octave,
                                     .ratio = kind == PARTIAL ? (float)shaft : ldexpf(tuned(shaft % SHAFTS, bar), octave) };
}

// Small deviations in time and strength that repeat in every run. Nobody plucks like a machine.
static float human(int seed)
{
    const float x = sinf((float)seed * 12.9898f) * 43758.547f;
    return (x - floorf(x)) * 2.0f - 1.0f;
}

static void pluck(float time, int shaft, int octave, float strength)
{
    const int seed = score_length;
    add(PLUCK, time + 0.004f * (1.0f + human(seed)), shaft, octave, strength * (1.0f + 0.14f * human(seed + 77)),
        0.36f * (float)(shaft - 2) + 0.15f * human(seed + 31));
}

static void shot(float time, int shaft, float strength, float from, float length)
{
    add(SHOT, time, shaft, 0, strength, from);
    score[score_length - 1].length = length;
}

static void strum(float time, int shafts, float strength)
{
    for (int octave = -1; octave <= 1; octave++)
        for (int shaft = 0; shaft < shafts; shaft++)
            pluck(time + 0.0035f * (float)(shaft + (octave + 1) * shafts), shaft, octave, strength * (octave ? 0.7f : 1.0f));
}

static int by_time(const void *a, const void *b)
{
    const float x = ((const Event *)a)->time, y = ((const Event *)b)->time;
    return (x > y) - (x < y);
}

void score_init(void)
{
    const float eighth = BEAT_SEC / 2, sixteenth = BEAT_SEC / 4;
    score_length = 0;

    // 1 Emergence: glints, slack strings, the ratchet that finds the pulse.
    for (size_t i = 0; i < sizeof ticks / sizeof *ticks; i++) add(TICK, ticks[i][0], (int)ticks[i][2], 2, 0.6f + 0.3f * human((int)i), ticks[i][1]);
    for (size_t i = 0; i < sizeof slack / sizeof *slack; i++)
        for (int octave = 0; octave < 2; octave++) pluck(slack[i][0], (int)slack[i][1], octave, slack[i][2] * (octave ? 0.8f : 1.0f));
    for (int i = 0; i < CLICKS; i++) {
        add(RATCHET, clicks[i], 0, 0, i < 5 ? 0.9f : 0.6f + 0.06f * (float)(i - 5), 0.5f * human(i));
        pluck(clicks[i] + 0.012f, i % 4, i % 3 - 1, 0.42f + 0.03f * (float)i);
        pluck(clicks[i] + 0.045f, (i + 1) % 4, 0, 0.34f + 0.03f * (float)i);
    }

    // 2 Transformation. The jerk tunes everything.
    shot(BAR(9), 0, 1.0f, -1.0f, 0.35f);
    add(BEAT, BAR(9), 0, 0, 1.0f, 0.0f);
    add(TREADLE, BAR(9), 0, 0, 1.0f, 0.0f);
    strum(BAR(9), 4, 1.0f);

    // The harp: D A E B reaches for a fifth note. On beat 3 there is a gap instead.
    static const int8_t answer[3][3][2] = { { { 1, 1 }, { 2, 1 }, { 3, 0 } }, { { 2, 1 }, { 1, 1 }, { 2, 0 } }, { { 1, 1 }, { 2, 1 }, { 3, 1 } } };
    for (int b = 0; b < 3; b++) {
        const float bar = BAR(9 + b);
        for (int k = b ? 0 : 1; k < 4; k++) pluck(bar + (float)k * eighth, k, 0, 0.62f + 0.06f * (float)k);
        if (b) pluck(bar, 0, -1, 0.6f);
        add(TICK, bar + 4 * eighth, 9, 0, 0.5f, 0);                                                          // the gap is heard: a string that does not speak
        for (int k = 0; k < 3; k++) pluck(bar + (float)(5 + k) * eighth, answer[b][k][0], answer[b][k][1], 0.40f + 0.05f * (float)(k + b));
    }

    // Weaving. Shot on the beat, reed on two and four, then twice and four times as fast.
    int pick = 0;
    for (int bar = 12; bar <= 15; bar++) {
        const int   beats = bar < 14 ? 2 : bar == 14 ? 4 : 8;
        const float step  = BAR_SEC / (float)beats;
        for (int k = 0; k < beats; k++, pick++) {
            const float packed = BAR(bar) + step * ((float)k + (bar < 14 ? 0.5f : 0.0f));
            const float flight = bar < 14 ? 2.0f * eighth : bar == 14 ? eighth : sixteenth;
            shot(packed - flight, pick % 4, bar < 14 ? 0.7f : 0.45f, pick % 2 ? 1.0f : -1.0f, 0.55f * flight);
            add(BEAT, packed, pick % 4, 0, bar < 14 ? 0.85f : k % 2 ? 0.8f : 0.6f, 0.0f);
        }
        for (int k = 0; k < 2; k++) add(TREADLE, BAR(bar) + (float)k * BAR_SEC / 2, 0, 0, k ? 0.6f : 0.8f, 0.0f);
        static const int tresillo[] = { 0, 3, 6, 8, 11, 14 };
        for (int k = 0; k < 6; k++)
            add(RATCHET, BAR(bar) + (float)tresillo[k] * sixteenth, 0, 0, (k % 3 ? 0.22f : 0.34f) + 0.03f * (float)(bar - 12), k % 2 ? 0.45f : -0.45f);
        for (int k = 0; k < (bar == 15 ? 16 : 8); k++) {
            const float time = BAR(bar) + (float)k * (bar == 15 ? sixteenth : eighth);
            if (bar < 14) pluck(time, k / 4, k % 2, k % 4 ? 0.42f : 0.6f);                   // plain weave: D and A only
            else          pluck(time, k % 4, (k / 4) % 2, (k % 4 ? 0.42f : 0.58f));          // twill: D A E B
        }
    }

    // The reed accelerates from 3.2 to 110 strokes per second and becomes the note A2.
    const float growth = logf(110.0f / 3.2f) / (2 * BAR_SEC);
    for (int n = 0; n < 151; n++) {
        const float time = BAR(16) + logf(1.0f + (float)n * growth / 3.2f) / growth;
        const float rate = 3.2f * expf(growth * (time - BAR(16)));
        add(BEAT, time, n % 4, 0, 0.95f * 3.2f / rate, 0.0f);
        if (n && rate < 14.0f) shot(time - 0.5f / rate, n % 4, 0.4f, n % 2 ? 1.0f : -1.0f, 0.4f / rate);
    }
    for (int k = 0; k < 24; k++) pluck(BAR(16) + (float)k * sixteenth, k % 4, (k / 4) % 2, 0.5f - 0.012f * (float)k);
    for (int k = 0; k < 2; k++) add(TREADLE, BAR(16 + k), 0, 0, 0.9f, 0.0f);

    // Dark. Four strings, four letters, and the question stays open.
    for (int k = 0; k < 4; k++) pluck(BAR(18) + (float)k * BEAT_SEC, k, 0, 0.62f + 0.04f * (float)k);

    // 3 Resolution: the fifth thread. The satin order of the shafts is the row D E F# A B.
    add(BEAT, BAR(19), 4, 0, 1.0f, 0.0f);
    add(TREADLE, BAR(19), 4, 0, 1.0f, 0.0f);
    strum(BAR(19), 5, 1.0f);
    static const int8_t satin[SHAFTS] = { 0, 2, 4, 1, 3 }, close[SHAFTS] = { 1, 1, 0, 0, -1 };
    for (int k = 1; k < 5 * 16; k++) {
        const int   shaft = k < 32 ? satin[k % 5] : satin[4 - k % 5];                        // backwards from 50.0 s
        const float swell = 0.46f + 0.10f * (float)(k / 16 < 4 ? k / 16 : 2) / 3.0f + (k % 5 == 0 ? 0.14f : 0.0f);
        const float time  = BAR(19) + (float)k * sixteenth;
        pluck(time, shaft, close[shaft], swell);
        if (k >= 32 && k % 5 == 0) pluck(time, shaft, close[shaft] + 1, 0.34f);
    }
    for (int bar = 20; bar <= 23; bar++) {
        shot(BAR(bar), 0, 0.5f, bar % 2 ? 1.0f : -1.0f, 0.5f);
        for (int k = 0; k < 4; k++) {
            const bool calm = bar == 23 && k;
            if (!calm) add(k % 2 ? BEAT : TREADLE, BAR(bar) + (float)k * BEAT_SEC, 0, 0, k % 2 ? 0.60f : 0.75f, 0.0f);
        }
        if (bar < 23) add(TREADLE, BAR(bar) + 2.5f * BEAT_SEC, 0, 0, 0.5f, 0.0f);
        for (int k = 0; k < 16 && bar < 23; k++)
            add(RATCHET, BAR(bar) + (float)k * sixteenth, 0, 0, k % 8 % 3 ? 0.10f : 0.22f, k % 2 ? 0.55f : -0.55f);
    }

    // The last thread: partials 5, 4, 3, 2 of D, one per beat, then the open string that began at 3.75 s.
    add(RATCHET, BAR(24), 0, 0, 0.5f, 0.0f);
    for (int k = 0; k < 4; k++) add(PARTIAL, BAR(24) + (float)k * BEAT_SEC, 5 - k, 0, 0.7f, 0.0f);
    add(PLUCK, BAR(25), 0, 0, 0.9f, 0.0f);

    qsort(score, (size_t)score_length, sizeof *score, by_time);
}
