// The score: one table of events that drives both the synthesizer and the picture.
// What sounds moves, and what moves sounds.
#ifndef SCORE_H
#define SCORE_H

#include <stdint.h>

#define SHAFTS 5                  // D3, A3, E4, B4, F#5. The fifth one stays silent until 45.0 s.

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
    float   strength;             // 0 to 1
    float   place;                // -1 left, 1 right
    float   ratio;                // pitch relative to D3 (PLUCK, PARTIAL)
    float   length;               // seconds the weft needs to cross (SHOT)
    uint8_t kind, shaft;
    int8_t  octave;
} Event;

#define SCORE_MAX 1024

extern Event score[SCORE_MAX];    // sorted by time
extern int   score_length;

void  score_init(void);
float score_tension(float time);  // 0 slack, 1 in tune. Pitch follows its square root, as on a real string.
int   score_bar(float time);      // 1 to 25
float score_root(int bar);        // bass note relative to D3

#endif
