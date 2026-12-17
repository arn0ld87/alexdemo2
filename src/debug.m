#import "debug.h"
#import "audio.h"
#import "config.h"
#import "video.h"

#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <stdatomic.h>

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
#define MAX_TIMES 100000                               // pictures in one range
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
    device = MTLCreateSystemDefaultDevice();
    queue  = [device newCommandQueue];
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

// Draws one picture and returns its GPU time in seconds.
static double draw(double time, bool read)
{
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    video_scene(commands, width, height, time, 1.0f, 1.0f);
    video_film(commands, target);
    if (read) {
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        [blit copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake((NSUInteger)width, (NSUInteger)height, 1) toBuffer:readback destinationOffset:0
            destinationBytesPerRow:(NSUInteger)(width * 8) destinationBytesPerImage:(NSUInteger)(width * height * 8)];
        [blit endEncoding];
    }
    [commands commit];
    [commands waitUntilCompleted];
    if (commands.error) fprintf(stderr, "GPU: %s\n", commands.error.localizedDescription.UTF8String);
    return commands.GPUEndTime - commands.GPUStartTime;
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
            const __fp16 half = *(const __fp16 *)&(const uint16_t){ (uint16_t)i };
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
    const CGImageRef image = CGImageCreate((size_t)width, (size_t)height, 8, 32, (size_t)(width * 4), space,
                                           (CGBitmapInfo)kCGImageAlphaNoneSkipLast, provider, NULL, false,
                                           kCGRenderingIntentDefault);
    const CGImageDestinationRef file = CGImageDestinationCreateWithURL(
        (__bridge CFURLRef)[NSURL fileURLWithPath:path], (__bridge CFStringRef)UTTypePNG.identifier, 1, NULL);
    CGImageDestinationAddImage(file, image, NULL);
    if (!CGImageDestinationFinalize(file)) fprintf(stderr, "cannot write %s\n", path.UTF8String);
    CFRelease(file), CGImageRelease(image), CGDataProviderRelease(provider), CGColorSpaceRelease(space);
}

// Calls `body` for every time given as T or A:B:STEP, up to the next option.
static void each_time(int argc, const char **argv, int first, void (^body)(double))
{
    for (int i = first; i < argc && argv[i][0] != '-'; i++) {
        double a, b, step;
        int    used = 0;
        if (sscanf(argv[i], "%lf:%lf:%lf%n", &a, &b, &step, &used) == 3) {
            if (argv[i][used] || !isfinite(a) || !isfinite(b) || !(step > 0) || b < a || (b - a) / step > MAX_TIMES)
                fail("not a usable range", argv[i]);
            for (int k = 0; a + k * step <= b + 1e-9; k++) @autoreleasepool { body(a + k * step); }
        } else
            @autoreleasepool { body(number(argv[i])); }
    }
}

static void write_wav(const char *path)
{
    const float   *track = audio_track();
    const uint32_t bytes = TRACK_FRAMES * 2 * sizeof(float);
    const struct __attribute__((packed)) {
        uint32_t riff, size, wave, fmt, fmt_size; uint16_t format, channels;
        uint32_t rate, byte_rate; uint16_t align, bits; uint32_t data, data_size;
    } header = { 'FFIR', 36 + bytes, 'EVAW', ' tmf', 16, 3, 2, RATE, RATE * 8, 8, 32, 'atad', bytes };  // little endian
    FILE *file = fopen(path, "wb");
    if (!file || fwrite(&header, sizeof header, 1, file) != 1 || fwrite(track, bytes, 1, file) != 1) {
        perror(path);
        exit(1);
    }
    fclose(file);

    float    peak = 0;
    uint32_t bad  = 0;                                                     // NaN or infinite
    for (uint32_t i = 0; i < TRACK_FRAMES * 2; i++) {
        if (!isfinite(track[i])) bad++;
        else peak = fmaxf(peak, fabsf(track[i]));
    }
    printf("%s: %.3f s, peak %.3f, synthesized in %.2f s CPU\n", path, (double)TRACK_FRAMES / RATE, peak, audio_synth_seconds());
    if (bad || peak < MIN_PEAK) {
        fprintf(stderr, "broken track: %u samples not finite, peak %.3f\n", bad, peak);
        exit(1);
    }
}

// MARK: live run

#define LOG_FRAMES 65536

typedef struct {
    double time;                   // second of the piece
    double called;                 // host time at which the work on the frame began
    double shown;                  // host time of the presentation
    double error;                  // seconds between the moment that was drawn and the moment that was heard
    double cpu, gpu;               // seconds
} Record;

static Record               records[LOG_FRAMES];
static _Atomic unsigned int count;
static const char          *log_path;

unsigned int debug_scene(id<MTLCommandBuffer> scene, double time, double called)
{
    const unsigned int n      = atomic_fetch_add(&count, 1) % LOG_FRAMES;
    Record            *record = &records[n];
    record->time   = time;
    record->called = called;
    record->cpu    = host_time() - called;
    [scene addCompletedHandler:^(id<MTLCommandBuffer> done) { record->gpu = done.GPUEndTime - done.GPUStartTime; }];
    return n;
}

void debug_present(id<MTLDrawable> drawable, unsigned int number)
{
    Record *record = &records[number];
    [drawable addPresentedHandler:^(id<MTLDrawable> done) {
        record->shown = done.presentedTime;
        record->error = audio_time_at(done.presentedTime) - record->time;
    }];
}

static int ascending(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

void debug_report(void)
{
    usleep(100000);                                                        // lets the last handlers finish
    const unsigned int n = atomic_load(&count) < LOG_FRAMES ? atomic_load(&count) : LOG_FRAMES;
    static double      gpu[LOG_FRAMES], off[LOG_FRAMES];
    unsigned int       used = 0, late = 0, dropped = 0;
    double             worst = 0, worst_time = 0;
    for (unsigned int i = 0; i < n; i++) {
        if (records[i].time < 0) continue;
        if (records[i].shown == 0) { dropped++; continue; }
        if (i && records[i - 1].shown > 0 && records[i].shown - records[i - 1].shown > 0.025) {
            late++;
            fprintf(stderr, "  gap of %.1f ms before %.3f s\n", (records[i].shown - records[i - 1].shown) * 1e3, records[i].time);
        }
        off[used]   = fabs(records[i].error);
        gpu[used++] = records[i].gpu;
        if (records[i].gpu > worst) worst = records[i].gpu, worst_time = records[i].time;
    }
    qsort(gpu, used, sizeof *gpu, ascending);
    qsort(off, used, sizeof *off, ascending);
    if (used) {
        fprintf(stderr, "%u frames, %u gaps, %u dropped, GPU median %.2f ms, 99%% %.2f ms, worst %.2f ms at %.2f s\n", used, late,
                dropped, gpu[used / 2] * 1e3, gpu[used * 99 / 100] * 1e3, worst * 1e3, worst_time);
        fprintf(stderr, "picture against sound: median %.2f ms, 99%% %.2f ms\n", off[used / 2] * 1e3, off[used * 99 / 100] * 1e3);
    }
    fprintf(stderr, "audio: %u frames late, device latency %.1f ms, synthesizer %.2f s CPU\n", audio_underruns(),
            audio_latency() * 1e3, audio_synth_seconds());
    if (!log_path) return;
    FILE *file = fopen(log_path, "w");
    if (!file) { perror(log_path); return; }
    fputs("time,interval_ms,start_to_panel_ms,sync_error_ms,cpu_ms,gpu_ms\n", file);
    for (unsigned int i = 1; i < n; i++) {
        const Record *r = &records[i];
        fprintf(file, "%.4f,%.3f,%.3f,%.3f,%.3f,%.3f\n", r->time, (r->shown - r[-1].shown) * 1e3,
                (r->shown - r->called) * 1e3, r->error * 1e3, r->cpu * 1e3, r->gpu * 1e3);
    }
    fclose(file);
}

// MARK: options

bool debug_main(int argc, const char **argv)
{
    double from = 0, to = LENGTH_SEC;
    bool   loop = false, done = false;
    for (int i = 1; i < argc; i++)                                         // options that others depend on come first
        if (!strcmp(argv[i], "--size")) {
            if (i + 2 >= argc) fail("missing value", argv[i]);
            width = side(argv[i + 1]), height = side(argv[i + 2]);
        }

    for (int i = 1; i < argc; i++) {
        const char *option = argv[i], *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(option, "--mute"))               audio_mute();
        else if (!strcmp(option, "--loop"))          loop = true;
        else if (!strcmp(option, "--hidden"))        debug_hidden = true;
        else if (!strcmp(option, "--from") && value) from = number(argv[++i]);
        else if (!strcmp(option, "--to") && value)   to = number(argv[++i]);
        else if (!strcmp(option, "--log") && value)  log_path = argv[++i];
        else if (!strcmp(option, "--size"))          i += 2;
        else if (!strcmp(option, "--wav") && value) {
            audio_prepare(0);
            write_wav(argv[++i]);
            done = true;
        } else if (!strcmp(option, "--frames") && value) {
            NSString *folder = @(argv[++i]);
            [NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
            offline_init();
            each_time(argc, argv, i + 1, ^(double time) {
                const double gpu = draw(time, true);
                write_png([folder stringByAppendingFormat:@"/%07.3f.png", time]);
                printf("%07.3f  %.2f ms\n", time, gpu * 1e3);
            });
            done = true;
        } else if (!strcmp(option, "--bench") && value) {
            offline_init();
            each_time(argc, argv, i + 1, ^(double time) {
                double best = 1;
                for (int k = 0; k < 12; k++) best = fmin(best, draw(time + k / 60.0, false));
                printf("%07.3f  %.2f ms\n", time, best * 1e3);
            });
            done = true;
        } else if (!strcmp(option, "--raw") && i + 3 < argc) {
            const double fps = number(argv[i + 1]), a = number(argv[i + 2]), b = number(argv[i + 3]);
            if (!(fps > 0) || (b - a) * fps > MAX_TIMES) fail("not a usable frame rate", argv[i + 1]);
            i += 3;
            offline_init();
            for (int k = 0; a + k / fps < b - 1e-9; k++) @autoreleasepool {
                draw(a + k / fps, true);
                fwrite(encoded(), (size_t)(width * height * 4), 1, stdout);
            }
            done = true;
        } else if (done && option[0] != '-') {
            continue;                                                      // times, already consumed above
        } else {
            fputs(usage, stderr);
            exit(2);
        }
    }
    if (done) return true;
    if (loop || to < LENGTH_SEC) audio_loop(loop ? from : LENGTH_SEC + 1, to);   // without --loop: jump behind the end
    audio_prepare(from);
    return false;
}
