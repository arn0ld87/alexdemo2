// The score: what is played, when and at which pitch. One table of events drives both the synthesizer and the picture,
// the strokes of the bows and of the bass are held notes next to it. What sounds moves, and what moves sounds.
// The rules of the harmony live here, `make test` checks them.
#ifndef SCORE_H
#define SCORE_H

#include "config.h"

#include <stdint.h>

#define SHAFTS 5                  // D3, A3, E4, B4, F#5. The fifth one stays silent until 45.0 s.
#define GAP    9                  // a TICK in place of the missing fifth note: it glints and makes no sound

typedef enum {
    TICK,                         // a glint on the silk
    RATCHET,                      // one click of the ratchet, the threads tighten
    PLUCK,                        // a string of the given shaft
    SHOT,                         // the weft flies across, `place` is the side it starts from
    BEAT,                         // the reed packs the weft
    TREADLE,                      // the shed changes
    PARTIAL,                      // the last thread rings in `shaft` loops
    KINDS
} Kind;

typedef struct {
    float   time;                 // second of the piece
    float   strength;             // 0 to 1, the hardest strums go a little beyond
    float   place;                // -1 left, 1 right
    float   ratio;                // pitch relative to D3 (PLUCK, PARTIAL)
    float   length;               // seconds the weft needs to cross (SHOT)
    uint8_t kind, shaft;
    int8_t  octave;
    bool    fifth;                // may the fifth partial sound? (PLUCK)
} Event;

#define SCORE_MAX 1024

extern const Event *const score;    // sorted by time
extern int   score_length;

void  score_init(void);          // call once before starting workers, then all readers see immutable notes
float score_tension(float time);  // 0 slack, 1 in tune. Pitch follows its square root, as on a real string.

// Strokes. Beats count from 0, the pitch is relative to D3. `fifth`: may the fifth partial sound?
typedef struct {
    float beat, beats, ratio, level, place;
    float attack, release;        // seconds
    float bright;                 // Hz
    bool  fifth;                  // set by score_init()
} Bow;

typedef struct {
    float beat, beats, level;
    float ratio;                  // both set by score_init()
    bool  fifth;
} Cord;

#define BOW_COUNT  64
#define CORD_COUNT 26

extern const Bow *const bows;      // the order is part of the sound: the players drift by their number
extern const Cord *const cords;    // the bass, one note at a time, sorted by beat

// Silk on silk turns into these strings as its resonances narrow. Pitch relative to D3.
#define RUBS 8
static inline float score_rub(int string, float time)      // inline, so the synthesizer folds the constants
{
    static const float ratios[RUBS] = { 1, 1.5f, 2, 2.25f, 3, 4.5f, 4, 6 };
    return time >= REVEAL_SEC && string == 5 ? 5 : ratios[string];             // E becomes the F sharp
}

#endif
