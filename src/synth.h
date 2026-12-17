// The synthesizer renders the piece strictly from front to back. It runs on one worker thread,
// ahead of the playback position, and never inside the audio callback.
#ifndef SYNTH_H
#define SYNTH_H

#include <stdint.h>

void synth_init(void);

// Writes the next `frames` frames of interleaved stereo.
void synth_render(float *out, uint32_t frames);

#endif
