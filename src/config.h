// Shared by C, Objective-C and Metal: the time grid of the piece and the per-frame parameters.
// Every constant here follows from DIRECTION.md: 25 bars of 4/4 at 96 BPM.
#ifndef CONFIG_H
#define CONFIG_H

#define RATE          48000
#define BEAT_FRAMES   30000                      // 0.625 s, exact on the sample grid
#define BARS          25
#define BEATS         (BARS * 4)
#define TRACK_FRAMES  (BEATS * BEAT_FRAMES)      // 3,000,000 frames
#define BEAT_SEC      ((float)BEAT_FRAMES / RATE)  // 0.625 s
#define BAR_SEC       (4 * BEAT_SEC)             // 2.5 s
#define LENGTH_SEC    (BARS * BAR_SEC)           // 62.5 s
#define REVEAL_SEC    (18 * BAR_SEC)             // 45 s, the fifth thread: F sharp, light, the word

#define COLUMNS       384                        // warp threads in the weaving draft
#define ROWS          192                        // weft threads in the weaving draft

#ifdef __METAL_VERSION__
#define VEC4 float4
#else
#include <simd/simd.h>
#define VEC4 simd_float4
#endif

// Everything the picture depends on at one moment. World units are thread spacings: x across the warp,
// y along the warp, z towards the viewer of the finished cloth.
typedef struct {
    VEC4 eye, right, up, forward;   // camera. eye.w: focal length in half picture heights
    VEC4 lens;                      // focus distance, aperture in pixels, smallest half width in pixels, exposure
    VEC4 size;                      // width, height of the picture in pixels, aspect, fade
    VEC4 clock;                     // time, tension, warmth of the silk, headroom of the display
    VEC4 lamp[2];                   // position, intensity
    VEC4 aim[2];                    // direction, cosine of the cone
    VEC4 glow[2];                   // color, softness of the cone
    VEC4 mask[2];                   // 0 none, 1 along y, 2 along x; center; reach below and above it
    VEC4 fill;                      // color of the weak cold light, brightness of the threads in the air
    VEC4 warp;                      // first thread, first y, last y, power of the distribution along y
    VEC4 weft;                      // first x, last x, first row, extra width of the sheen: size of the lamp
    VEC4 cloth;                     // rows that are woven, height of the shed, its closed end, change of the shed 0...1
    VEC4 shot;                      // flying weft: y, start x, tip x, light of the fell
    VEC4 wave;                      // ripple through the cloth: age, strength, direction, calm sway
    VEC4 pluck[10];                 // per shaft the two latest plucks: age, strength, place, octave
    VEC4 solo;                      // the single thread: brightness, tautness, glint position, glint strength
    VEC4 loops;                     // number of loops, amplitude, phase, brightness of the loose companions
    VEC4 hall;                      // threads as a hyperboloid around the camera: curvature (0 flat), twist, near end, far end
} Frame;

#endif
