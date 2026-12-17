#import <QuartzCore/QuartzCore.h>
#import "debug.h"
#import "audio.h"
#import "config.h"
#import "video.h"

#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "timeline.h"
#include <signal.h>
#include <errno.h>

static const char usage[] =
    "alexdemo-debug [options]\n"
    "  without a window:\n"
    "    --wav FILE             render the whole track as 32 bit float WAV\n"
    "    --frames DIR T ...     write one PNG per time, A:B:STEP adds a range\n"
    "    --raw FPS A B          write RGBA8 frames to stdout, for ffmpeg\n"
    "    --bench T ...          GPU time per frame at these times, A:B:STEP adds a range\n"
    "    --size W H             size of the pictures, default 3420 2224 (the framebuffer of this Mac)\n"
    "  with the window:\n"
    "    --from T --to T        play this part, --loop repeats it\n"
    "    --mute                 no sound, same clock\n"
    "    --hidden               invisible window without focus, to measure while the Mac is in use\n"
    "    --log FILE             per-frame times as CSV\n";

bool debug_hidden;
double debug_end = LENGTH_SEC;
static const char *log_path;

static void __attribute__((noreturn)) fatal(const char *reason)
{
    fprintf(stderr, "alexdemo-debug: %s\n", reason);
    exit(1);
}

static void __attribute__((noreturn)) fail(const char *reason, const char *value)
{
    fprintf(stderr, "%s: %s\n%s", reason, value, usage);
    exit(2);
}

// The whole text has to be a finite number.
static double number(const char *text)
{
    char        *end;
    const double value = strtod(text, &end);
    if (end == text || *end || !isfinite(value)) fail("not a number", text);
    return value;
}

// MARK: offline pictures

#define MAX_SIDE  8192                                 // keeps width * height * 8 far inside an int
#define MIN_PEAK  0.1f                                 // a quieter track counts as silent

static int              width = 3420, height = 2224;
static id<MTLDevice>       device;
static id<MTLCommandQueue> queue;
static id<MTLTexture>      target;
static id<MTLBuffer>       readback;

static int side(const char *text)
{
    const double value = number(text);
    if (value < 1 || value > MAX_SIDE || value != floor(value)) fail("size must be a whole number from 1 to 8192", text);
    return (int)value;
}

static void offline_init(void)
{
    if (target) return;
    device = MTLCreateSystemDefaultDevice();
    queue  = [device newCommandQueue];
    if (!queue) fatal("no Metal device or command queue");
    NSString *error = video_init(device);
    if (error) {
        fprintf(stderr, "%s\n", error.UTF8String);
        exit(1);
    }
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:VIDEO_PIXEL_FORMAT
                                                                                          width:(NSUInteger)width
                                                                                         height:(NSUInteger)height
                                                                                      mipmapped:NO];
    descriptor.usage       = MTLTextureUsageRenderTarget;
    descriptor.storageMode = MTLStorageModePrivate;
    target   = [device newTextureWithDescriptor:descriptor];
    readback = [device newBufferWithLength:(NSUInteger)(width * height * 8) options:MTLResourceStorageModeShared];
    if (!target || !readback) {
        fprintf(stderr, "no GPU memory for %d x %d\n", width, height);
        exit(1);
    }
}

static void completed(id<MTLCommandBuffer> commands)
{
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [commands addCompletedHandler:^(id<MTLCommandBuffer> unused) {
        (void)unused;
        dispatch_semaphore_signal(done);
    }];
    [commands commit];
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC))) fatal("GPU timeout");
    if (commands.status != MTLCommandBufferStatusCompleted || getenv("ALEX_GPU_ERROR"))
        fatal(commands.error.localizedDescription.UTF8String ?: "GPU command failed");
}

// Separate spans like the live run. Readback is excluded from benchmarks.
static Record draw(double time, bool read)
{
    Record r = { .time = time };
    double start = CACurrentMediaTime();
    id<MTLCommandBuffer> scene = [queue commandBuffer];
    if (!video_scene(scene, width, height, time, 1, 1)) fatal("scene encoding failed");
    id<MTLCommandBuffer> film = [queue commandBuffer];
    if (!video_film(film, target)) fatal("film encoding failed");
    if (read) {
        id<MTLBlitCommandEncoder> blit = [film blitCommandEncoder];
        if (!blit) fatal("cannot encode readback");
        [blit copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake((NSUInteger)width, (NSUInteger)height, 1) toBuffer:readback destinationOffset:0
            destinationBytesPerRow:(NSUInteger)(width * 8) destinationBytesPerImage:(NSUInteger)(width * height * 8)];
        [blit endEncoding];
    }
    r.cpu = CACurrentMediaTime() - start;
    start += r.cpu;
    completed(scene);
    completed(film);
    r.wait = CACurrentMediaTime() - start;
    r.scene = (GpuSpan){ scene.GPUStartTime, scene.GPUEndTime };
    r.film = (GpuSpan){ film.GPUStartTime, film.GPUEndTime };
    return r;
}

// Linear Display P3 half floats to 8 bit with the Display P3 transfer curve (the same as sRGB).
static uint8_t *encoded(void)
{
    static uint8_t *pixels, curve[65536];
    if (!pixels) {
        pixels = malloc((size_t)(width * height * 4));
        if (!pixels) {
            fprintf(stderr, "no memory for %d x %d\n", width, height);
            exit(1);
        }
        for (int i = 0; i < 65536; i++) {
            __fp16 half;
            const uint16_t bits = (uint16_t)i;
            memcpy(&half, &bits, sizeof half);
            const float  x    = half > 0 ? fminf(half, 1.0f) : 0.0f;
            curve[i] = (uint8_t)lrintf(255.0f * (x <= 0.0031308f ? 12.92f * x : 1.055f * powf(x, 1.0f / 2.4f) - 0.055f));
        }
    }
    const uint16_t *in = readback.contents;
    for (size_t i = 0; i < (size_t)(width * height * 4); i++) pixels[i] = (i & 3) == 3 ? 255 : curve[in[i]];
    return pixels;
}

static void write_png(NSString *path)
{
    const CGColorSpaceRef   space    = CGColorSpaceCreateWithName(kCGColorSpaceDisplayP3);
    const CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, encoded(), (size_t)(width * height * 4), NULL);
    if (!space || !provider) fatal("cannot create PNG source");
    const CGImageRef image = CGImageCreate((size_t)width, (size_t)height, 8, 32, (size_t)(width * 4), space,
                                           (CGBitmapInfo)kCGImageAlphaNoneSkipLast, provider, NULL, false,
                                           kCGRenderingIntentDefault);
    if (!image) fatal("cannot construct image");
    const CGImageDestinationRef file = CGImageDestinationCreateWithURL(
        (__bridge CFURLRef)[NSURL fileURLWithPath:path], (__bridge CFStringRef)UTTypePNG.identifier, 1, NULL);
    if (!file) fatal(path.UTF8String);
    CGImageDestinationAddImage(file, image, NULL);
    if (!CGImageDestinationFinalize(file)) fatal(path.UTF8String);
    CFRelease(file), CGImageRelease(image), CGDataProviderRelease(provider), CGColorSpaceRelease(space);
}

static void write_wav(const char *path)
{
    if (!audio_prepare(0, LENGTH_SEC, false)) fatal("cannot start synthesizer");
    const float   *track = audio_track();
    if (!track) fatal("incomplete audio render");
    const uint32_t bytes = TRACK_FRAMES * 2 * sizeof(float);
    const struct __attribute__((packed)) {
        uint32_t riff, size, wave, fmt, fmt_size; uint16_t format, channels;
        uint32_t rate, byte_rate; uint16_t align, bits; uint32_t data, data_size;
    } header = { 'FFIR', 36 + bytes, 'EVAW', ' tmf', 16, 3, 2, RATE, RATE * 8, 8, 32, 'atad', bytes };  // little endian
    float    peak = 0;
    uint32_t bad  = 0;                                                     // NaN or infinite
    for (uint32_t i = 0; i < TRACK_FRAMES * 2; i++) {
        if (!isfinite(track[i])) bad++;
        else peak = fmaxf(peak, fabsf(track[i]));
    }
    if (bad || peak < MIN_PEAK) {
        fprintf(stderr, "broken track: %u samples not finite, peak %.3f\n", bad, peak);
        exit(1);
    }
    FILE *file = fopen(path, "wb");
    if (!file || fwrite(&header, sizeof header, 1, file) != 1 || fwrite(track, bytes, 1, file) != 1) {
        perror(path);
        exit(1);
    }
    if (fclose(file)) fatal(path);

    fprintf(stderr, "%s: %.3f s, peak %.8f, synthesized in %.2f s CPU\n", path, (double)TRACK_FRAMES / RATE, peak, audio_synth_seconds());
}

// MARK: timing

static int ascending(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

enum { SCENE, FILM, GPU, CPU, WAIT, INTERVAL, SYNC, METRICS };
static const char *names[] = { "scene", "film", "gpu", "cpu", "wait", "interval", "abs_sync" };

static double metric(const Record *r, int which)
{
    switch (which) {
        case SCENE: return gpu_duration(r->scene);
        case FILM: return gpu_duration(r->film);
        case GPU: return gpu_total(r->scene, r->film);
        case CPU: return r->cpu;
        case WAIT: return r->wait;
        default: return NAN;
    }
}

static void stats(FILE *out, int which, double *values, unsigned n)
{
    fprintf(out, " %s[%u]", names[which], n);
    if (!n) return;
    qsort(values, n, sizeof *values, ascending);
    fprintf(out, "=%.3f/%.3f/%.3f/%.3f", values[(n - 1) / 2] * 1000, values[(95 * n - 1) / 100] * 1000,
            values[(99 * n - 1) / 100] * 1000, values[n - 1] * 1000);
}

static void benchmark(double time)
{
    enum { WARM = 8, RUNS = 100 };
    double values[INTERVAL][RUNS];
    for (int i = -WARM; i < RUNS; i++) @autoreleasepool {
        const Record r = draw(time, false);
        if (i < 0) continue;
        for (int m = 0; m < INTERVAL; m++) {
            values[m][i] = metric(&r, m);
            if (!isfinite(values[m][i])) fatal("missing GPU timestamp");
        }
    }
    printf("%07.3f  ms median/p95/p99/max", time);
    for (int m = 0; m < INTERVAL; m++) stats(stdout, m, values[m], RUNS);
    putchar('\n');
}

bool debug_report(void)
{
    uint64_t evicted;
    const unsigned n = records_close(500, &evicted);
    static double values[METRICS][LOG_FRAMES];
    unsigned used[METRICS] = {0}, gaps = 0, drops = 0, pending = 0, missing = 0, unavailable = 0;
    FILE *file = log_path ? fopen(log_path, "w") : NULL;
    if (log_path && !file) { perror(log_path); return false; }
    if (file) fputs("time,interval_ms,start_to_panel_ms,sync_error_ms,cpu_ms,gpu_ms,scene_ms,film_ms,wait_ms,"
                    "period_ms,sequence,drawable,presented,complete\n", file);
    double previous = 0;
    for (unsigned i = 0; i < n; i++) {
        const Record *r = record_at(i);
        if (r->time < 0 || r->time >= fmin(debug_end, LENGTH_SEC)) continue;
        const double interval = previous > 0 && r->shown > previous ? r->shown - previous : NAN;
        const double sync = r->shown > 0 ? r->error : NAN;
        if (!record_complete(r)) pending++;
        if (!r->drawable) missing++;
        if (r->presented && r->shown <= 0) drops++;
        if (r->drawable && !isfinite(metric(r, GPU))) unavailable++;
        if (presentation_gap(interval, r->period)) gaps++;
        if (r->shown > 0) previous = r->shown;
        for (int m = 0; m < METRICS; m++) {
            double sample = m == INTERVAL ? interval : m == SYNC ? fabs(sync) : metric(r, m);
            if (isfinite(sample)) values[m][used[m]++] = sample;
        }
        if (file)
            fprintf(file, "%.7f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%llu,%d,%d,%d\n",
                    r->time, interval * 1000, r->shown ? (r->shown - r->called) * 1000 : NAN, sync * 1000,
                    r->cpu * 1000, metric(r, GPU) * 1000, metric(r, SCENE) * 1000, metric(r, FILM) * 1000,
                    r->wait * 1000, r->period * 1000, (unsigned long long)r->sequence, r->drawable, r->presented, record_complete(r));
    }
    fprintf(stderr, "gaps %u, dropped %u, no drawable %u, pending %u, missing GPU %u, evicted %llu\nms median/p95/p99/max",
            gaps, drops, missing, pending, unavailable, (unsigned long long)evicted);
    for (int m = 0; m < METRICS; m++) stats(stderr, m, values[m], used[m]);
    fprintf(stderr, "\naudio: %u frames late, device latency %.1f ms, synthesis %.3f s CPU\n", audio_underruns(),
            audio_latency() * 1000, audio_synth_seconds());
    if (file) {
        const bool error = ferror(file);
        if (fclose(file) || error) { perror(log_path); return false; }
    }
    return true;
}

// MARK: options. Validate all jobs before starting a worker or creating a file.

static void pictures(const char *folder, Range r)
{
    offline_init();
    if (folder && ![NSFileManager.defaultManager createDirectoryAtPath:@(folder) withIntermediateDirectories:YES
                                                          attributes:nil error:NULL]) fatal(folder);
    for (unsigned k = 0; k < r.count; k++) @autoreleasepool {
        const double t = fmin(r.start + k * r.step, r.end);
        if (folder) {
            draw(t, true);
            write_png([@(folder) stringByAppendingFormat:@"/%07.3f.png", t]);
            fprintf(stderr, "%07.3f\n", t);
        } else benchmark(t);
    }
}

static void raw(Range r)
{
    offline_init();
    signal(SIGPIPE, SIG_IGN);
    for (unsigned k = 0; k < r.count; k++) @autoreleasepool {
        draw(r.start + k * r.step, true);
        if (fwrite(encoded(), (size_t)width * height * 4, 1, stdout) != 1) fatal("RAW write failed");
    }
    if (fflush(stdout) || ferror(stdout)) fatal("RAW flush failed");
}

static bool options(int argc, const char **argv, bool execute)
{
    double from = 0;
    bool loop = false, offline = false;
    for (int i = 1; i < argc; i++) {
        const char *option = argv[i];
        if (!strcmp(option, "--mute")) audio_mute();
        else if (!strcmp(option, "--loop")) loop = true;
        else if (!strcmp(option, "--hidden")) debug_hidden = true;
        else if (i + 1 >= argc) fail("unknown option or missing argument", option);
        else if (!strcmp(option, "--from")) from = number(argv[++i]);
        else if (!strcmp(option, "--to")) debug_end = number(argv[++i]);
        else if (!strcmp(option, "--log")) log_path = argv[++i];
        else if (!strcmp(option, "--size") && i + 2 < argc) {
            int w = side(argv[++i]), h = side(argv[++i]);
            if (!execute) width = w, height = h;
        } else if (!strcmp(option, "--wav")) {
            const char *path = argv[++i];
            if (execute) write_wav(path);
            offline = true;
        } else if (!strcmp(option, "--frames") || !strcmp(option, "--bench")) {
            const char *folder = !strcmp(option, "--frames") ? argv[++i] : NULL;
            const int first = i + 1;
            while (i + 1 < argc && strncmp(argv[i + 1], "--", 2)) {
                Range r;
                if (!time_range(argv[++i], &r)) fail("invalid picture time", argv[i]);
                if (execute) pictures(folder, r);
            }
            if (i < first) fail("missing picture time", option);
            offline = true;
        } else if (!strcmp(option, "--raw") && i + 3 < argc) {
            Range r;
            if (!raw_range(number(argv[i + 1]), number(argv[i + 2]), number(argv[i + 3]), &r))
                fail("invalid raw interval", option);
            if (execute) raw(r);
            i += 3;
            offline = true;
        } else fail("unknown or incomplete option", option);
    }
    if (!playable(from, debug_end)) fail("invalid playback interval", "--from/--to");
    if (execute && !offline) {
        if (!audio_prepare(from, debug_end, loop)) fatal("audio preparation failed");
        if (loop) debug_end = INFINITY;
    }
    return offline;
}

bool debug_main(int argc, const char **argv)
{
    options(argc, argv, false);
    return options(argc, argv, true);
}
