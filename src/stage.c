#include "stage.h"
#include "score.h"

#include <math.h>
#include <string.h>

typedef simd_float3 Vec3;

uint8_t draft[ROWS][COLUMNS];

static inline float clamp(float x, float a, float b)  { return x < a ? a : x > b ? b : x; }
static inline float smooth(float a, float b, float x) { x = clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
static inline float mixf(float a, float b, float x)   { return a + (b - a) * x; }
static inline VEC4  four(Vec3 v, float w)             { return (VEC4){ v.x, v.y, v.z, w }; }

// MARK: the draft

static float stroke(float x, float y, float ax, float ay, float bx, float by)      // distance to a line segment
{
    const float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
    const float h  = clamp((px * dx + py * dy) / (dx * dx + dy * dy), 0, 1);
    return hypotf(px - dx * h, py - dy * h);
}

// "Alex" from strokes and one ring, in thread units. The baseline lies at y = 46.
static bool letters(float x, float y)
{
    const float base = y - 46;
    if (base < 0 || base > 84) return false;
    if (x < -32) {                                                                  // A
        if (base > 80) return false;
        const float side = fabsf(x + 66);
        const float edge = 32.0f * (1 - base / 80) + 2.2f;                          // outer flank
        return side < edge + 3.6f && (side > edge - 12.5f || (base > 22 && base < 33));
    }
    if (x < -8)  return fabsf(x + 19.5f) < 6.8f;                                    // l
    if (x < 49) {                                                                   // e
        const float ex = x - 20.5f, ey = base - 27.5f, r = hypotf(ex, ey);
        if (r > 28) return false;
        if (fabsf(ey + 0.5f) < 4.8f) return true;                                   // bar
        if (r < 15.5f) return false;
        return !(ex > 0 && ey < -5 && ey > -16 && ex > 8);                          // the mouth
    }
    if (base > 55) return false;                                                    // x
    return stroke(x, base, 54, -4, 92, 59) < 7.4f || stroke(x, base, 92, -4, 54, 59) < 7.4f;
}

static bool over(int column, int row)
{
    if (row < 4)  return (column + row) % 2 == 0;                                   // plain weave
    if (row < 16) return (column + row) % 4 < 2;                                    // twill
    const bool bound = (column * 2 + row) % 5 == 0;                                 // five-end satin
    return letters((float)(column - COLUMNS / 2), (float)row) ? bound : !bound;
}

void stage_init(void)
{
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++)                           // bit 0: warp on top, bit 1: bound
            draft[row][column] = (uint8_t)(over(column, row) | (row >= 16 && (column * 2 + row) % 5 == 0) << 1);
}

// MARK: curves over time

typedef struct { float time; Vec3 eye, target; float focal, focus, aperture; } View;

// The whole piece is one shot. Focus is the distance of the sharp plane, 0 means the target.
static const View views[] = {
    { 0,     {   0,  -70,   8 }, {   0,   60,   6 }, 1.70f,  20, 20 },
    { 4.5f,  {   1,  -70,   8 }, {   0,   60,   6 }, 1.70f,  20, 26 },
    { 8.6f,  {   4,  -72,   8 }, {   0,   60,   6 }, 1.70f,  20, 46 },
    { 11.5f, {   9,  -82,  11 }, {   0,   60,   5 }, 1.70f,  58, 34 },
    { 15,    {  14, -112,  18 }, {   0,   60,   2 }, 1.70f,  66, 26 },
    { 19.4f, {   0, -150,  17 }, {   0,   20,  -4 }, 1.70f,  70, 16 },
    { 20,    {   0, -150,  17 }, {   0,   20,  -4 }, 1.70f,  70, 12 },
    { 22.5f, {  15, -128,  -9 }, {  -6,   60,   6 }, 1.60f,  90, 10 },
    { 25,    {   0,  -84,   5 }, {   0,   60,   3 }, 1.60f,  80, 12 },
    { 27.5f, {   0,  -46,   3 }, {   0,   60,   4 }, 1.80f,  66, 14 },
    { 28.3f, {  -2,  -36,   8 }, {   0,   24,   2 }, 1.85f,  44, 18 },
    { 30,    {  -9,  -15,  15 }, {   0,    3,   0 }, 1.95f,   0, 30 },
    { 32.5f, {  10,  -12,  15 }, {   1,    5,   0 }, 1.95f,   0, 30 },
    { 35,    {  -7,  -10,  18 }, {   0,    9,   0 }, 2.00f,   0, 26 },
    { 37.5f, {   0,   -8,  25 }, {   0,   14,   0 }, 2.10f,   0, 18 },
    { 40,    {   0,   14,  72 }, {   0,   33,   0 }, 2.40f,   0,  8 },
    { 41.5f, {   0,   62, 164 }, {   0,   69,   0 }, 2.65f,   0,  3 },
    { 42.5f, {   0,   84, 228 }, {   0,   84,   0 }, 2.75f,   0,  0 },
    { 45,    {   0,   84, 228 }, {   0,   84,   0 }, 2.75f,   0,  0 },
    { 47.5f, {   0,   84, 228 }, {   0,   84,   0 }, 2.75f,   0,  0 },
    { 49.6f, {   0,   84, 217 }, {   0,   84,   0 }, 2.75f,   0,  0 },
    { 50.5f, { -82,   20,  36 }, { -56,   70,   0 }, 1.75f,   0, 16 },
    { 52,    {  40,   26,  34 }, {  60,   74,   0 }, 1.75f,   0, 16 },
    { 52.9f, {   0,   84, 216 }, {   0,   84,   0 }, 2.75f,   0,  0 },
    { 57.5f, {   0,   84, 230 }, {   0,   84,   0 }, 2.75f,   0,  0 },
    { 99,    {   0,   84, 230 }, {   0,   84,   0 }, 2.75f,   0,  0 },
};
#define VIEWS (int)(sizeof views / sizeof *views)

// Hermite interpolation that never swings past a key: slopes are zero at turning points and limited elsewhere.
static float slope(float before, float after, float mean)
{
    if (before * after <= 0) return 0;
    const float limit = 3 * fminf(fabsf(before), fabsf(after));
    return clamp(mean, -limit, limit);
}

static float hermite(const float *t, const float *p, float time)
{
    const float span = t[2] - t[1], x = clamp((time - t[1]) / span, 0, 1), x2 = x * x, x3 = x2 * x;
    const float a = (p[1] - p[0]) / (t[1] - t[0]), b = (p[2] - p[1]) / span, d = t[3] > t[2] ? (p[3] - p[2]) / (t[3] - t[2]) : 0;
    const float in  = slope(a, b, (p[2] - p[0]) / (t[2] - t[0])) * span, out = slope(b, d, (p[3] - p[1]) / (t[3] - t[1])) * span;
    return (2 * x3 - 3 * x2 + 1) * p[1] + (x3 - 2 * x2 + x) * in + (3 * x2 - 2 * x3) * p[2] + (x3 - x2) * out;
}

static View view_at(float time)
{
    int k = 0;
    while (k < VIEWS - 2 && views[k + 1].time <= time) k++;
    const View *v[4] = { &views[k ? k - 1 : 0], &views[k], &views[k + 1], &views[k + 2 < VIEWS ? k + 2 : k + 1] };
    float t[4], p[4];
    View  view = { .time = time };
    for (int i = 0; i < 4; i++) t[i] = v[i]->time - (i == 0 && k == 0 ? 1 : 0);
#define TRACK(field) (p[0] = v[0]->field, p[1] = v[1]->field, p[2] = v[2]->field, p[3] = v[3]->field, hermite(t, p, time))
    view.eye      = (Vec3){ TRACK(eye.x), TRACK(eye.y), TRACK(eye.z) };
    view.target   = (Vec3){ TRACK(target.x), TRACK(target.y), TRACK(target.z) };
    view.focal    = TRACK(focal);
    view.focus    = TRACK(focus);
    view.aperture = fmaxf(0, TRACK(aperture));  // Hermite roundoff just before a closed aperture
    return view;
}

// The latest event of a kind at or before the given time, and the next one after it.
static const Event *latest(Kind kind, float time, const Event **next)
{
    const Event *found = NULL;
    if (next) *next = NULL;
    for (int i = 0; i < score_length; i++) {
        if (score[i].kind != kind) continue;
        if (score[i].time <= time) found = &score[i];
        else { if (next) *next = &score[i]; break; }
    }
    return found;
}

static float pulse(Kind kind, float time, float speed)                              // strength of the latest event, fading
{
    const Event *e = latest(kind, time, NULL);
    return e ? e->strength * expf(-(time - e->time) * speed) : 0;
}

static float near_cloth(float t) { return smooth(49.7f, 50.3f, t) * (1 - smooth(52.1f, 52.8f, t)); }   // the low flight

static void light(Frame *f, int i, Vec3 at, Vec3 target, float intensity, float cone, float soft, Vec3 color)
{
    const float distance = simd_distance(at, target);
    f->lamp[i] = four(at, intensity * distance * distance);                         // intensity counts at the target
    f->aim[i]  = four(simd_normalize(target - at), cosf(cone));
    f->glow[i] = four(color, soft);
}

// MARK: the stage

static const Vec3 warm = { 1.0f, 0.80f, 0.56f }, gold = { 1.0f, 0.72f, 0.38f }, neutral = { 0.95f, 0.97f, 1.0f };

static View camera(float t, float width, float height, Frame *f, float *distance)
{
    // Camera. The unsteady hand calms down as the threads tighten.
    View        view  = view_at(t);
    const float shake = (1 - smooth(16, 45, t)) * 0.010f;
    const float reach = simd_distance(view.eye, view.target);
    const float kick  = (pulse(BEAT, t, 18) * 0.004f + pulse(RATCHET, t, 14) * mixf(0.003f, 0.008f, smooth(15, 18, t)) * (t < JERK_SEC)) * (1 - smooth(39, 42, t));
    view.target += reach * (Vec3){ shake * (sinf(t * 0.9f) + 0.5f * sinf(t * 2.3f + 1)) , 0,
                                   shake * (sinf(t * 1.1f + 2) + 0.4f * sinf(t * 2.9f)) + kick };
    const Vec3 forward = simd_normalize(view.target - view.eye);
    const float stand  = 0.4f * smooth(27.5f, 30, t) + 0.6f * smooth(34, 37.5f, t);             // from lying on the threads to facing the cloth
    const Vec3 world   = simd_normalize((Vec3){ 0, stand, 1.0001f - stand });
    const Vec3 right   = simd_normalize(simd_cross(forward, world)), up = simd_cross(right, forward);
    f->eye     = four(view.eye, view.focal);
    f->right   = four(right, 0);
    f->up      = four(up, 0);
    f->forward = four(forward, 0);
    f->size    = (VEC4){ width, height, width / height, 1 };
    const float pixels = height / 1664;
    // Rack focus from the eye of the vault to the incoming weft. Follow
    // the crossing, then hand off to the camera target over the next bar.
    // A zero focus key means track the target, never a distance of zero.
    float focus = t >= 30 ? reach : view.focus;
    if (t > 27 && t < 30) {
        const float y = 22 * (1 - smooth(WEAVE_SEC + 0.14f, FIRST_BEAT_SEC, t));
        const float thread = simd_dot((Vec3){ 0, y, 0 } - view.eye, forward);
        focus = mixf(focus, thread, smooth(27, WEAVE_SEC, t));
        focus = mixf(focus, reach, smooth(FIRST_BEAT_SEC, 30, t));
    }
    f->lens = (VEC4){ focus, view.aperture * pixels, 0.62f, smooth(27, 30, t) };

    const float tension = score_tension(t);
    f->clock = (VEC4){ t, tension, smooth(19.9f, 27, t), 1 };

    *distance = reach;
    return view;
}

static void loom(float t, View view, Frame *f)
{
    // Plucked threads, per shaft.
    for (int i = 0; i < 10; i++) f->pluck[i] = (VEC4){ 99, 0, 0, 0 };
    for (int i = 0; i < score_length && score[i].time <= t; i++) {
        const Event *e = &score[i];
        if (e->kind != PLUCK || t - e->time > 3) continue;
        f->pluck[2 * e->shaft + 1] = f->pluck[2 * e->shaft];
        f->pluck[2 * e->shaft]     = (VEC4){ t - e->time, e->strength, e->place, e->octave };
    }

    // The loom: rows that are packed, the weft in the air, the shed.
    int rows = 0;
    for (int i = 0; i < score_length; i++)
        if (score[i].kind == BEAT && score[i].time > 27 && score[i].time < 42.6f && score[i].time <= t) rows++;
    const Event *next_beat, *packed = latest(BEAT, t, &next_beat), *flying = latest(SHOT, t, NULL);
    if (t < 27) packed = NULL;
    const float fell = (float)rows;
    const float open = smooth(25, 27.2f, t) * (1 - smooth(41, 42.4f, t));
    const float gap  = next_beat && packed ? next_beat->time - packed->time : 1.25f;
    const float since = packed ? t - packed->time : 99;
    const float flat = smooth(24.9f, 27.2f, t), far_end = t < JERK_SEC ? view.eye.y + 800 : mixf(mixf(view.eye.y + 800, 330, smooth(20, 20.4f, t)), view.eye.y + 1150, smooth(24.6f, 27, t));
    f->hall  = (VEC4){ 1 - flat, 1.15f * (1 - smooth(20, 25.6f, t)), -230, far_end };
    f->cloth = (VEC4){ fell, open * 11, t < FIRST_BEAT_SEC ? -400 : fell, rows ? smooth(0.12f * gap, 0.45f * gap, since) : 1 };
    f->shot  = (VEC4){ -1000, 0, 0, 0 };
    // Separate the slow plain-weave flights. From twill onward the
    // held red line connects closely spaced picks through the accelerando.
    if (t >= WEAVE_SEC && t < DARK_SEC && flying && next_beat && flying->time > 27 &&
        (t >= TWILL_SEC || !packed || flying->time > packed->time) && next_beat->time > flying->time) {
        const float side  = flying->place, span = 70;
        const float tip   = clamp((t - flying->time) / flying->length, 0, 1);
        const float pack  = clamp(1 - (next_beat->time - t) / fminf(0.11f, 0.3f * gap), 0, 1);
        // The slow first picks leave time to see the reed brake at contact.
        const float seat = t < TWILL_SEC ? smooth(0, 1, pack) : pack * pack;
        if (rows && t < TWILL_SEC) f->cloth.z += seat;
        f->shot = (VEC4){ fell + mixf(t < FIRST_BEAT_SEC ? 22 : 6.5f, 0, seat), side * span, side * span * (1 - 2 * tip), 0 };
    }
    f->wave = (VEC4){ 99, 0, 1, 0 };                                                     // the last one is the time of the folds
    if (t >= 47.5f) {
        const float bar = floorf(t / BAR_SEC) * BAR_SEC;
        f->wave = (VEC4){ t - bar, t < COUNTDOWN_SEC ? 1 : 0, (int)(bar / BAR_SEC) % 2 ? 1 : -1, t < 50 ? (t - 47.5f) * (t - 47.5f) / 5 : t - 48.75f };
    }
}

static float reed_light(float t)
{
    const Event *next;
    const Event *hit = latest(BEAT, t, &next);
    const float tail = hit ? hit->strength * expf((hit->time - t) * 7) : 0;
    // The light catches the moving reed just before contact. The maximum
    // stays on the scored attack, even as the last slow pick gives way to twill.
    if (!next || next->time > TWILL_SEC) return tail;
    return mixf(tail, next->strength, smooth(next->time - 0.10f, next->time, t));
}

static void lighting(float t, View view, Frame *f)
{
    const float far_end = f->hall.w;
    const Vec3 forward = f->forward.xyz;
    // Light. One warm lamp guided by hand, a second one for the weft in the damask.
    const float unseen = t < REVEAL_SEC ? smooth(37, 39, t) : smooth(57.6f, 58.8f, t);                        // the word stays hidden until the light falls on it
    f->fill = (VEC4){ 0.010f * (1 - unseen), 0.014f * (1 - unseen), 0.023f * (1 - unseen), smooth(5.8f, 10.5f, t) };
    const float flash = pulse(RATCHET, t, 5);
    if (t < WEAVE_SEC) {
        const float jerk = t >= JERK_SEC ? expf(-(t - JERK_SEC) * 2.2f) : 0;
        const Vec3  hand = { 26 * sinf(t * 0.31f), view.eye.y + 10 + 12 * sinf(t * 0.23f), 46 + 8 * sinf(t * 0.37f) };
        const float turn = smooth(27, WEAVE_SEC, t);
        const Vec3 toward = { turn, turn, turn };
        const float beam = t < JERK_SEC ? (0.75f + mixf(1.5f, 2.6f, smooth(15, 19, t)) * flash) *
                                           (1 - smooth(19.36f, 19.5f, t) * 0.75f) : 0.9f + jerk;
        light(f, 0, simd_mix(hand, (Vec3){ -16, 18, 22 }, toward),
              simd_mix(view.eye + forward * 62, (Vec3){ 0, 2, 0 }, toward), mixf(beam, 1.15f, turn),
              mixf(0.95f, 0.75f, turn), mixf(0.35f, 0.3f, turn), simd_mix(neutral, warm, (Vec3){ 1, 1, 1 } * smooth(18, 24, t)));
        light(f, 1, t < JERK_SEC ? view.eye + (Vec3){ 30 * sinf(t * 0.4f), 420, 70 } : (Vec3){ 8 * sinf(t * 0.4f), far_end - 25, 6 }, view.eye + (Vec3){ 0, 90, -8 }, t < JERK_SEC ? 0.8f : mixf(2.4f + 0.8f * jerk, 1.1f, turn), 1.3f, 0.5f, simd_mix((Vec3){ 0.62f, 0.80f, 1.0f }, gold, (Vec3){ 1, 1, 1 } * smooth(20, 25, t)));
    } else if (t < DARK_SEC) {
        const float edge = t < FIRST_BEAT_SEC ? smooth(FIRST_BEAT_SEC - 0.11f, FIRST_BEAT_SEC, t) : f->cloth.z;
        const float back = smooth(37.5f, 42.3f, t), y = edge + mixf(2, 0, back);
        light(f, 0, (Vec3){ mixf(-16, -60, back), y + mixf(16, 70, back), mixf(22, 120, back) }, (Vec3){ 0, y, 0 },
              mixf(1.15f, 1.9f, back) + 1.3f * reed_light(t) * (1 - back), 0.75f, 0.3f, warm);
        const float rim = smooth(WEAVE_SEC, FIRST_BEAT_SEC, t);
        if (t < FIRST_BEAT_SEC)
            light(f, 1, (Vec3){ 8 * sinf(t * 0.4f), far_end - 25, 6 }, view.eye + (Vec3){ 0, 90, -8 },
                  1.1f * (1 - rim), 1.3f, 0.5f, gold);
        else light(f, 1, (Vec3){ mixf(6, 40, back), y - mixf(14, 130, back), mixf(18, 110, back) }, (Vec3){ 0, y, 0 }, mixf(0.65f, 1.1f, back) * smooth(FIRST_BEAT_SEC, 28.6f, t), 0.9f, 0.3f, gold);
        f->shot.w = mixf(0.3f, 5.0f, back) * smooth(28, 30, t);
        const float close = smooth(39.7f, 40.9f, t);                                 // the letters begin at 40.4 s, from then on only the fell is lit
        const float width = 1 + 16 * (1 - smooth(WEAVE_SEC, 28.75f, t));
        for (int i = 0; i < 2; i++) f->mask[i] = (VEC4){ 1, edge, width * mixf(50, 8, close), width * mixf(60, 12, close) };
    } else if (t < REVEAL_SEC) {
        static const float letter[4] = { -66, -19, 20, 73 };                         // each string shows one letter
        const int   k   = (int)((t - DARK_SEC) / BEAT_SEC);
        const float age = t - DARK_SEC - (float)k * BEAT_SEC;
        for (int i = 0; i < 2; i++) {
            const int which = k - i;
            if (which < 0) continue;
            static const float reach_of[4] = { 35, 11, 29, 27 };
            const float old = age + (float)i * BEAT_SEC, x = letter[which];
            light(f, i, (Vec3){ x - 40 + 130 * old, 200, 70 }, (Vec3){ x, 78, 0 }, 1.7f * smooth(0, 0.05f, old) * expf(-old * 4.2f), 0.9f, 0.3f, gold);
            f->mask[i] = (VEC4){ 2, x, reach_of[which], reach_of[which] };
        }
    } else {
        // Which thread system shines, 0 the warp, 1 the weft. Every change takes the first 0.32 s of its part.
        static const struct { float until, from, to; } sheen[] = {
            { 47.5f, 0.5f, 0.5f }, { 50, 0.5f, 1 }, { 52.5f, 1, 0.45f }, { 53.75f, 0.45f, 0 }, { 55, 0, 1 }, { 99, 1, 0.5f },
        };
        int part = 0;
        while (t >= sheen[part].until) part++;
        const float turn = t < 52.5f || t >= 55 ? fmodf(t, BAR_SEC) : fmodf(t - 52.5f, 1.25f);
        const float side = mixf(sheen[part].from, sheen[part].to, smooth(0, 0.32f, turn));
        const float burst = 1.5f * expf(-(t - REVEAL_SEC) * 5) + 0.6f * expf(-(t - REVEAL_SEC) * 1.1f), last = smooth(55, 55.6f, t), out = 1 - smooth(57.5f, 58.9f, t);
        const bool  low  = t > 49.8f && t < 52.7f;
        const float near = near_cloth(t);
        const Vec3  focus = low ? simd_mix((Vec3){ 0, 84, 0 }, view.target, (Vec3){ 1, 1, 1 } * near) : (Vec3){ 0, 84, 0 };
        const float scale = mixf(1, 0.16f, near);
        // Damask: light from the side shines on the ivory warp, light from above on the red weft. Each one leaves the other in the dark.
        const float way = smooth(0, 2.5f, turn);
        light(f, 0, focus + scale * (Vec3){ -540, mixf(-140, 120, way), 230 }, focus, (1.55f * (1 - 0.97f * side) + 0.5f * burst + 0.2f * last) * out, 1.0f, 0.45f, warm);
        light(f, 1, focus + scale * (Vec3){ mixf(-170, 170, way), 540, 230 }, focus, (0.75f * smooth(0, 0.3f, side) + 1.75f * side + 0.8f * burst + 0.5f * last) * out, 1.0f, 0.45f, gold);
    }
}

static int single_thread(float t, Frame *f)
{
    // The single thread, first loose and then taut, in the same frame.
    const float begin = smooth(0.5f, 1.4f, t) * (1 - smooth(9.6f, 12.4f, t)), end = smooth(57.6f, 58.3f, t) * (1 - smooth(60.9f, 61.6f, t));
    if (begin > 0 || end > 0) {
        static const float run[][2] = { { 0.3f, -1.1f }, { 0.8f, -0.75f }, { 1.55f, -0.36f }, { 2.1f, 0.08f }, { 2.85f, 0.45f }, { 3.3f, 0.8f }, { 4, 1.5f }, { 99, 1.5f } };
        int k = 0;
        while (run[k + 1][0] < t && k < 6) k++;
        float glint = mixf(run[k][1], run[k + 1][1], clamp((t - run[k][0]) / (run[k + 1][0] - run[k][0]), 0, 1));
        float spark = t < 4 ? 1 : 0;
        const Event *tick = latest(TICK, t, NULL);
        if (t >= 4 && t < 12 && tick) glint = tick->place, spark = expf(-(t - tick->time) * 5);
        if (t > 57) glint = t < 60.4f ? 0 : mixf(-0.2f, 1.6f, (t - 60.4f) / 1.1f), spark = t < 60.4f ? 0 : 1.2f;
        f->solo = (VEC4){ fmaxf(begin * (0.25f + 0.75f * smooth(1, 4, t)), end), t > 50 ? 1 : 0, glint, spark };
        const Event *tone = latest(PARTIAL, t, NULL), *slack = latest(PLUCK, t, NULL);
        float loops = 1, strength = 0;
        if (tone) loops = tone->shaft, strength = 0.9f * expf(-(t - tone->time) * 1.5f);
        if (t >= 60 && slack) loops = 1, strength = 1.15f * expf(-(t - slack->time) * 2.1f);
        if (t < 12 && slack) loops = 1, strength = slack->strength * expf(-(t - slack->time) * 4.5f);
        f->loops   = (VEC4){ loops, strength, t * (t < 12 ? 9.0f : 6.5f) * 6.2831853f, smooth(3.2f, 5, t) * (1 - smooth(9.5f, 11.5f, t)) };
        return t < 12.5f ? 16 : 10;
    }
    return 0;
}

static Cast visible(float t, View view, float reach, Frame *f)
{
    Cast cast = {0};
    const float fell = f->cloth.x, far_end = f->hall.w;
    const int rows = (int)fell;

    // Only what the camera can see.
    if (t < FIRST_BEAT_SEC) {
        cast.warps = t < 5.5f ? 0 : t < 19 ? 780 : 1500, cast.warp_segments = t < 19 ? 400 : t < 20.5f ? 300 : 150;
        f->warp = (VEC4){ t < 19 ? -390 : -750, view.eye.y - 60, far_end, t < 20.5f ? 1.6f : 2.0f };
    } else {
        const float wide = 60 * near_cloth(t);
        const float half = clamp(reach * 1.25f / view.focal * f->size.z + 16, 40, 136) + wide;
        const float low  = fmaxf(-40, view.target.y - reach * 1.5f / view.focal - 14 - wide), high = fminf(fmaxf(fell + 120, 0), view.target.y + reach * 1.6f / view.focal + 60 + wide);
        cast.warps = 2 * (int)half, cast.warp_segments = (int)fminf(1500, 190000 / (float)cast.warps);
        f->warp = (VEC4){ -(float)(int)half, low, high, 1.0f };
    }
    if (rows || f->shot.x > -999) {
        const float half = clamp(reach * 1.25f / view.focal * f->size.z + 16, 40, 136) + 60 * near_cloth(t);
        const int   first = (int)clamp(view.target.y - reach * 1.4f / view.focal - 8 - 60 * near_cloth(t), 0, 190);
        cast.wefts = rows - first + 1 > 0 ? rows - first + 1 : 1, cast.weft_segments = (int)(half * 2 * clamp(420.0f / (float)cast.wefts, 3, 10));
        f->weft = (VEC4){ -half, half, (float)first, t < DARK_SEC ? 0 : 0.13f * (1 - near_cloth(t)) };
    }

    cast.lint = t < REVEAL_SEC ? 260 : 0;
    return cast;
}

Cast stage(double at, float width, float height, Frame *f)
{
    const float t = clamp((float)at, 0, LENGTH_SEC);
    memset(f, 0, sizeof *f);
    float reach;
    const View view = camera(t, width, height, f, &reach);
    loom(t, view, f);
    lighting(t, view, f);
    Cast cast = visible(t, view, reach, f);
    cast.solos = single_thread(t, f);
    return cast;
}
