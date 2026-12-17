// Audio output and the master clock. All visual time derives from audio_time_at().
#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#define FADE_SEC 0.25                      // picture and sound after Escape

// Host time in seconds, on the same base as CACurrentMediaTime() and display link timestamps.
double host_time(void);

// Start synthesis for [from, to) in seconds after score_init(). Thread failure falls back to synchronous rendering.
bool audio_prepare(double from, double to, bool loop);

// True once the synthesizer is far enough ahead of the start position.
bool audio_ready(void);

// Opens the default output. Without a usable device the clock runs on host time, so the piece still ends on time.
bool audio_start(void);
bool audio_check_clock(void);  // fall back if the device has not delivered a host timestamp

// Second of the piece that is heard at the given host time. Negative until the first sample has been scheduled.
double audio_time_at(double host);

// Click-free fade over FADE_SEC after Escape.
void audio_fade_out(void);
bool audio_stop(void);

#ifdef DEBUG_BUILD
void     audio_mute(void);
double   audio_latency(void);                       // seconds between the device time stamp and the ear
uint32_t audio_underruns(void);
double   audio_synth_seconds(void);                 // CPU time of the synthesizer for the whole track
const float *audio_track(void);                     // waits for the complete render, interleaved stereo
#endif

#endif
