#include "audio.h"
#include "config.h"
#include "score.h"
#include "synth.h"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>

#define BLOCK_FRAMES  1000
#define LEAD_FRAMES   (RATE * 3 / 2)                  // head start of the synthesizer before playback
#define FADE_STEP     (1.0f / (float)(FADE_SEC * RATE))

_Static_assert(TRACK_FRAMES % BLOCK_FRAMES == 0, "the synthesizer writes whole blocks");

// The whole piece fits into one static buffer. The synthesizer thread writes it once from front to back,
// the audio callback only reads what `rendered` has released. No locks, no allocation, no I/O in the callback.
static float            track[TRACK_FRAMES * 2];
static _Atomic uint32_t rendered;
static pthread_t        synth_thread;

// Owned by the audio callback once the unit runs.
static uint32_t play_pos;
static float    gain = 1.0f;

static _Atomic double origin;                         // host time at which frame 0 reaches the device, 0 before the start
static _Atomic bool   fade_request;
static _Atomic double latency;                        // written once by open_output() while the renderer already asks for the time
static double         seconds_per_tick, start_time;
static AudioUnit      unit;

#ifdef DEBUG_BUILD
static uint32_t         loop_from, loop_to;
static bool             muted;
static _Atomic uint32_t underruns;
static double           synth_seconds;
#endif

double host_time(void)
{
    return (double)mach_absolute_time() * seconds_per_tick;
}

static void *synth_main(void *unused)
{
    (void)unused;
    pthread_setname_np("synth");
#ifdef DEBUG_BUILD
    const uint64_t cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
#endif
    synth_init();
    for (uint32_t done = 0; done < TRACK_FRAMES; done += BLOCK_FRAMES) {
        synth_render(track + 2 * done, BLOCK_FRAMES);
        atomic_store_explicit(&rendered, done + BLOCK_FRAMES, memory_order_release);
    }
#ifdef DEBUG_BUILD
    synth_seconds = (double)(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - cpu) * 1e-9;
#endif
    return NULL;
}

void audio_prepare(double from)
{
    mach_timebase_info_data_t base;
    mach_timebase_info(&base);
    seconds_per_tick = (double)base.numer / base.denom * 1e-9;
    start_time       = from;
    play_pos         = (uint32_t)(from * RATE);
    score_init();                                     // before any thread reads it

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20);
    pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INITIATED, 0);
    if (pthread_create(&synth_thread, &attr, synth_main, NULL) != 0)
        synth_main(NULL);                             // slower start, same result
    pthread_attr_destroy(&attr);
}

bool audio_ready(void)
{
    uint32_t wanted = (uint32_t)(start_time * RATE) + LEAD_FRAMES;
    if (wanted > TRACK_FRAMES) wanted = TRACK_FRAMES;
    return atomic_load_explicit(&rendered, memory_order_acquire) >= wanted;
}

// Real-time thread.
static OSStatus pull(void *context, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *stamp,
                     UInt32 bus, UInt32 frames, AudioBufferList *io)
{
    (void)context, (void)flags, (void)bus;
    float         *out    = io->mBuffers[0].mData;
    const uint32_t ready  = atomic_load_explicit(&rendered, memory_order_acquire);
    const bool     fading = atomic_load_explicit(&fade_request, memory_order_relaxed);

    if (stamp->mFlags & kAudioTimeStampHostTimeValid)
        atomic_store_explicit(&origin, (double)stamp->mHostTime * seconds_per_tick - (double)play_pos / RATE,
                              memory_order_release);

    for (UInt32 i = 0; i < frames; i++) {
        float left = 0.0f, right = 0.0f;
        if (play_pos < ready) {
            left  = track[2 * play_pos]     * gain * gain;
            right = track[2 * play_pos + 1] * gain * gain;
            play_pos++;
        } else if (play_pos >= TRACK_FRAMES) {
            play_pos++;                               // keeps the clock running through the end of the track
        }                                             // otherwise the synthesizer is late: hold sound and picture
#ifdef DEBUG_BUILD
        else atomic_fetch_add_explicit(&underruns, 1, memory_order_relaxed);
        if (loop_to && play_pos >= loop_to) play_pos = loop_from;
        if (muted) left = right = 0.0f;
#endif
        if (fading) gain = gain > FADE_STEP ? gain - FADE_STEP : 0.0f;
        out[2 * i]     = left;
        out[2 * i + 1] = right;
    }
    return noErr;
}

static UInt32 hal_frames(AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope)
{
    const AudioObjectPropertyAddress address = { selector, scope, kAudioObjectPropertyElementMain };
    UInt32 value = 0, size = sizeof value;
    return AudioObjectGetPropertyData(object, &address, 0, NULL, &size, &value) == noErr ? value : 0;
}

// Time between the HAL output time stamp and the speaker. The audio unit itself reports 0 for this.
static double output_latency(void)
{
    AudioDeviceID device = 0;
    UInt32        size   = sizeof device;
    if (AudioUnitGetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &device, &size))
        return 0;

    Float64 rate = 0;
    size = sizeof rate;
    AudioObjectPropertyAddress address = { kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
                                           kAudioObjectPropertyElementMain };
    if (AudioObjectGetPropertyData(device, &address, 0, NULL, &size, &rate) || rate <= 0)
        return 0;

    UInt32        frames = hal_frames(device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput);
    AudioStreamID streams[16];
    size              = sizeof streams;
    address.mSelector = kAudioDevicePropertyStreams;
    address.mScope    = kAudioObjectPropertyScopeOutput;
    if (AudioObjectGetPropertyData(device, &address, 0, NULL, &size, streams) == noErr && size >= sizeof streams[0])
        frames += hal_frames(streams[0], kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal);
    return frames / rate;
}

static OSStatus open_output(void)
{
    const AudioComponentDescription wanted = { kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput,
                                               kAudioUnitManufacturer_Apple, 0, 0 };
    const AudioComponent component = AudioComponentFindNext(NULL, &wanted);
    if (!component) return kAudioHardwareUnspecifiedError;
    OSStatus status = AudioComponentInstanceNew(component, &unit);
    if (status) return status;

    const AudioStreamBasicDescription format = {
        .mSampleRate = RATE, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked,
        .mBytesPerPacket = 8, .mFramesPerPacket = 1, .mBytesPerFrame = 8, .mChannelsPerFrame = 2, .mBitsPerChannel = 32,
    };
    const AURenderCallbackStruct callback = { pull, NULL };
    if ((status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof format)) ||
        (status = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback, sizeof callback)) ||
        (status = AudioUnitInitialize(unit)))
        return status;

    atomic_store_explicit(&latency, output_latency(), memory_order_relaxed);
    return AudioOutputUnitStart(unit);
}

void audio_start(void)
{
    // A provisional origin lets the piece run and end on time even if no callback ever arrives.
    // The first callback replaces it with the real one while the picture is still black.
    atomic_store(&origin, host_time() - start_time);
    const OSStatus status = open_output();
    if (status) fprintf(stderr, "alexdemo-64k: no audio output (error %d), running silent\n", (int)status);
}

double audio_time_at(double host)
{
    const double zero = atomic_load_explicit(&origin, memory_order_acquire);
    return zero == 0.0 ? -1.0 : host - zero - atomic_load_explicit(&latency, memory_order_relaxed);
}

void audio_fade_out(void) { atomic_store(&fade_request, true); }
void audio_stop(void)     { if (unit) AudioOutputUnitStop(unit); }

#ifdef DEBUG_BUILD
void audio_loop(double from, double to)
{
    loop_from = (uint32_t)(from * RATE);
    loop_to   = (uint32_t)(to * RATE);
}
void     audio_mute(void)      { muted = true; }
double   audio_latency(void)   { return latency; }
uint32_t audio_underruns(void) { return atomic_load(&underruns); }
double   audio_synth_seconds(void) { pthread_join(synth_thread, NULL); return synth_seconds; }
const float *audio_track(void)
{
    while (atomic_load_explicit(&rendered, memory_order_acquire) < TRACK_FRAMES) usleep(2000);
    return track;
}
#endif
