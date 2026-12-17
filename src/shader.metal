// Stage 1 placeholder picture: one string, and the number of its loops is the number of the partial that sounds.
// The time grid below it shows bars, sections and the playhead. Stage 3 replaces this file.
// config.h is prepended by the Makefile, the result is embedded as source text and compiled at start-up.
#include <metal_stdlib>
using namespace metal;

struct Raster {
    float4 position [[position]];
};

vertex Raster screen_vertex(uint id [[vertex_id]])
{
    const float2 corner = float2((id << 1) & 2, id & 2);       // one triangle that covers the target
    return { float4(corner * 2.0 - 1.0, 0.0, 1.0) };
}

static float hash(float3 p)
{
    p = fract(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

// Must match partial_of() in synth.c.
static float partial(float beat)
{
    return beat * BEAT_SEC < REVEAL_SEC ? fmod(beat, 4.0) + 1.0 : fmod(beat, 5.0) + 1.0;
}

// Coverage of a line of the given half width at distance d, one pixel of antialiasing.
static float line(float d, float half_width, float pixel)
{
    return saturate((half_width - abs(d)) / pixel + 0.5);
}

fragment float4 screen_fragment(Raster in [[stage_in]], constant Frame &frame [[buffer(0)]])
{
    const float  aspect = frame.size.x / frame.size.y;
    const float  pixel  = 1.0 / frame.size.y;
    const float2 p      = float2(in.position.x * pixel - 0.5 * aspect, 0.5 - in.position.y * pixel);
    const float  t      = frame.time;
    float3 color = 0.0;

    if (t >= 0.0 && t < LENGTH_SEC) {
        const float beat  = floor(t / BEAT_SEC);
        const float age   = t - beat * BEAT_SEC;
        const bool  plays = beat < BEATS - 3;
        const float loops = plays ? partial(beat) : 1.0;

        // Standing wave: fast visible oscillation, decaying until the next pluck.
        const float half_length = 0.42 * aspect;
        const float s     = (p.x + half_length) / (2.0 * half_length);
        const float swing = (plays ? 0.075 : 0.0) * exp(-3.2 * age) * cos(age * 2.0 * M_PI_F * 7.0);
        const float wave  = swing * sin(loops * M_PI_F * s);
        const float slope = swing * cos(loops * M_PI_F * s) * loops * M_PI_F / (2.0 * half_length);
        const float d     = (p.y - 0.06 - wave) / sqrt(1.0 + slope * slope);
        const float on    = step(0.0, s) * step(s, 1.0);

        const float  flash  = plays ? exp(-7.0 * age) : 0.0;
        const float3 silver = float3(0.62, 0.66, 0.72), ivory = float3(0.86, 0.74, 0.52);
        const float3 tint   = mix(silver, ivory, step(REVEAL_SEC, t));
        color += tint * line(d, 0.0011, pixel) * on * (0.35 + 1.25 * flash);
        color += tint * on * flash * 0.0007 / (abs(d) + 0.004);

        // Grid: 25 bars, the playhead, and a marker on the reveal.
        const float at    = s * LENGTH_SEC;
        const float bar   = abs(at - round(at / BAR_SEC) * BAR_SEC) / LENGTH_SEC * 2.0 * half_length;
        const float y     = p.y + 0.40;
        const float tick  = line(bar, 0.0006, pixel) * line(y, 0.006, pixel);
        const float run   = line(y, 0.0006, pixel) * (at < t ? 0.5 : 0.10);
        const float head  = line((at - t) / LENGTH_SEC * 2.0 * half_length, 0.0011, pixel) * line(y, 0.014, pixel);
        const float mark  = line((at - REVEAL_SEC) / LENGTH_SEC * 2.0 * half_length, 0.0011, pixel) * line(y, 0.011, pixel);
        color += on * (silver * (0.16 * tick + 0.5 * run + 0.9 * head) + float3(0.45, 0.02, 0.01) * mark);
    }

    color *= frame.fade;
    // Triangular noise of one 10 bit step, added in display gamma so that dark gradients stay free of bands.
    const float n = hash(float3(in.position.xy, fract(t) * 61.0)) + hash(float3(in.position.yx, fract(t) * 47.0)) - 1.0;
    color = pow(max(pow(max(color, 0.0), 1.0 / 2.2) + n / 1023.0, 0.0), 2.2);
    return float4(min(color, frame.headroom), 1.0);
}
