// All instruments are threads under tension: plucked strings (waveguides), bowed strings (ensembles of wavetable
// players), a thick bowed cord as bass, and the loom itself as percussion (modal resonators).
// Everything is computed sample by sample from the score, from front to back.
#include "synth.h"
#include "limiter.h"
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
    const int   comb   = (int)((float)period * (e->fifth ? 0.13f : 0.2f));                  // 1/5 silences the fifth partial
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

static inline float interpolate(float a, float b, float c, float d, float f)
{
    return b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
}

static inline Stereo string_run(String *s)
{
    Stereo sum = 0;
    for (int p = 0; p < 2; p++) {
        const float    at = (float)LINE + (float)(s->head & (LINE - 1)) - s->delay[p];
        const uint32_t i  = (uint32_t)at;
        const float    f  = at - (float)i, *line = s->line[p];
        const float a = line[(i - 1) & (LINE - 1)], b = line[i & (LINE - 1)], c = line[(i + 1) & (LINE - 1)], d = line[(i + 2) & (LINE - 1)];
        const float x = interpolate(a, b, c, d, f);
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

static float tables[BOW_COUNT][TABLE + 1];
typedef struct { float phase[PLAYERS], step[PLAYERS], rate[PLAYERS]; Stereo side[PLAYERS], low1, low2, air; float envelope; } Bowing;
static Bowing bowing[BOW_COUNT];
static float  pull;                            // the tension as the bows follow it, with a short slide

// Spectrum of one bowed string: a saw shaped by the wooden body, with or without the fifth partial.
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
    const float t = bow->beat * BEAT_SEC + age, loose = t < JERK_SEC ? 1 - smooth(3, 18.6f, t) : 0;
    const float slack = t < JERK_SEC ? 1200 * log2f(pitch_of(pull)) + loose * 75 * sinf((float)index * 2.1f + 0.8f + 0.23f * t) : 0;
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

static float cord_tables[2][TABLE + 1];
typedef struct {
    float gain, step, phase, low, cut, aim;
    const float *table;
} Bass;
static Bass bass;

static void cord_control(float beat)
{
    int i = CORD_COUNT - 1;
    while (i >= 0 && cords[i].beat > beat) i--;
    const float age = i < 0 ? 0 : (beat - cords[i].beat) * BEAT_SEC, length = i < 0 ? 0 : cords[i].beats * BEAT_SEC;
    const bool  on  = i >= 0 && age < length;
    bass.aim = on ? cords[i].level * (0.62f + 0.38f * expf(-age * 5)) : 0;
    bass.cut = 1 - expf(-TAU * (520 + 2400 * expf(-age * 9)) / RATE);
    if (!on) return;
    bass.step  = cords[i].ratio * D3 / RATE;
    bass.table = cord_tables[cords[i].fifth];
}

static inline float cord_run(void)
{
    bass.gain  += (bass.aim > bass.gain ? 0.0035f : 0.0010f) * (bass.aim - bass.gain);
    bass.phase += bass.step;
    bass.phase -= (float)(int)bass.phase;
    const float x = bass.phase * TABLE;
    const int   k = (int)x;
    const float y = bass.table[k] + (x - (float)k) * (bass.table[k + 1] - bass.table[k]);
    bass.low += bass.cut * (y - bass.low);
    return (0.35f * y + 0.65f * bass.low) * bass.gain * 0.17f;
}

// MARK: silk on silk, a noise that turns into strings as its resonances narrow

typedef struct {
    Stereo a[RUBS], b[RUBS];
    float g[RUBS], k[RUBS], level[RUBS], gain, base, stroke, stroke_aim, grain;
} Friction;
static Friction silk;

static void rub_control(float t, float tension)
{
    static const float gain[][2] = { { 0, .5f }, { 1.6f, .8f }, { 9, 1.5f }, { 16, 6 }, { 19.36f, 15 }, { 19.375f, 0 }, { 20, 0 },
                                     { 20.6f, 7 }, { 30, 6 }, { 37.5f, 9 }, { 42.4f, 24 }, { 42.49f, 0 }, { 45, 0 }, { 45.2f, 9 },
                                     { 56, 9 }, { 58.5f, 4 }, { 60, 1 }, { 61, 0 }, { 99, 0 } };
    static const float cloth[RUBS]  = { 260, 410, 640, 930, 1350, 1900, 2600, 3500 };
    const float order = smooth(6, 20, t), q = 0.9f * powf(190, order);
    for (int i = 0; i < RUBS; i++) {
        const float ratio = score_rub(i, t);
        const float hz    = cloth[i] * powf(ratio * D3 * sqrtf(fmaxf(tension, 0.25f)) / cloth[i], order);
        silk.g[i]     = tanf((float)M_PI * hz / RATE);
        silk.k[i]     = 1 / q;
        silk.level[i] = 0.016f * sqrtf(q) * sqrtf(400 / hz) * (i > 4 ? 0.7f : 1);
    }
    silk.stroke_aim *= 1 - CONTROL / (0.45f * RATE);
    silk.gain = curve(gain, t);
    silk.base = 0.05f + 0.28f * smooth(9, 19, t);                               // single strokes first, later a steady bow
}

static inline Stereo rub_run(void)
{
    silk.stroke += 0.0009f * (silk.stroke_aim - silk.stroke);
    silk.grain  += 0.006f * (white() - silk.grain);
    const float  touch = silk.gain * (silk.base + silk.stroke) * (0.92f + 40 * silk.grain * silk.grain);
    const Stereo in    = (Stereo){ white(), white() };
    Stereo       sum   = 0;
    for (int i = 0; i < RUBS; i++) {                                           // state variable band-passes
        const float  g = silk.g[i], a = 1 / (1 + g * (g + silk.k[i]));
        const Stereo v = a * (silk.a[i] + g * (in - silk.b[i])), w = silk.b[i] + g * v;
        silk.a[i] = 2 * v - silk.a[i], silk.b[i] = 2 * w - silk.b[i];
        sum += v * (silk.k[i] * silk.level[i]);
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
typedef struct {
    float room[LINES][ROOM], low[LINES], high[LINES], gain[LINES], sway[LINES];
    float spread[4][1024];
    Stereo early[4096];
    uint32_t head;
} Reverb;
static Reverb hall;

static void room_control(float t)
{
    static const float seconds[][2] = { { 0, .4f }, { 9, .5f }, { 19, .95f }, { 20, 1.5f }, { 30, 1.5f }, { 42, 2.2f }, { 42.5f, 3 }, { 99, 2.8f } };
    const float decay = curve(seconds, t);
    for (int i = 0; i < LINES; i++) {
        hall.gain[i] = powf(10, -3 * (float)lengths[i] / (decay * RATE));
        hall.sway[i] = 9 * sinf(t * (0.53f + 0.11f * (float)i) + (float)i);
    }
}

static inline float diffuse(float *line, int length, float x)
{
    float      *cell = &line[hall.head % (uint32_t)length];
    const float y = *cell - 0.62f * x;
    *cell = x + 0.62f * y;
    return y;
}

static inline Stereo room_run(Stereo in)
{
    hall.early[hall.head & 4095] = in;                                              // 14 ms before the room answers
    in = hall.early[(hall.head - 672) & 4095];
    const float left  = diffuse(hall.spread[1], 379, diffuse(hall.spread[0], 142, in.x));
    const float right = diffuse(hall.spread[3], 421, diffuse(hall.spread[2], 167, in.y));
    float       tap[LINES], sum = 0;
    for (int i = 0; i < LINES; i++) {
        const float    at = (float)lengths[i] + hall.sway[i];
        const uint32_t n  = (uint32_t)at;
        const float    f  = at - (float)n;
        const float    x  = hall.room[i][(hall.head - n) & (ROOM - 1)] * (1 - f) + hall.room[i][(hall.head - n - 1) & (ROOM - 1)] * f;
        hall.low[i]  += 0.58f * (x - hall.low[i]);                             // soft walls
        hall.high[i] += 0.012f * (hall.low[i] - hall.high[i]);                 // no rumble
        tap[i] = (hall.low[i] - hall.high[i]) * hall.gain[i];
        sum   += tap[i];
    }
    for (int i = 0; i < LINES; i++)
        hall.room[i][hall.head & (ROOM - 1)] = tap[i] - sum * (2.0f / LINES) + (i & 1 ? right : left);
    hall.head++;
    return (Stereo){ tap[0] - tap[3] + tap[4] - tap[7], tap[1] - tap[2] + tap[5] - tap[6] } * 0.42f;
}

// MARK: master

typedef struct {
    Stereo rumble_x, rumble_y, weight, veil, haze;
    float air, light, level_slow;
    Limiter limiter;
} Master;
static Master master;

static inline Stereo master_run(Stereo x)
{
    master.rumble_y = 0.9965f * (master.rumble_y + x - master.rumble_x);                            // 27 Hz high-pass
    master.rumble_x = x;
    x = master.rumble_y;

    master.veil += 0.37f * (x - master.veil);
    x    += master.air * (x - master.veil);
    master.haze += 0.60f * (x - master.haze);
    x    += master.light * (x - master.haze);

    master.weight += 0.021f * (x - master.weight);                                           // gentle glue that does not listen to the bass
    const Stereo heard = x - master.weight;
    master.level_slow += 0.00026f * (simd_dot(heard, heard) - master.level_slow);
    const float over = master.level_slow / 0.045f;
    x *= 0.88f * (over > 1 ? powf(over, -0.16f) : 1);

    return limit_peak(&master.limiter, x);
}

// MARK: score

static uint32_t position;                                                      // runs ahead of the output by the limiter's delay
static int      next_event;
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
            if (e->shaft != GAP) tone(e->ratio * D3 * pitch_of(tension) * (1 + 0.008f * white()), 0.62f * e->strength, 1.7f, e->place);
            silk.stroke_aim += 0.9f * e->strength;
            break;
        case RATCHET:
            hit(&pawl, e->place, 0.34f * e->strength, 0.10f, 0.7f, 3, 0);
            hit(&pawl, e->place, 0.22f * e->strength, 0.10f, 0.7f, 2, 21);
            hit(&reed, e->place, 0.10f * e->strength, 0.6f, 0.2f, 4, 2);
            if (e->time < JERK_SEC) silk.stroke_aim += 1.1f * e->strength;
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
    // One synthesizer per process. All delay memory is static and worker-owned.
    memset(strings, 0, sizeof strings);
    memset(bowing, 0, sizeof bowing);
    memset(hits, 0, sizeof hits);
    memset(wefts, 0, sizeof wefts);
    memset(tones, 0, sizeof tones);
    memset(&hall, 0, sizeof hall);
    body = reed = treadle = pawl = glint = (Bank){0};
    bass = (Bass){ .table = cord_tables[0] };
    silk = (Friction){0};
    master = (Master){0};
    next_hit = next_weft = next_tone = 0;
    pull = direct = 0;
    seed = 0x2545F491;
    position = 0, next_event = 0;
    for (int i = 0; i < SHAFTS; i++)
        for (int k = 0; k < 4; k++) strings[i][k].hz = ldexpf(D3, k - 1);
    bank_set(&body, body_modes), bank_set(&reed, reed_modes), bank_set(&treadle, treadle_modes);
    bank_set(&pawl, pawl_modes), bank_set(&glint, glint_modes);
    for (int i = 0; i < BOW_COUNT; i++) {
        build_table(tables[i], bows[i].ratio * D3, 0.92f, bows[i].fifth, NULL);
        bow_start(i);
    }
    static const float partials[16] = { .80f, 1, .86f, .62f, .50f, .42f, .30f, .24f, .17f, .13f, .10f, .08f, .06f, .05f, .04f, .03f };
    build_table(cord_tables[0], 60, 1, false, partials);
    build_table(cord_tables[1], 60, 1, true, partials);
    limiter_reset(&master.limiter);
#ifdef DEBUG_BUILD
    solo = getenv("SOLO") ? (unsigned)strtoul(getenv("SOLO"), NULL, 10) : ~0u;
#endif
    float skipped[2 * LIMIT_DELAY];
    synth_render(skipped, LIMIT_DELAY);
}

static void control(float t)
{
    const float tension = score_tension(t), beat = t / BEAT_SEC;
    pull += 0.012f * (tension - pull);
    if (t < 21) for (int i = 0; i < SHAFTS; i++) for (int k = 0; k < 4; k++) string_tune(&strings[i][k], tension);
    for (int i = 0; i < BOW_COUNT; i++) if (beat >= bows[i].beat && beat < bows[i].beat + bows[i].beats + 4) bow_control(i, (beat - bows[i].beat) * BEAT_SEC);
    cord_control(beat);
    rub_control(t, tension);
    room_control(t);
    master.air   = 0.2f + 0.9f * smooth(19.9f, 20.1f, t);
    master.light = smooth(REVEAL_FROM, REVEAL_TO, t);
    // Two moments where every thread is held: the beat before the jerk, and the cut into the dark.
    direct = 1 - smooth(19.355f, 19.375f, t) * (1 - smooth(19.98f, 19.99f, t)) - smooth(42.47f, 42.485f, t) * (1 - smooth(42.49f, 42.495f, t));
    if (direct <= 0.0001f) clear_direct();
}

static inline Stereo loom_run(void)
{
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
    Stereo loom = bank_run(&reed, 0) + bank_run(&treadle, 0) * 1.1f + bank_run(&pawl, 0) * 1.0f + bank_run(&glint, 0) * 0.5f;
    for (int i = 0; i < 6; i++) loom += weft_run(&wefts[i]);
    loom *= 0.48f * direct;                                           // wood does not get infinitely loud
    loom *= simd_rsqrt(1 + loom * loom * 5.5f);
    return loom;
}

static inline Stereo mix_buses(const Stereo *bus)
{
    Stereo dry = 0, send = 0;
    for (int i = 0; i < BUSES; i++) {
#ifdef DEBUG_BUILD
        if (!(solo >> i & 1)) continue;
#endif
        dry  += bus[i] * mix_level[i];
        send += bus[i] * (mix_level[i] * mix_send[i]);
    }
    return master_run(dry + room_run(send));
}

void synth_render(float *out, uint32_t frames)
{
    for (uint32_t n = 0; n < frames; n++, position++) {
        const float t = (float)(position / CONTROL * CONTROL) / RATE;
        if (position % CONTROL == 0) control(t);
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
        for (int i = 0; i < BOW_COUNT; i++)
            if (beat >= bows[i].beat && beat < bows[i].beat + bows[i].beats + bows[i].release / BEAT_SEC) bus[BOWS] += bow_run(i);
        bus[BASS] = cord_run() * direct;

        bus[LOOM] = loom_run();
        bus[RUB]   = rub_run();
        bus[TONES] = tone_run();

        // The output envelope uses the output sample, not the look-ahead cursor.
        const float output_time = position >= LIMIT_DELAY ? (float)(position - LIMIT_DELAY) / RATE : 0;
        const Stereo y = mix_buses(bus) * (1 - smooth(61.2f, 62.4f, output_time));
        out[2 * n] = y.x, out[2 * n + 1] = y.y;
    }
}
