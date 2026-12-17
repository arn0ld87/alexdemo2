// Shared by C, Objective-C and Metal: the time grid of the piece and the per-frame parameters.
// Every constant here follows from DIRECTION.md: 25 bars of 4/4 at 96 BPM.
#ifndef CONFIG_H
#define CONFIG_H

#define RATE          48000
#define BEAT_FRAMES   30000                      // 0.625 s, exact on the sample grid
#define BARS          25
#define BEATS         (BARS * 4)
#define TRACK_FRAMES  (BEATS * BEAT_FRAMES)      // 3,000,000 frames
#define BEAT_SEC      0.625f
#define BAR_SEC       2.5f
#define LENGTH_SEC    62.5f
#define REVEAL_SEC    45.0f                      // the fifth thread: F sharp, light, the word

#ifdef __METAL_VERSION__
#define VEC2 float2
#else
#include <simd/simd.h>
#define VEC2 simd_float2
#endif

typedef struct {
    VEC2  size;       // target size in pixels
    float time;       // second of the piece that is audible while this frame is on the panel
    float fade;       // 1 in normal operation, runs to 0 after Escape
    float headroom;   // brightest displayable value relative to SDR white, 1 means no EDR
    float unused;
} Frame;

#endif
