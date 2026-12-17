// Window, Escape and lifetime. The main thread only handles the window and the exit. A second thread owns
// Metal and the frame loop, so nothing that happens to the window can delay a frame.
#import "audio.h"
#import "config.h"
#import "score.h"
#import "video.h"
#ifdef DEBUG_BUILD
#import "debug.h"
#endif

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <stdatomic.h>
#include <unistd.h>
#include <dispatch/dispatch.h>

#define KEY_ESCAPE  53
#define WARM_FRAMES 30                         // drawn in black before the music starts

static _Atomic double escape_time;             // host time of the key press, 0 while the piece runs
static _Atomic float  headroom = 1.0f;         // brightest displayable value relative to SDR white
static _Atomic int    warm;                    // frames that reached the panel before the start
static _Atomic bool   over;                    // ends the frame loop

static void leave(void)
{
    double none = 0.0;
    if (atomic_compare_exchange_strong(&escape_time, &none, host_time())) audio_fade_out();
}

@interface Window : NSWindow
@end

@implementation Window
- (BOOL)canBecomeKeyWindow      { return YES; }
- (void)keyDown:(NSEvent *)event { if (event.keyCode == KEY_ESCAPE) leave(); }
@end

static _Atomic bool failed;
static dispatch_group_t submitted;

// Presented handlers may run out of order. Anchor predictions to the last actual
// presentation, so a period change does not multiply by the age of the run.
@interface Renderer : NSThread
@property CAMetalLayer *layer;
@property dispatch_semaphore_t finishedDrawing;
@property double refresh, slowest;
@property double lastShown;
@property uint64_t lastFrame;
@end

static void monitor(id<MTLCommandBuffer> commands, uint64_t ticket, bool film)
{
    dispatch_group_enter(submitted);
    [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
        if (done.status != MTLCommandBufferStatusCompleted) {
            fprintf(stderr, "Metal %s: %s\n", film ? "film" : "scene", done.error.localizedDescription.UTF8String ?: "failed");
            failed = true;
        }
#ifdef DEBUG_BUILD
        record_gpu(ticket, film, (GpuSpan){ done.GPUStartTime, done.GPUEndTime });
#else
        (void)ticket;
#endif
        dispatch_group_leave(submitted);
    }];
}

@implementation Renderer
- (void)main
{
    @autoreleasepool {
        if (![self render]) {
            fputs("alexdemo-64k: renderer failed\n", stderr);
            failed = true;
        }
        dispatch_semaphore_signal(self.finishedDrawing);
    }
}

- (BOOL)render
{
    CAMetalLayer *layer = self.layer;
    NSString *error = video_init(layer.device);
    if (error) {
        fprintf(stderr, "alexdemo-64k: %s\n", error.UTF8String);
        return NO;
    }
    const id<MTLCommandQueue> queue = [layer.device newCommandQueue];
    if (!queue) return NO;
    const CGSize size = layer.drawableSize;
    const double fastest = self.refresh;
    double lastDrawable = host_time();
    for (uint64_t frame = 1; !over && !failed; frame++) @autoreleasepool {
        const double start = host_time();
        double due, period;
        @synchronized(self) {
            period = self.refresh;
            due = self.lastShown + (double)(frame - self.lastFrame) * period;
        }
        const double shown  = due > start ? due : start + 3 * period;
        const double escape = atomic_load(&escape_time);
        const double fade   = escape > 0.0 ? 1.0 - (shown - escape) / FADE_SEC : 1.0;
        const double time   = audio_time_at(shown);

        id<MTLCommandBuffer> scene = [queue commandBuffer];
        if (!video_scene(scene, size.width, size.height, time, (float)fmin(fmax(fade, 0), 1), headroom)) return NO;
#ifdef DEBUG_BUILD
        const uint64_t ticket = record_begin(time, start, period);
#else
        const uint64_t ticket = 0;
#endif
        monitor(scene, ticket, false);
        [scene commit];

#ifdef DEBUG_BUILD
        const double before = host_time();
#endif
        id<CAMetalDrawable> drawable = [layer nextDrawable];
#ifdef DEBUG_BUILD
        if (getenv("ALEX_NO_DRAWABLE")) drawable = nil;
#endif
        const double after = host_time();
        if (!drawable) {
#ifdef DEBUG_BUILD
            record_encoded(ticket, before - start, after - before, false);
#endif
            if (after - lastDrawable > 3) {
                fputs("no drawable for three seconds\n", stderr);
                return NO;
            }
            continue;
        }
        lastDrawable = after;
        id<MTLCommandBuffer> film = [queue commandBuffer];
        if (!video_film(film, drawable.texture)) return NO;
        monitor(film, ticket, true);
        [drawable addPresentedHandler:^(id<MTLDrawable> done) {
            const double actual = done.presentedTime;
#ifdef DEBUG_BUILD
            record_panel(ticket, actual, actual > 0 ? audio_time_at(actual) - time : NAN);
#endif
            if (actual <= 0) return;
            @synchronized(self) {
                if (frame <= self.lastFrame) return;
                const double dt = actual - self.lastShown;
                if (frame == self.lastFrame + 1 && dt >= fastest * .95 && dt <= self.slowest * 1.05 &&
                    self.slowest > fastest * 1.05) self.refresh = fmin(self.slowest, fmax(fastest, dt));
                self.lastShown = actual;
                self.lastFrame = frame;
            }
            atomic_fetch_add(&warm, 1);
        }];
        [film presentDrawable:drawable];
#ifdef DEBUG_BUILD
        record_encoded(ticket, (before - start) + (host_time() - after), after - before, true);
#endif
        [film commit];
#ifdef DEBUG_BUILD
        const double rest = start + 0.5 * period - host_time();
        if (debug_hidden && rest > 0) usleep((useconds_t)(rest * 1e6));  // pacing only
#endif
    }
    return YES;
}
@end

static CAMetalLayer *open_window(NSScreen *screen)
{
    NSWindow *window = [[Window alloc] initWithContentRect:screen.frame
                                                 styleMask:NSWindowStyleMaskBorderless
                                                   backing:NSBackingStoreBuffered
                                                     defer:NO];
    CAMetalLayer *layer = [CAMetalLayer layer];
    const CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearDisplayP3);
    if (!space || !window || !layer) return nil;
    layer.device                         = MTLCreateSystemDefaultDevice();
    layer.pixelFormat                    = VIDEO_PIXEL_FORMAT;
    layer.colorspace                     = space;
    layer.wantsExtendedDynamicRangeContent = YES;
    layer.opaque                         = NO;                 // macOS may hand opaque layers straight to the display.
                                                               // Every change between the two paths costs a picture.
    layer.allowsNextDrawableTimeout      = YES;
    layer.maximumDrawableCount           = 3;
    layer.contentsScale                  = screen.backingScaleFactor;
    layer.drawableSize                   = [screen convertRectToBacking:screen.frame].size;
    CGColorSpaceRelease(space);

    window.contentView.layer      = layer;                     // the view hosts the layer, AppKit never draws into it
    window.contentView.wantsLayer = YES;
    window.backgroundColor        = NSColor.blackColor;
    window.level                  = CGShieldingWindowLevel();  // above menu bar, Dock and notifications
    window.collectionBehavior     = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                                    NSWindowCollectionBehaviorFullScreenAuxiliary;
#ifdef DEBUG_BUILD
    if (debug_hidden) {
        layer.wantsExtendedDynamicRangeContent = NO;            // would change the brightness of the whole display
        window.alphaValue         = 0.01;
        window.ignoresMouseEvents = YES;
        window.level              = NSFloatingWindowLevel;
        [window orderFrontRegardless];
        return layer;
    }
#endif
    [window makeKeyAndOrderFront:nil];
    return layer;
}

int main(int argc, const char **argv)
{
    @autoreleasepool {
        score_init();
#ifdef DEBUG_BUILD
        if (debug_main(argc, argv)) return 0;
        const bool hidden = debug_hidden;
        const double end = debug_end;
#else
        const bool hidden = false;
        (void)argc, (void)argv;
        const double end = LENGTH_SEC;
        if (!audio_prepare(0, end, false)) return 1;
#endif
        NSApplication *app    = NSApplication.sharedApplication;
        NSScreen      *screen = NSScreen.screens.firstObject;   // the display with the menu bar
        if (!screen) {
            fputs("alexdemo-64k: no display\n", stderr);
            audio_stop();
            return 1;
        }
        app.activationPolicy = hidden ? NSApplicationActivationPolicyAccessory : NSApplicationActivationPolicyRegular;
        if (!hidden) app.presentationOptions = NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
        id activity = [NSProcessInfo.processInfo
            beginActivityWithOptions:NSActivityUserInitiated | NSActivityIdleDisplaySleepDisabled | NSActivityLatencyCritical
                              reason:@"AlexDemo"];

        Renderer *renderer = [Renderer new];
        renderer.layer     = open_window(screen);
        if (!renderer.layer.device) {
            fputs("alexdemo-64k: no Metal device\n", stderr);
            audio_stop();
            return 1;
        }
        if (!hidden) {
            [app activateIgnoringOtherApps:YES];
            CGDisplayHideCursor(kCGDirectMainDisplay);
        }
        renderer.finishedDrawing = dispatch_semaphore_create(0);
        submitted = dispatch_group_create();
        renderer.refresh = screen.minimumRefreshInterval > 0 ? screen.minimumRefreshInterval :
                           1.0 / (double)MAX(screen.maximumFramesPerSecond, 1);
        renderer.slowest = MAX(renderer.refresh, screen.maximumRefreshInterval);
        CGDisplayModeRef mode = CGDisplayCopyDisplayMode(CGMainDisplayID());
        if (mode) {
            const double hz = CGDisplayModeGetRefreshRate(mode);
            if (hz > 0 && renderer.slowest <= renderer.refresh * 1.05) renderer.slowest = renderer.refresh = 1 / hz;
            CGDisplayModeRelease(mode);
        }
#ifdef DEBUG_BUILD
        fprintf(stderr, "drawable %.0fx%.0f, period %.3f..%.3f ms\n", renderer.layer.drawableSize.width,
                renderer.layer.drawableSize.height, renderer.refresh * 1000, renderer.slowest * 1000);
#endif
        renderer.qualityOfService = NSQualityOfServiceUserInteractive;
        [renderer start];

        // Starts the music once the picture runs smoothly, and ends the run. Neither waits forever for frames,
        // so a sleeping or locked display cannot hang the demo.
        const double  launch  = host_time();
        __block double checkClock = INFINITY;
        __block bool playing = false, output = true;
        [NSTimer scheduledTimerWithTimeInterval:0.02 repeats:YES block:^(NSTimer *timer) {
            const double now = host_time(), escape = atomic_load(&escape_time);
            atomic_store(&headroom, (float)screen.maximumExtendedDynamicRangeColorComponentValue);
            if (!hidden && CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, KEY_ESCAPE)) leave();   // without focus
#ifdef DEBUG_BUILD
            if (getenv("ALEX_ESCAPE") && playing) leave();
#endif
            if (!playing && !failed && now > launch + 30) {
                fputs("audio preparation timeout\n", stderr);
                failed = true;
            }
            if (!playing && !escape && !failed && audio_ready() && (atomic_load(&warm) > WARM_FRAMES || now > launch + 5.0)) {
                playing = true;
                output = audio_start();
                if (output) checkClock = host_time() + 1;
            }
            if (now >= checkClock) {
                checkClock = INFINITY;
                output = audio_check_clock();
            }
            if (failed || (escape > 0.0 ? now > escape + FADE_SEC + 0.1 : audio_time_at(now) >= end)) {
                [timer invalidate];
                over = true;
                const bool audioOK = audio_stop();
                const bool stopped = !dispatch_semaphore_wait(renderer.finishedDrawing, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
                const bool drained = stopped && !dispatch_group_wait(submitted, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
                if (!hidden) CGDisplayShowCursor(kCGDirectMainDisplay);
                [NSProcessInfo.processInfo endActivity:activity];
                if (!drained) {
                    fputs("Metal shutdown timeout\n", stderr);
                    _Exit(1);              // no teardown under a live worker
                }
#ifdef DEBUG_BUILD
                if (!debug_report()) failed = true;
#endif
                if (!audioOK || !output || failed) exit(1);
                [app terminate:nil];
            }
        }];
        [app run];
    }
    return 0;
}
