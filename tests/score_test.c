// Checks the score against the rules of DIRECTION.md. Needs neither a GPU nor a sound device.
#include "../src/score.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { D = 0, E = 2, F_SHARP = 4, G = 5, B = 9, C_SHARP = 11 };          // semitones above D

static int failures;

static void __attribute__((format(printf, 1, 2))) fail(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    fputs("FAIL  ", stdout), vprintf(format, values), putchar('\n');
    va_end(values);
    failures++;
}

static int note_of(float ratio)
{
    const int semitones = (int)lrintf(12 * log2f(ratio));
    return ((semitones % 12) + 12) % 12;
}

// Cents between two pitches, octaves ignored.
static float apart(float a, float b)
{
    const float octaves = log2f(a / b);
    return fabsf(octaves - roundf(octaves)) * 1200;
}

// Rule 1: no F sharp before the reveal, neither as a note nor as the fifth partial of one.
static void check_f_sharp(const char *who, float time, float ratio, bool fifth)
{
    if (time >= REVEAL_SEC) return;
    if (note_of(ratio) == F_SHARP) fail("%s plays an F sharp at %.3f s", who, time);
    if (fifth && note_of(5 * ratio) == F_SHARP) fail("%s lets the fifth partial sound an F sharp at %.3f s", who, time);
}

// Rule 2: C sharp is heard twice, as the resolution of D. Only the notes count, not their partials.
static void check_c_sharp(const char *who, float time, float ratio)
{
    if (note_of(ratio) == C_SHARP && time != 41.25f && time != 53.75f) fail("%s plays a C sharp at %.3f s", who, time);
}

// Rule 3: B is a fifth above E or a third above G, never in between, and it agrees with the bass.
static void check_b(const char *who, float from, float to, float ratio)
{
    if (note_of(ratio) != B) return;
    const bool fifth = apart(ratio, 27.0f / 8) < 0.1f, third = apart(ratio, 10.0f / 3) < 0.1f;
    if (!fifth && !third) fail("%s plays a B that is neither the fifth of E nor the third of G at %.3f s", who, from);
    for (int i = 0; i < CORD_COUNT; i++) {                        // a bass note rules until the next one
        const float start = cords[i].beat * BEAT_SEC, end = i + 1 < CORD_COUNT ? cords[i + 1].beat * BEAT_SEC : LENGTH_SEC;
        if ((from == to ? start > from : start >= to) || end <= from) continue;
        const int bass = note_of(cords[i].ratio);
        if ((bass == E && !fifth) || (bass == G && !third)) fail("%s plays a B out of tune with the bass at %.3f s", who, from);
    }
}

static void check_note(const char *who, float from, float to, float ratio, bool fifth)
{
    if (!(ratio > 0) || !isfinite(ratio)) {
        fail("%s has no pitch at %.3f s", who, from);
        return;
    }
    check_f_sharp(who, from, ratio, fifth);
    check_c_sharp(who, from, ratio);
    check_b(who, from, to, ratio);
}

static void check_events(void)
{
    if (score_length < 1 || score_length > SCORE_MAX) fail("the score has %d events", score_length);
    for (int i = 0; i < score_length; i++) {
        const Event *e = &score[i];
        if (!(e->time >= 0 && e->time < LENGTH_SEC)) fail("event %d lies outside of the piece: %.3f s", i, e->time);
        if (i && e->time < score[i - 1].time) fail("event %d is not in order at %.3f s", i, e->time);
        if (!(e->strength > 0 && e->strength < 1.15f)) fail("event %d has the strength %.3f", i, e->strength);
        if (!(fabsf(e->place) <= 1)) fail("event %d has the place %.3f", i, e->place);
        switch ((Kind)e->kind) {
            case PLUCK:
                if (e->shaft >= SHAFTS || e->octave < -1 || e->octave > 2) fail("no string for the pluck at %.3f s", e->time);
                check_note("a plucked string", e->time, e->time, e->ratio, e->fifth);
                break;
            case TICK:
                if (e->shaft == GAP) break;                       // silent
                if (e->shaft >= SHAFTS) fail("the glint at %.3f s has shaft %d", e->time, e->shaft);
                check_note("a glint", e->time, e->time, e->ratio, false);
                break;
            case PARTIAL:
                check_note("the last thread", e->time, e->time, e->ratio, false);
                break;
            case SHOT:
                if (!(e->length > 0)) fail("the weft at %.3f s has no length", e->time);
                break;
            case RATCHET: case BEAT: case TREADLE: break;
            default: fail("event %d has the unknown kind %d", i, e->kind);
        }
    }
}

// Ties are not encoded as voice IDs. Require a D still held at the same
// stereo position and octave for each resolving bow, without relying on row order.
static unsigned resolutions(const Bow *notes)
{
    unsigned mask = 0;
    for (int i = 0; i < BOW_COUNT; i++) {
        const Bow *c = &notes[i];
        if (note_of(c->ratio) != C_SHARP) continue;
        bool resolved = false;
        for (int j = 0; j < BOW_COUNT; j++) {
            const Bow *d = &notes[j];
            if (d->beat < c->beat && d->beat + d->beats >= c->beat && d->place == c->place &&
                note_of(d->ratio) == D && fabsf(d->ratio * 15 - c->ratio * 16) < 0.001f)
                resolved = true;
        }
        if (!resolved) return 0;
        mask |= c->beat == 66 ? 1u : c->beat == 86 ? 2u : 0u;
    }
    return mask;
}

static void check_strokes(void)
{
    if (resolutions(bows) != 3) fail("missing D to C sharp resolution at 41.25 or 53.75 s");
    Bow copy[BOW_COUNT];
    for (unsigned remove = 1; remove <= 3; remove++) {
        memcpy(copy, bows, sizeof copy);
        for (int i = 0; i < BOW_COUNT; i++)
            if (note_of(copy[i].ratio) == C_SHARP && (remove & (copy[i].beat == 66 ? 1u : 2u))) copy[i].ratio = 4;
        if (resolutions(copy) != (3u ^ remove)) fail("undetected C sharp mutation %u", remove);
    }
    for (int i = 0; i < BOW_COUNT; i++) {
        const Bow  *b    = &bows[i];
        const float from = b->beat * BEAT_SEC, to = from + b->beats * BEAT_SEC + b->release;
        if (!(from >= 0 && b->beats > 0 && to <= LENGTH_SEC)) fail("bow %d lies outside of the piece: %.3f to %.3f s", i, from, to);
        if (!(b->level > 0 && b->attack > 0 && b->release > 0 && b->bright > 0 && fabsf(b->place) <= 1)) fail("bow %d has a value out of range", i);
        // Harmony governs the held interval [on, off), not the release tail.
        check_note("a bow", from, from + b->beats * BEAT_SEC, b->ratio, b->fifth);
    }
    for (int i = 0; i < CORD_COUNT; i++) {
        const Cord *c    = &cords[i];
        const float from = c->beat * BEAT_SEC, to = from + c->beats * BEAT_SEC;
        if (!(from >= 0 && c->beats > 0 && to <= LENGTH_SEC && c->level > 0)) fail("bass note %d has a value out of range", i);
        if (i && c->beat < cords[i - 1].beat + cords[i - 1].beats) fail("bass note %d starts before the last one ends", i);
        check_note("the bass", from, from, c->ratio, c->fifth);
    }
}

static void check_rub(void)
{
    for (int step = 0; step < (int)(LENGTH_SEC * 100); step++)
        for (int i = 0; i < RUBS; i++) check_f_sharp("the rubbing silk", (float)step / 100, score_rub(i, (float)step / 100), false);
}

int main(void)
{
    score_init();
    check_events();
    check_strokes();
    check_rub();
    if (failures) {
        printf("%d of the rules of the score are broken\n", failures);
        return 1;
    }
    printf("score: %d events, %d bow strokes and %d bass notes keep the rules\n", score_length, BOW_COUNT, CORD_COUNT);
    return 0;
}
