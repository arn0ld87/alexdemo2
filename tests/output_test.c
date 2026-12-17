// Exercise the real callback and unit lifecycle without playing a note.
#include "../src/audio.c"
#include <assert.h>

void synth_init(void) {}
void synth_render(float *samples, uint32_t frames)
{
    for (uint32_t n = 0; n < 2 * frames; n++) samples[n] = .25f;
}

int main(void)
{
    assert(!audio_prepare(-1, 1, false));
    assert(!audio_prepare(1e250, 1, false));
    assert(!audio_prepare(2, 1, true));
    setenv("ALEX_AUDIO_FAULT", "thread", 1);
    assert(audio_prepare(0, 2.0 / RATE, true));
    assert(!finished && audio_track() && audio_track() && audio_ready());
    float samples[16];
    AudioBufferList buffers = { 1, {{ 2, sizeof samples, samples }} };
    AudioTimeStamp stamp = { .mHostTime = mach_absolute_time(), .mFlags = kAudioTimeStampHostTimeValid };
    pull(NULL, NULL, &stamp, 0, 8, &buffers);
    for (int i = 0; i < 16; i++) assert(samples[i] == .25f);
    assert(clock_pos == 8);
    audio_fade_out();
    pull(NULL, NULL, &stamp, 0, 8, &buffers);
    assert(samples[14] < samples[0]);
    assert(audio_stop() && audio_stop());
    setenv("ALEX_AUDIO_FAULT", "device", 1);
    assert(audio_prepare(1, 2, false));
    assert(!audio_start() && !unit && audio_time_at(host_time()) >= 1);
    assert(audio_stop() && audio_stop());
    assert(!finished);
    unsetenv("ALEX_AUDIO_FAULT");
    assert(audio_prepare(0, 3, false));
    assert(finished);
    // Read blocks while the worker is still publishing. Silence is allowed
    // only beyond the last release, never torn stereo frames.
    for (unsigned i = 0; i < 2048; i++) {
        pull(NULL, NULL, &stamp, 0, 8, &buffers);
        for (int j = 0; j < 16; j += 2)
            assert(samples[j] == samples[j+1] && (samples[j] == 0 || samples[j] == .25f));
    }
    assert(audio_track() && !finished && audio_stop());
    puts("output: lock-free atomics, fallback, loop, fade, silent clock, stop");
}
