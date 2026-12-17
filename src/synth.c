// All instruments are threads under tension: plucked strings (waveguides), bowed strings (ensembles of wavetable
// players), a thick bowed cord as bass, and the loom itself as percussion (modal resonators).
// Everything is computed sample by sample from the score, from front to back.
#include "synth.h"
#include "config.h"
#include "score.h"

#include <math.h>
#include <simd/simd.h>
#include <stdbool.h>
#include <string.h>

typedef simd_float2 Stereo;

#define D3       146.832f
#define TAU      6.28318530718f
#define CONTROL  40                            // frames between two updates of the slow parameters
#define LOOK     96                            // look-ahead of the limiter
#define BUSES    6

enum { STRINGS, BOWS, BASS, LOOM, RUB, TONES };

static const float mix_level[BUSES] = { 1.0f, 1.28f, 1.65f, 1.35f, 1.0f, 0.9f };
static const float mix_send[BUSES]  = { 0.30f, 0.34f, 0.05f, 0.16f, 0.22f, 0.55f };

#ifdef DEBUG_BUILD
#include <stdlib.h>
static unsigned solo = ~0u;                    // SOLO=1,2,4... renders single buses for balancing
#endif

// MARK: helpers

static uint32_t seed;
static inline float white(void)
{
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return (float)(int32_t)seed * 0x1p-31f;
}
static inline float  clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float  smooth(float a, float b, float x) { x = clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
static inline Stereo pan(float place, float gain)
{
    const float angle = (clamp(place, -1, 1) + 1) * 0.25f * (float)M_PI;
    return (Stereo){ cosf(angle), sinf(angle) } * gain;
}

// Pitch of a thread under tension, relative to its final note: 790 cents too low when it hangs loose, then it rises as the
// square root of the pull. Everything that sounds before the jerk follows this one curve.
static float pitch_of(float tension) { return sqrtf(0.4f + 0.6f * powf(fmaxf(tension, 0), 1.6f)); }

// Straight lines between points { time, value }.
static float curve(const float (*p)[2], float t)
{
    while (p[1][0] < t) p++;
    return t <= p[0][0] ? p[0][1] : p[0][1] + (p[1][1] - p[0][1]) * (t - p[0][0]) / (p[1][0] - p[0][0]);
}

// MARK: plucked strings

#define LINE 4096
typedef struct {
    float    line[2][LINE];                    // two polarisations, slightly apart in pitch and decay
    float    memory[2], in[2], out[2];         // loop filters
    float    delay[2], loss[2], damp;
    float    hz, energy;
    Stereo   side[2];
    uint32_t head;
} String;

static String strings[SHAFTS][4];              // octaves -1 to 2
#define STIFF -0.28f

// Follows the tension: slack strings are low, short and dull.
static void string_tune(String *s, float tension)
{
    const float firm = smooth(0.35f, 0.98f, tension), hz = s->hz * pitch_of(tension);
    s->damp = 0.5f - 0.37f * firm;
    for (int p = 0; p < 2; p++) {
        const float decay = (0.75f + (p ? 1.5f : 3.0f) * firm * powf(D3 / s->hz, 0.45f));
        s->delay[p] = RATE / (hz * (p ? 1.0007f : 1.0f)) - s->damp - (1 - STIFF) / (1 + STIFF);
        s->loss[p]  = powf(10.0f, -3.0f / (decay * hz));
    }
}

static void string_pluck(String *s, const Event *e, float tension)
{
    static float burst[LINE];
    const int   period = (int)s->delay[0];
    const bool  open   = e->time >= REVEAL_SEC && e->shaft % 2 == 0;
    const int   comb   = (int)((float)period * (open ? 0.13f : 0.2f));                  // 1/5 silences the fifth partial
    const float width  = (0.00010f + 0.00036f * (1 - e->strength) + 0.0016f * (1 - smooth(0.3f, 1, tension))) * RATE;
    float       low    = 0;
    for (int n = 0; n < period; n++) {                                                  // finger pulse and skin noise
        const float x     = (float)n / (2 * width);
        const float pulse = x < 1 ? 0.5f - 0.5f * cosf(TAU * x) : 0;
        low += 0.22f * (white() - low);
        burst[n] = pulse * 1.5f + low * 0.55f * expf(-(float)n / (0.0035f * RATE));
    }
    static const float loud[][2] = { { 0, .13f }, { 3.7f, .15f }, { 9.9f, .18f }, { 10, .12f }, { 18.8f, .22f }, { 19.9f, .42f }, { 27, .42f }, { 37, .36f },
                                     { 42, .34f }, { 42.5f, .34f }, { 44.9f, .40f }, { 45, .46f }, { 45.1f, .27f }, { 57, .30f }, { 60, .5f }, { 99, .5f } };
    const float level = curve(loud, e->time) * e->strength * powf(D3 / s->hz, 0.12f);
    for (int p = 0; p < 2; p++)
        for (int n = 0; n < period; n++) {
            float *cell = &s->line[p][(s->head - (uint32_t)period + (uint32_t)n) & (LINE - 1)];
            *cell = *cell * 0.35f + level * (p ? 0.55f : 1.0f) * (burst[n] - (n >= comb ? burst[n - comb] : 0));
        }
    s->side[0] = pan(e->place, 1), s->side[1] = pan(e->place * 0.5f + (e->place < 0 ? 0.35f : -0.35f), 1);
    s->energy  = 1;
}

static inline Stereo string_run(String *s)
{
    Stereo sum = 0;
    for (int p = 0; p < 2; p++) {
        const float    at = (float)LINE + (float)(s->head & (LINE - 1)) - s->delay[p];
        const uint32_t i  = (uint32_t)at;
        const float    f  = at - (float)i, *line = s->line[p];
        const float a = line[(i - 1) & (LINE - 1)], b = line[i & (LINE - 1)], c = line[(i + 1) & (LINE - 1)], d = line[(i + 2) & (LINE - 1)];
        const float x = b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
        const float y = s->loss[p] * ((1 - s->damp) * x + s->damp * s->memory[p]);      // brightness fades first
        const float z = STIFF * (y - s->out[p]) + s->in[p];                             // slight stiffness
        s->memory[p] = x, s->in[p] = y, s->out[p] = z;
        s->line[p][s->head & (LINE - 1)] = z;
        sum += s->side[p] * x;
        s->energy += 0.0002f * (x * x - s->energy);
    }
    s->head++;
    return sum;
}

// MARK: modal resonators, for the body of the instrument and for the loom

#define MODES 8
typedef struct { float a1[MODES], a2[MODES], b[MODES]; Stereo y1[MODES], y2[MODES]; } Bank;

static void bank_set(Bank *bank, const float (*mode)[3])                                // hz, decay to -60 dB, gain
{
    for (int i = 0; i < MODES; i++) {
        const float w = TAU * mode[i][0] / RATE, r = powf(10.0f, -3.0f / (mode[i][1] * RATE));
        bank->a1[i] = 2 * r * cosf(w), bank->a2[i] = -r * r, bank->b[i] = sinf(w) * mode[i][2];
    }
}

static inline Stereo bank_run(Bank *bank, Stereo x)
{
    Stereo sum = 0;
    for (int i = 0; i < MODES; i++) {
        const Stereo y = bank->a1[i] * bank->y1[i] + bank->a2[i] * bank->y2[i] + bank->b[i] * x;
        bank->y2[i] = bank->y1[i], bank->y1[i] = y;
        sum += y;
    }
    return sum;
}

static Bank body, reed, treadle, pawl, glint;
static const float body_modes[MODES][3] = { { 98, .10f, .012f }, { 187, .12f, .016f }, { 268, .10f, .014f }, { 392, .08f, .014f }, { 560, .06f, .016f }, { 845, .045f, .018f }, { 1290, .03f, .022f }, { 2150, .02f, .03f } };
static const float reed_modes[MODES][3] = { { 172, .19f, 1 }, { 236, .13f, .75f }, { 331, .10f, .55f }, { 462, .075f, .5f }, { 705, .055f, .42f }, { 1060, .04f, .36f }, { 1690, .028f, .28f }, { 2600, .018f, .2f } };
static const float treadle_modes[MODES][3] = { { 55, .22f, .7f }, { 73.4f, .24f, .9f }, { 110, .19f, 1 }, { 165, .13f, .9f }, { 220, .09f, .65f }, { 330, .06f, .45f }, { 520, .035f, .3f }, { 840, .02f, .2f } };
static const float pawl_modes[MODES][3] = { { 742, .05f, .35f }, { 1180, .055f, .6f }, { 1765, .05f, 1 }, { 2640, .042f, .85f }, { 3490, .032f, .65f }, { 4700, .022f, .4f }, { 6100, .015f, .3f }, { 380, .04f, .2f } };
static const float glint_modes[MODES][3] = { { 1900, .03f, .3f }, { 2900, .022f, .6f }, { 4300, .018f, 1 }, { 5600, .013f, .8f }, { 7400, .010f, .5f }, { 9300, .007f, .35f }, { 1240, .03f, .15f }, { 640, .03f, .1f } };

// Hits that excite the resonators: a soft pulse and a burst of fibre noise.
typedef struct { Bank *bank; Stereo side; float age, width, noise, fade, low; } Hit;
#define HITS 24
static Hit hits[HITS];
static int next_hit;

static void hit(Bank *bank, float place, float gain, float width_ms, float noise, float fade_ms, float late_ms)
{
    hits[next_hit++ % HITS] = (Hit){ bank, pan(place, gain), -late_ms * 0.001f * RATE, width_ms * 0.001f * RATE, noise, fade_ms * 0.001f * RATE, 0 };
}

// MARK: bowed strings

#define TABLE   2048
#define PLAYERS 7
typedef struct { float beat, beats, ratio, level, place, attack, release, bright; } Bow;

// Beats count from 0. Attack and release in seconds, brightness in Hz.
static const Bow bows[] = {
    { 0, 30.96f, 1, .058f, -.2f, 3.2f, .02f, 900 },        { 0.8f, 30.16f, .5f, .050f, .1f, 3, .02f, 700 },                // loose, they converge
    { 4, 26.96f, 1.5f, .060f, .3f, 5, .02f, 1000 },        { 8, 22.96f, 2.25f, .054f, -.5f, 5, .02f, 1300 },
    { 14, 16.96f, 3.375f, .050f, .5f, 4, .02f, 1800 },     { 20, 10.96f, 4.5f, .046f, -.1f, 4, .02f, 2600 },
    { 46, 6.2f, 1.125f, .050f, -.4f, 2.4f, .5f, 1500 }, { 48, 4.2f, 1.6875f, .042f, .4f, 1.8f, .5f, 1600 },                 // E
    { 52, 4.1f, 1.5f, .058f, -.4f, .5f, .4f, 1800 },    { 52, 4.1f, 2.25f, .052f, .4f, .7f, .4f, 1900 },                    // A
    { 56, 4.1f, 4/3.f, .064f, -.5f, .4f, .4f, 2100 },   { 56, 4.1f, 2, .058f, .1f, .5f, .4f, 2200 }, { 56, 4.1f, 10/3.f, .052f, .5f, .8f, .4f, 2500 },
    { 60, 8, .75f, .085f, 0, 3.2f, .02f, 2600 },        { 60, 8, 1.5f, .075f, -.5f, 3.6f, .02f, 3400 }, { 60, 8, 2.25f, .070f, .5f, 4, .02f, 4200 },
    { 60, 6.06f, 4, .090f, .1f, 2.6f, .08f, 5200 },     { 66, 2, 3.75f, .105f, .1f, .06f, .02f, 6800 },                     // D resolves to C sharp
    { 63, 5, 4.5f, .062f, -.3f, 2.2f, .02f, 6800 },     { 65, 3, 6, .060f, .4f, 1.2f, .02f, 8200 },

    { 72, 4.06f, 1, .085f, -.5f, .05f, .30f, 3000 },    { 72, 4.06f, 1.5f, .075f, .4f, .06f, .30f, 3200 }, { 72, 4.06f, 2, .070f, -.2f, .06f, .30f, 3600 },
    { 72, 4.06f, 2.5f, .075f, .3f, .05f, .30f, 4000 },  { 72, 4.06f, 3, .060f, -.4f, .08f, .30f, 4200 },                   // D
    { 76, 4.06f, 5/6.f, .085f, -.5f, .07f, .30f, 2800 },{ 76, 4.06f, 1.25f, .070f, .4f, .08f, .30f, 3200 }, { 76, 4.06f, 5/3.f, .070f, -.2f, .08f, .30f, 3600 },
    { 76, 4.06f, 2, .065f, .3f, .08f, .30f, 3900 },     { 76, 4.06f, 2.5f, .065f, -.4f, .10f, .30f, 4200 },                // B minor
    { 80, 4.06f, 2/3.f, .085f, -.5f, .07f, .30f, 2800 },{ 80, 4.06f, 1, .075f, .4f, .08f, .30f, 3200 }, { 80, 4.06f, 5/3.f, .075f, -.2f, .08f, .30f, 3800 },
    { 80, 4.06f, 2, .070f, .3f, .08f, .30f, 4100 },     { 80, 4.06f, 8/3.f, .070f, -.4f, .10f, .30f, 4500 },               // G
    { 84, 4.06f, .75f, .085f, -.5f, .07f, .30f, 3000 }, { 84, 4.06f, 1.125f, .080f, .4f, .08f, .30f, 3400 }, { 84, 4.06f, 1.5f, .075f, -.2f, .08f, .30f, 3900 },
    { 84, 4.06f, 2.25f, .075f, .3f, .08f, .30f, 4300 }, { 84, 4.06f, 3, .070f, -.4f, .10f, .30f, 4800 },                   // A
    { 88, 4.6f, 1, .095f, -.5f, .06f, 1.3f, 3200 },     { 88, 4.6f, 1.5f, .080f, .4f, .07f, 1.3f, 3500 }, { 88, 4.6f, 2, .080f, -.2f, .07f, 1.4f, 4000 },
    { 88, 4.6f, 2.5f, .085f, .3f, .07f, 1.5f, 4400 },   { 88, 4.6f, 3, .070f, -.4f, .08f, 1.5f, 4800 }, { 88, 4.6f, 5, .060f, .2f, .10f, 1.6f, 5600 },

    { 72, 2.1f, 5, .170f, 0, .035f, .16f, 6200 },       { 72, 2.1f, 2.5f, .120f, .1f, .04f, .16f, 4600 },                  // F#
    { 74, 2.1f, 4.5f, .150f, 0, .07f, .16f, 5600 },     { 74, 2.1f, 2.25f, .110f, .1f, .07f, .16f, 4400 },                 // E
    { 76, 2.1f, 4, .155f, 0, .07f, .16f, 5600 },        { 76, 2.1f, 2, .110f, .1f, .07f, .16f, 4400 },                     // D
    { 78, 2.1f, 5, .165f, 0, .06f, .16f, 6400 },        { 78, 2.1f, 2.5f, .115f, .1f, .07f, .16f, 4800 },                  // F#
    { 80, 2.1f, 20/3.f, .150f, 0, .05f, .16f, 7400 },   { 80, 2.1f, 10/3.f, .150f, .1f, .05f, .16f, 5600 },                // B
    { 82, 2.1f, 6, .140f, 0, .07f, .16f, 7000 },        { 82, 2.1f, 3, .140f, .1f, .07f, .16f, 5400 },                     // A
    { 84, 2.1f, 8, .135f, 0, .06f, .16f, 8200 },        { 84, 2.1f, 4, .165f, .1f, .06f, .16f, 6200 },                     // D
    { 86, 2.1f, 7.5f, .135f, 0, .06f, .16f, 8200 },     { 86, 2.1f, 3.75f, .165f, .1f, .06f, .16f, 6200 },                 // C#
    { 88, 4.7f, 8, .130f, 0, .06f, 1.5f, 8600 },        { 88, 4.7f, 4, .170f, .1f, .06f, 1.6f, 6600 },                     // D
};
#define BOWS_COUNT (int)(sizeof bows / sizeof *bows)

static float tables[BOWS_COUNT][TABLE + 1];
typedef struct { float phase[PLAYERS], step[PLAYERS], rate[PLAYERS]; Stereo side[PLAYERS], low1, low2, air; float envelope; } Bowing;
static Bowing bowing[BOWS_COUNT];
static float  pull;                            // the tension as the bows follow it, with a short slide

// Spectrum of one bowed string: a saw shaped by the wooden body, without the fifth partial before the reveal.
static void build_table(float *table, float hz, float tilt, bool fifth, const float *partials)
{
    memset(table, 0, (TABLE + 1) * sizeof *table);
    float sum = 0;
    for (int n = 1; n <= 90 && (float)n * hz < 17000; n++) {
        const float f = (float)n * hz;
        float gain = powf((float)n, -tilt) * (0.55f + 0.8f * expf(-powf((f - 290) / 110, 2)) + 0.6f * expf(-powf((f - 520) / 160, 2))
                   + 0.5f * expf(-powf((f - 1150) / 380, 2)) + 1.5f * expf(-powf((f - 2700) / 1100, 2))) / (1 + powf(f / 9500, 4));
        if (partials) gain = n <= 16 ? partials[n - 1] : 0;
        if (n % 5 == 0 && !fifth) gain = 0;
        sum += gain * gain;
        const float turn = TAU * (float)n / TABLE, c = 2 * cosf(turn);                  // sine by recurrence
        float before = -sinf(turn), now = 0;
        for (int i = 0; i < TABLE; i++) {
            table[i] += gain * now;
            const float next = c * now - before;
            before = now, now = next;
        }
    }
    for (int i = 0; i < TABLE; i++) table[i] /= sqrtf(sum);
    table[TABLE] = table[0];
}

static void bow_start(int index)
{
    const Bow *bow = &bows[index];
    Bowing    *b   = &bowing[index];
    for (int i = 0; i < PLAYERS; i++) {
        b->phase[i] = 0.5f + 0.5f * white();
        b->rate[i]  = 5.1f + 0.5f * white();
        b->side[i]  = pan(bow->place + 0.6f * ((float)i - 3) / 3, 0.42f);
    }
}

static void bow_control(int index, float age)
{
    const Bow  *bow = &bows[index];
    Bowing     *b   = &bowing[index];
    const float cents = 11 * smooth(0.15f, 0.9f, age);                                  // vibrato grows into the note
    // Before the jerk the players are too low and apart from each other. Every click of the ratchet pulls the chord up.
    const float t = bow->beat * BEAT_SEC + age, loose = t < 20 ? 1 - smooth(3, 18.6f, t) : 0;
    const float slack = t < 20 ? 1200 * log2f(pitch_of(pull)) + loose * 75 * sinf((float)index * 2.1f + 0.8f + 0.23f * t) : 0;
    for (int i = 0; i < PLAYERS; i++) {
        const float drift = slack + (7.0f + 26 * loose) * sinf(age * (0.31f + 0.13f * (float)i) + 2.4f * (float)i) + (2.4f + 9 * loose) * ((float)i - 3);
        const float wave  = cents * sinf(TAU * b->rate[i] * age + 1.7f * (float)i);
        b->step[i] = bow->ratio * D3 / RATE * exp2f((drift + wave) / 1200);
    }
    const float length = bow->beats * BEAT_SEC;
    b->envelope = smooth(0, bow->attack, age) * (1 - smooth(length, length + bow->release, age)) * (1 + 0.05f * sinf(1.9f * age + (float)index));
}

static inline Stereo bow_run(int index)
{
    Bowing      *b = &bowing[index];
    const float *table = tables[index];
    Stereo       sum = 0;
    for (int i = 0; i < PLAYERS; i++) {
        b->phase[i] += b->step[i];
        b->phase[i] -= (float)(int)b->phase[i];
        const float x = b->phase[i] * TABLE;
        const int   k = (int)x;
        sum += b->side[i] * (table[k] + (x - (float)k) * (table[k + 1] - table[k]));
    }
    const Stereo hiss = { white(), white() };
    const float  cut  = 1 - expf(-TAU * bows[index].bright * (0.45f + 1.1f * b->envelope) / RATE);
    b->air  += 0.30f * (hiss - b->air);
    sum     += (hiss - b->air) * 0.034f;                                                // hair on silk
    b->low1 += cut * (sum - b->low1);
    b->low2 += cut * (b->low1 - b->low2);
    return (b->low1 * 0.35f + b->low2 * 0.65f) * b->envelope * bows[index].level;
}

// MARK: bass, the thick cord

typedef struct { float beat, beats, level; } Cord;
static const Cord cords[] = {
    { 32, 7.6f, 1 }, { 40, 3.8f, .85f },
    { 44, 1.4f, .8f }, { 45.5f, 1.4f, .62f }, { 47, .9f, .6f }, { 48, 1.4f, .8f }, { 49.5f, 1.4f, .65f }, { 51, .9f, .65f },
    { 52, 1.4f, .85f }, { 53.5f, 1.4f, .68f }, { 55, .9f, .68f }, { 56, 1.4f, .88f }, { 57.5f, 1.4f, .72f }, { 59, .9f, .72f },
    { 60, 7.9f, .8f },
    { 72, 3.9f, 1.1f }, { 76, 1.4f, 1 }, { 77.5f, 1.4f, .8f }, { 79, .9f, .75f }, { 80, 1.4f, 1 }, { 81.5f, 1.4f, .8f }, { 83, .9f, .75f },
    { 84, 1.4f, 1 }, { 85.5f, 1.4f, .85f }, { 87, .9f, .8f }, { 88, 5, 1.1f },
};
#define CORDS (int)(sizeof cords / sizeof *cords)
static float cord_tables[2][TABLE + 1];
static float cord_gain, cord_step, cord_phase, cord_low, cord_cut, cord_aim;
static const float *cord_table = cord_tables[0];

static void cord_control(float beat)
{
    int i = CORDS - 1;
    while (i >= 0 && cords[i].beat > beat) i--;
    const float age = i < 0 ? 0 : (beat - cords[i].beat) * BEAT_SEC, length = i < 0 ? 0 : cords[i].beats * BEAT_SEC;
    const bool  on  = i >= 0 && age < length;
    cord_aim = on ? cords[i].level * (0.62f + 0.38f * expf(-age * 5)) : 0;
    cord_cut = 1 - expf(-TAU * (520 + 2400 * expf(-age * 9)) / RATE);
    if (!on) return;
    const int bar = (int)cords[i].beat / 4 + 1;
    cord_step  = score_root(bar) * D3 / RATE;
    cord_table = cord_tables[bar >= 19 || score_root(bar) < 0.34f];            // no F# before the reveal, but a warm B over G
}

static inline float cord_run(void)
{
    cord_gain  += (cord_aim > cord_gain ? 0.0035f : 0.0010f) * (cord_aim - cord_gain);
    cord_phase += cord_step;
    cord_phase -= (float)(int)cord_phase;
    const float x = cord_phase * TABLE;
    const int   k = (int)x;
    const float y = cord_table[k] + (x - (float)k) * (cord_table[k + 1] - cord_table[k]);
    cord_low += cord_cut * (y - cord_low);
    return (0.35f * y + 0.65f * cord_low) * cord_gain * 0.17f;
}

// MARK: silk on silk, a noise that turns into strings as its resonances narrow

#define RUBS 8
static Stereo rub_a[RUBS], rub_b[RUBS];
static float  rub_g[RUBS], rub_k[RUBS], rub_level[RUBS], rub_gain, rub_base, stroke, stroke_aim, grain;

static void rub_control(float t, float tension)
{
    static const float gain[][2] = { { 0, .5f }, { 1.6f, .8f }, { 9, 1.5f }, { 16, 6 }, { 19.36f, 15 }, { 19.375f, 0 }, { 20, 0 },
                                     { 20.6f, 7 }, { 30, 6 }, { 37.5f, 9 }, { 42.4f, 24 }, { 42.49f, 0 }, { 45, 0 }, { 45.2f, 9 },
                                     { 56, 9 }, { 58.5f, 4 }, { 60, 1 }, { 61, 0 }, { 99, 0 } };
    static const float cloth[RUBS]  = { 260, 410, 640, 930, 1350, 1900, 2600, 3500 };
    static const float string[RUBS] = { 1, 1.5f, 2, 2.25f, 3, 4.5f, 4, 6 };
    const float order = smooth(6, 20, t), q = 0.9f * powf(190, order);
    for (int i = 0; i < RUBS; i++) {
        const float ratio = t >= REVEAL_SEC && i == 5 ? 5 : string[i];
        const float hz    = cloth[i] * powf(ratio * D3 * sqrtf(fmaxf(tension, 0.25f)) / cloth[i], order);
        rub_g[i]     = tanf((float)M_PI * hz / RATE);
        rub_k[i]     = 1 / q;
        rub_level[i] = 0.016f * sqrtf(q) * sqrtf(400 / hz) * (i > 4 ? 0.7f : 1);
    }
    stroke_aim *= 1 - CONTROL / (0.45f * RATE);
    rub_gain = curve(gain, t);
    rub_base = 0.05f + 0.28f * smooth(9, 19, t);                               // single strokes first, later a steady bow
}

static inline Stereo rub_run(void)
{
    stroke += 0.0009f * (stroke_aim - stroke);
    grain  += 0.006f * (white() - grain);
    const float  touch = rub_gain * (rub_base + stroke) * (0.92f + 40 * grain * grain);
    const Stereo in    = (Stereo){ white(), white() };
    Stereo       sum   = 0;
    for (int i = 0; i < RUBS; i++) {                                           // state variable band-passes
        const float  g = rub_g[i], a = 1 / (1 + g * (g + rub_k[i]));
        const Stereo v = a * (rub_a[i] + g * (in - rub_b[i])), w = rub_b[i] + g * v;
        rub_a[i] = 2 * v - rub_a[i], rub_b[i] = 2 * w - rub_b[i];
        sum += v * (rub_k[i] * rub_level[i]);
    }
    return sum * touch * 2.2f;
}

// MARK: the weft, a hiss that crosses the stereo image

typedef struct { float age, length, gain, from; Stereo a, b; } Weft;
static Weft wefts[6];
static int  next_weft;

static inline Stereo weft_run(Weft *w)
{
    if (w->age >= w->length) return 0;
    const float x = w->age / w->length, arc = 4 * x * (1 - x);
    const float g = tanf((float)M_PI * (900 + 5200 * arc * (0.4f + 0.6f * x)) / RATE), k = 0.75f, a = 1 / (1 + g * (g + k));
    w->age += 1;
    const float  in = white();
    const Stereo v = a * (w->a + g * (in - w->b)), u = w->b + g * v;
    w->a = 2 * v - w->a, w->b = 2 * u - w->b;
    const float place = w->from * (1 - 2 * x);
    return v * (Stereo){ sqrtf(0.5f - 0.5f * place), sqrtf(0.5f + 0.5f * place) } * (w->gain * arc * sqrtf(arc) * 0.16f);
}

// MARK: single tones, for the glints on the first thread and for the partials of the last one

#define TONES_MAX 12
static struct { float hz, age, level, decay; Stereo side; } tones[TONES_MAX];
static int next_tone;

static void tone(float hz, float level, float decay, float place)
{
    tones[next_tone].hz = hz, tones[next_tone].age = 0, tones[next_tone].level = level;
    tones[next_tone].decay = decay, tones[next_tone].side = pan(place, 1.414f);
    next_tone = (next_tone + 1) % TONES_MAX;
}

static inline Stereo tone_run(void)
{
    Stereo sum = 0;
    for (int i = 0; i < TONES_MAX; i++) {
        if (tones[i].level == 0) continue;
        const float t = tones[i].age / RATE, cycle = t * tones[i].hz, turn = TAU * (cycle - floorf(cycle));
        const float fade = expf(-t * tones[i].decay);
        sum += tones[i].side * (tones[i].level * (1 - expf(-t * 160)) * fade * (sinf(turn) + 0.16f * sinf(2 * turn) * fade * fade + 0.05f * sinf(3 * turn) * expf(-t * 9)));
        tones[i].age += 1;
        if (fade < 1e-5f) tones[i].level = 0;
    }
    return sum * 0.20f;
}

// MARK: room, a feedback network of eight lines

#define LINES 8
#define ROOM  8192
static const int   lengths[LINES] = { 1129, 1327, 1559, 1811, 2053, 2311, 2591, 2887 };
static float       room[LINES][ROOM], room_low[LINES], room_high[LINES], room_gain[LINES], room_sway[LINES];
static float       spread[4][1024];
static Stereo      early[4096];
static uint32_t    room_head;

static void room_control(float t)
{
    static const float seconds[][2] = { { 0, .4f }, { 9, .5f }, { 19, .95f }, { 20, 1.5f }, { 30, 1.5f }, { 42, 2.2f }, { 42.5f, 3 }, { 99, 2.8f } };
    const float decay = curve(seconds, t);
    for (int i = 0; i < LINES; i++) {
        room_gain[i] = powf(10, -3 * (float)lengths[i] / (decay * RATE));
        room_sway[i] = 9 * sinf(t * (0.53f + 0.11f * (float)i) + (float)i);
    }
}

static inline float diffuse(float *line, int length, float x)
{
    float      *cell = &line[room_head % (uint32_t)length];
    const float y = *cell - 0.62f * x;
    *cell = x + 0.62f * y;
    return y;
}

static inline Stereo room_run(Stereo in)
{
    early[room_head & 4095] = in;                                              // 14 ms before the room answers
    in = early[(room_head - 672) & 4095];
    const float left  = diffuse(spread[1], 379, diffuse(spread[0], 142, in.x));
    const float right = diffuse(spread[3], 421, diffuse(spread[2], 167, in.y));
    float       tap[LINES], sum = 0;
    for (int i = 0; i < LINES; i++) {
        const float    at = (float)lengths[i] + room_sway[i];
        const uint32_t n  = (uint32_t)at;
        const float    f  = at - (float)n;
        const float    x  = room[i][(room_head - n) & (ROOM - 1)] * (1 - f) + room[i][(room_head - n - 1) & (ROOM - 1)] * f;
        room_low[i]  += 0.58f * (x - room_low[i]);                             // soft walls
        room_high[i] += 0.012f * (room_low[i] - room_high[i]);                 // no rumble
        tap[i] = (room_low[i] - room_high[i]) * room_gain[i];
        sum   += tap[i];
    }
    for (int i = 0; i < LINES; i++)
        room[i][room_head & (ROOM - 1)] = tap[i] - sum * (2.0f / LINES) + (i & 1 ? right : left);
    room_head++;
    return (Stereo){ tap[0] - tap[3] + tap[4] - tap[7], tap[1] - tap[2] + tap[5] - tap[6] } * 0.42f;
}

// MARK: master

static Stereo   rumble_x, rumble_y, weight, veil, haze, delayed[2 * LOOK];
static float    air;                                                            // a veil lies over the first part, the jerk lifts it
static float    light;                                                          // the top octave opens together with the light on the word
static float    need[LOOK], soften[LOOK], soften_sum = LOOK, held = 1, level_slow;
static uint32_t master_head;

static inline Stereo master_run(Stereo x)
{
    rumble_y = 0.9965f * (rumble_y + x - rumble_x);                            // 27 Hz high-pass
    rumble_x = x;
    x = rumble_y;

    veil += 0.37f * (x - veil);
    x    += air * (x - veil);
    haze += 0.60f * (x - haze);
    x    += light * (x - haze);

    weight += 0.021f * (x - weight);                                           // gentle glue that does not listen to the bass
    const Stereo heard = x - weight;
    level_slow += 0.00026f * (simd_dot(heard, heard) - level_slow);
    const float over = level_slow / 0.045f;
    x *= 0.88f * (over > 1 ? powf(over, -0.16f) : 1);

    const float peak = fmaxf(fabsf(x.x), fabsf(x.y)), ceiling = 0.86f;         // limiter that looks ahead
    need[master_head % LOOK] = peak > ceiling ? ceiling / peak : 1;
    float least = 1;
    for (int i = 0; i < LOOK; i++) least = fminf(least, need[i]);
    held = least < held ? least : held + 0.00030f * (least - held);
    soften_sum += held - soften[master_head % LOOK];
    soften[master_head % LOOK] = held;
    const Stereo y = delayed[(master_head + 2 * LOOK - (2 * LOOK - 2)) % (2 * LOOK)];
    delayed[master_head % (2 * LOOK)] = x;
    master_head++;
    return y * (soften_sum / LOOK);
}

// MARK: score

static uint32_t position;                                                      // runs ahead of the output by the limiter's delay
static int      next_event, first_bow;
static float    direct;

static void clear_direct(void)
{
    for (int i = 0; i < SHAFTS; i++)
        for (int k = 0; k < 4; k++) memset(strings[i][k].line, 0, sizeof strings[i][k].line), strings[i][k].energy = 0;
    Bank *const banks[] = { &body, &reed, &treadle, &pawl, &glint };
    for (int i = 0; i < 5; i++) memset(banks[i]->y1, 0, sizeof banks[i]->y1), memset(banks[i]->y2, 0, sizeof banks[i]->y2);
}

static void trigger(const Event *e, float tension)
{
    switch ((Kind)e->kind) {
        case TICK:
            hit(&glint, e->place, 0.018f * e->strength, 0.10f, 0.2f, 1.5f, 0);
            if (e->shaft < SHAFTS) tone(e->ratio * D3 * pitch_of(tension) * (1 + 0.008f * white()), 0.62f * e->strength, 1.7f, e->place);
            stroke_aim += 0.9f * e->strength;
            break;
        case RATCHET:
            hit(&pawl, e->place, 0.34f * e->strength, 0.10f, 0.7f, 3, 0);
            hit(&pawl, e->place, 0.22f * e->strength, 0.10f, 0.7f, 2, 21);
            hit(&reed, e->place, 0.10f * e->strength, 0.6f, 0.2f, 4, 2);
            if (e->time < 20) stroke_aim += 1.1f * e->strength;
            break;
        case PLUCK: {
            String *s = &strings[e->shaft][e->octave + 1];
            s->hz = e->ratio * D3;
            string_tune(s, tension);
            string_pluck(s, e, tension);
            break;
        }
        case SHOT:
            wefts[next_weft++ % 6] = (Weft){ .length = e->length * RATE, .gain = e->strength, .from = e->place };
            break;
        case BEAT:
            hit(&reed, 0, 0.30f * e->strength, 0.9f, 0.9f, 9, 0);
            break;
        case TREADLE:
            hit(&treadle, 0, 0.24f * e->strength, 2.2f, 0.25f, 8, 0);
            break;
        case PARTIAL:
            tone(e->ratio * D3, e->strength, 1.25f, 0);
            hit(&glint, 0, 0.05f, 0.05f, 0.4f, 1, 0);
            break;
        default: break;
    }
}

void synth_init(void)
{
    seed = 0x2545F491;
    position = 0, next_event = 0, first_bow = 0;
    for (int i = 0; i < SHAFTS; i++)
        for (int k = 0; k < 4; k++) strings[i][k].hz = ldexpf(D3, k - 1);
    bank_set(&body, body_modes), bank_set(&reed, reed_modes), bank_set(&treadle, treadle_modes);
    bank_set(&pawl, pawl_modes), bank_set(&glint, glint_modes);
    for (int i = 0; i < BOWS_COUNT; i++) {
        build_table(tables[i], bows[i].ratio * D3, 0.92f, bows[i].beat >= 72, NULL);
        bow_start(i);
    }
    static const float partials[16] = { .80f, 1, .86f, .62f, .50f, .42f, .30f, .24f, .17f, .13f, .10f, .08f, .06f, .05f, .04f, .03f };
    build_table(cord_tables[0], 60, 1, false, partials);
    build_table(cord_tables[1], 60, 1, true, partials);
    for (int i = 0; i < LOOK; i++) need[i] = soften[i] = 1;
#ifdef DEBUG_BUILD
    if (getenv("SOLO")) solo = (unsigned)atoi(getenv("SOLO"));
#endif
    float skipped[2 * (2 * LOOK - 2)];
    synth_render(skipped, 2 * LOOK - 2);
}

void synth_render(float *out, uint32_t frames)
{
    for (uint32_t n = 0; n < frames; n++, position++) {
        const float t = (float)(position / CONTROL * CONTROL) / RATE;
        if (position % CONTROL == 0) {
            const float tension = score_tension(t), beat = t / BEAT_SEC;
            pull += 0.012f * (tension - pull);
            if (t < 21) for (int i = 0; i < SHAFTS; i++) for (int k = 0; k < 4; k++) string_tune(&strings[i][k], tension);
            for (int i = 0; i < BOWS_COUNT; i++) if (beat >= bows[i].beat && beat < bows[i].beat + bows[i].beats + 4) bow_control(i, (beat - bows[i].beat) * BEAT_SEC);
            cord_control(beat);
            rub_control(t, tension);
            room_control(t);
            air   = 0.2f + 0.9f * smooth(19.9f, 20.1f, t);
            light = smooth(44.99f, 45.05f, t);
            // Two moments where every thread is held: the beat before the jerk, and the cut into the dark.
            direct = 1 - smooth(19.355f, 19.375f, t) * (1 - smooth(19.98f, 19.99f, t)) - smooth(42.47f, 42.485f, t) * (1 - smooth(42.49f, 42.495f, t));
            if (direct <= 0.0001f) clear_direct();
        }
        while (next_event < score_length && score[next_event].time * RATE <= (float)position) {
            trigger(&score[next_event], score_tension(score[next_event].time));
            next_event++;
        }

        Stereo bus[BUSES] = { 0 };
        Stereo pluck = 0;
        for (int i = 0; i < SHAFTS; i++)
            for (int k = 0; k < 4; k++) if (strings[i][k].energy > 1e-11f) pluck += string_run(&strings[i][k]);
        bus[STRINGS] = (pluck + bank_run(&body, pluck) * 0.18f) * direct;

        const float beat = (float)position / BEAT_FRAMES;
        for (int i = first_bow; i < BOWS_COUNT; i++)
            if (beat >= bows[i].beat && beat < bows[i].beat + bows[i].beats + bows[i].release / BEAT_SEC) bus[BOWS] += bow_run(i);
        bus[BASS] = cord_run() * direct;

        for (int i = 0; i < HITS; i++) {
            Hit *h = &hits[i];
            if (!h->bank || (h->age += 1) < 0) continue;
            const float x = h->age / h->width, fade = expf(-h->age / h->fade);
            if (x > 1 && fade < 0.001f) { h->bank = NULL; continue; }
            h->low += 0.5f * (white() - h->low);
            const Stereo force = h->side * ((x < 1 ? sinf((float)M_PI * x) : 0) + h->noise * h->low * fade);
            // The resonators are fed through their state, so all hits of one frame add up.
            for (int m = 0; m < MODES; m++) h->bank->y1[m] += h->bank->b[m] * force;
        }
        bus[LOOM] = bank_run(&reed, 0) + bank_run(&treadle, 0) * 1.1f + bank_run(&pawl, 0) * 1.0f + bank_run(&glint, 0) * 0.5f;
        for (int i = 0; i < 6; i++) bus[LOOM] += weft_run(&wefts[i]);
        bus[LOOM] *= 0.48f * direct;                                           // wood does not get infinitely loud
        bus[LOOM] *= simd_rsqrt(1 + bus[LOOM] * bus[LOOM] * 5.5f);
        bus[RUB]   = rub_run();
        bus[TONES] = tone_run();

        Stereo dry = 0, send = 0;
        for (int i = 0; i < BUSES; i++) {
#ifdef DEBUG_BUILD
            if (!(solo >> i & 1)) continue;
#endif
            dry  += bus[i] * mix_level[i];
            send += bus[i] * (mix_level[i] * mix_send[i]);
        }
        const Stereo y = master_run(dry + room_run(send)) * (1 - smooth(61.2f, 62.4f, t));
        out[2 * n] = y.x, out[2 * n + 1] = y.y;
    }
}
