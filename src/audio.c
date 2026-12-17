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
#include <dispatch/dispatch.h>
#include <stdlib.h>
#include <string.h>
#include "timeline.h"

#define BLOCK_FRAMES  1000
#define LEAD_FRAMES   (RATE * 3 / 2)                  // head start of the synthesizer before playback
#define FADE_STEP     (1.0f / (float)(FADE_SEC * RATE))

_Static_assert(TRACK_FRAMES % BLOCK_FRAMES == 0, "the synthesizer writes whole blocks");

// The whole piece fits into one static buffer. The synthesizer thread writes it once from front to back,
// the audio callback only reads what `rendered` has released. No locks, no allocation, no I/O in the callback.
static float            track[TRACK_FRAMES * 2];
static _Atomic uint32_t rendered;
static pthread_t        synth_thread;
static dispatch_semaphore_t finished;
static _Atomic bool     cancel;
static bool             initialized, running;
static uint32_t         first_frame, end_frame;
static bool             repeat;

#ifdef DEBUG_BUILD
static bool inject(const char *step)
{
    const char *fault = getenv("ALEX_AUDIO_FAULT");
    return fault && !strcmp(step, fault);
}
#else
#define inject(step) false
#endif

// Owned by the audio callback once the unit runs.
static uint32_t play_pos;
static uint64_t clock_pos;   // does not wrap at a debug loop boundary
static float    gain = 1.0f;

static _Atomic double origin;                         // host time at which frame 0 reaches the device, 0 before the start
static _Atomic bool   fade_request;
static _Atomic double latency;                        // written once by open_output() while the renderer already asks for the time
static double         seconds_per_tick, start_time;
static AudioUnit      unit;

#ifdef DEBUG_BUILD
static bool             muted;
static _Atomic uint32_t underruns;
static double           synth_seconds;
#endif

double host_time(void)
{
    return (double)mach_absolute_time() * seconds_per_tick;
}

static void synthesize(void)
{
#ifdef DEBUG_BUILD
    const uint64_t cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
#endif
    synth_init();
    for (uint32_t done = 0; done < TRACK_FRAMES; done += BLOCK_FRAMES) {
        if (atomic_load_explicit(&cancel, memory_order_relaxed)) break;
        synth_render(track + 2 * done, BLOCK_FRAMES);
        atomic_store_explicit(&rendered, done + BLOCK_FRAMES, memory_order_release);
    }
#ifdef DEBUG_BUILD
    synth_seconds = (double)(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - cpu) * 1e-9;
#endif
}

static void *synth_main(void *unused)
{
    (void)unused;
    pthread_setname_np("synth");
    synthesize();
    dispatch_semaphore_signal(finished);
    return NULL;
}

// Only the main thread owns the join token. The synchronous fallback never creates one.
static bool finish_synth(void)
{
    if (!finished) return true;
    const int64_t timeout = (cancel ? 3 : 30) * (int64_t)NSEC_PER_SEC;
    if (dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, timeout))) {
        fputs("synth timeout, worker storage retained until process exit\n", stderr);
        return false;
    }
    const int error = pthread_join(synth_thread, NULL);
    dispatch_release(finished);
    finished = NULL;
    if (error) fprintf(stderr, "synth join: %s\n", strerror(error));
    return !error;
}

bool audio_prepare(double from, double to, bool loop)
{
    if (!playable(from, to) || finished || unit) return false;
    if (!atomic_is_lock_free(&rendered) || !atomic_is_lock_free(&origin) || !atomic_is_lock_free(&fade_request)) {
        fputs("non-lock-free audio atomics\n", stderr);
        return false;
    }
    mach_timebase_info_data_t base;
    mach_timebase_info(&base);
    seconds_per_tick = (double)base.numer / base.denom * 1e-9;
    first_frame = play_pos = (uint32_t)(from * RATE);
    clock_pos = first_frame;
    end_frame = (uint32_t)(to * RATE);
    if (end_frame <= first_frame) return false;
    start_time = (double)first_frame / RATE;
    repeat = loop;
    rendered = 0;
    fade_request = cancel = false;
    origin = latency = 0;
    gain = 1;
#ifdef DEBUG_BUILD
    underruns = 0;
    synth_seconds = 0;
#endif
    finished = dispatch_semaphore_create(0);
    if (finished && !inject("thread") && !pthread_create(&synth_thread, NULL, synth_main, NULL)) return true;
    if (finished) dispatch_release(finished);
    finished = NULL;
    fputs("synth thread unavailable, rendering synchronously\n", stderr);
    synthesize();
    return true;
}

bool audio_ready(void)
{
    uint32_t wanted = first_frame + LEAD_FRAMES;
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
        atomic_store_explicit(&origin, (double)stamp->mHostTime * seconds_per_tick - (double)clock_pos / RATE,
                              memory_order_release);

    for (UInt32 i = 0; i < frames; i++) {
        float left = 0.0f, right = 0.0f;
        if (repeat && play_pos >= end_frame) play_pos = first_frame;
        if (play_pos >= end_frame) {
            clock_pos++;                              // the device clock continues under the silent tail
        } else if (play_pos < ready) {
            left  = track[2 * play_pos]     * gain * gain;
            right = track[2 * play_pos + 1] * gain * gain;
            play_pos++;
            clock_pos++;
        }                                             // otherwise the synthesizer is late: hold sound and picture
#ifdef DEBUG_BUILD
        else atomic_fetch_add_explicit(&underruns, 1, memory_order_relaxed);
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

static OSStatus open_output(const char **step)
{
    const AudioComponentDescription wanted = { kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput,
                                               kAudioUnitManufacturer_Apple, 0, 0 };
    const AudioComponent component = AudioComponentFindNext(NULL, &wanted);
    *step = "find output";
    if (!component || inject("device")) return kAudioHardwareUnspecifiedError;
    *step = "create unit";
    OSStatus status = AudioComponentInstanceNew(component, &unit);
    if (status) return status;

    const AudioStreamBasicDescription format = {
        .mSampleRate = RATE, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked,
        .mBytesPerPacket = 8, .mFramesPerPacket = 1, .mBytesPerFrame = 8, .mChannelsPerFrame = 2, .mBitsPerChannel = 32,
    };
    const AURenderCallbackStruct callback = { pull, NULL };
    *step = "stream format";
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof format);
    if (status || inject("format")) return status ? status : kAudio_ParamError;
    *step = "render callback";
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback, sizeof callback);
    if (status) return status;
    *step = "initialize unit";
    if ((status = AudioUnitInitialize(unit))) return status;
    initialized = true;
    atomic_store(&latency, output_latency());
    *step = "start unit";
    if (inject("start")) return kAudioHardwareUnspecifiedError;
    status = AudioOutputUnitStart(unit);
    running = !status;
    return status;
}

static bool check_status(const char *step, OSStatus status)
{
    if (status) fprintf(stderr, "alexdemo-64k: %s failed (%d)\n", step, (int)status);
    return !status;
}

static bool close_output(void)
{
    bool ok = true;
    if (running) ok &= check_status("stop", AudioOutputUnitStop(unit));
    if (initialized) ok &= check_status("uninitialize", AudioUnitUninitialize(unit));
    if (unit) ok &= check_status("dispose", AudioComponentInstanceDispose(unit));
    running = initialized = false;
    unit = NULL;
    return ok;
}

bool audio_start(void)
{
    const char *step = "output";
    const OSStatus status = open_output(&step);
    if (check_status(step, status)) return true;
    close_output();
    latency = 0;
    atomic_store(&origin, host_time() - start_time);
    fputs("alexdemo-64k: running silent on host clock\n", stderr);
    return false;
}

bool audio_check_clock(void)
{
    if (atomic_load(&origin) != 0) return true;
    fputs("audio: no host timestamp after startup, using host clock\n", stderr);
    close_output();
    latency = 0;
    atomic_store(&origin, host_time() - start_time);
    return false;
}

double audio_time_at(double host)
{
    const double zero = atomic_load_explicit(&origin, memory_order_acquire);
    if (zero == 0.0) return -1.0;
    const double t = host - zero - atomic_load_explicit(&latency, memory_order_relaxed);
    const double end = (double)end_frame / RATE;
    if (t < start_time) return -1;
    if (repeat && t >= end) return start_time + fmod(t - start_time, end - start_time);
    return t;
}

void audio_fade_out(void) { atomic_store(&fade_request, true); }
bool audio_stop(void)
{
    const bool ok = close_output();
    cancel = true;
    return finish_synth() && ok;
}

#ifdef DEBUG_BUILD
void     audio_mute(void)      { muted = true; }
double   audio_latency(void)   { return latency; }
uint32_t audio_underruns(void) { return atomic_load(&underruns); }
double   audio_synth_seconds(void) { return finished ? -1 : synth_seconds; }
const float *audio_track(void)
{
    if (!finish_synth() || atomic_load_explicit(&rendered, memory_order_acquire) < TRACK_FRAMES) return NULL;
    return track;
}
#endif
