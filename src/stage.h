// Camera, light and loom as a pure function of time. Nothing is simulated, so every moment can be drawn directly.
#ifndef STAGE_H
#define STAGE_H

#include "config.h"
#include <stdint.h>

// How many threads and segments the moment needs.
typedef struct {
    int warps, warp_segments, wefts, weft_segments, solos, lint;
} Cast;

// The weaving draft: 1 where the warp thread lies on top. Holds plain weave, twill, and satin with the word.
extern uint8_t draft[ROWS][COLUMNS];

void stage_init(void);              // needs score_init()
Cast stage(double time, float width, float height, Frame *frame);

#endif
