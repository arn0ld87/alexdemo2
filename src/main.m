// Window, Escape and lifetime. The main thread only handles the window and the exit. A second thread owns
// Metal and the frame loop, so nothing that happens to the window can delay a frame.
#import "audio.h"
#import "config.h"
#import "video.h"
#ifdef DEBUG_BUILD
#import "debug.h"
#endif

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <stdatomic.h>
#include <unistd.h>

#define KEY_ESCAPE  53
#define WARM_FRAMES 30                         // drawn in black before the music starts

static _Atomic double escape_time;             // host time of the key press, 0 while the piece runs
static _Atomic float  headroom = 1.0f;         // brightest displayable value relative to SDR white
static _Atomic double origin = -INFINITY;      // when frame 0 was on the panel, counted back from the latest frame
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

@interface Renderer : NSThread
@property CAMetalLayer *layer;
@property double        refresh;               // seconds between two pictures of the display
@end

@implementation Renderer
- (void)main
{
    CAMetalLayer *layer = self.layer;
    NSString     *error = video_init(layer.device);
    if (error) {
        fprintf(stderr, "alexdemo-64k: %s\n", error.UTF8String);
        exit(1);
    }
    const id<MTLCommandQueue> queue   = [layer.device newCommandQueue];
    const CGSize              size    = layer.drawableSize;
    const double              refresh = self.refresh;

    // The queue in front of the display stays full: one picture is on the panel, two wait behind it. The scene of the
    // next one starts before there is a drawable for it, three refreshes before it is seen. That is the time a slow
    // frame has to catch up.
    for (uint64_t frame = 0; !atomic_load(&over); frame++) @autoreleasepool {
        const double start = host_time(), due = atomic_load(&origin) + (double)frame * refresh;

        // The picture shows what is heard in the moment it reaches the panel.
        const double shown  = due > start ? due : start + 3 * refresh;
        const double escape = atomic_load(&escape_time);
        const double fade   = escape > 0.0 ? 1.0 - (shown - escape) / FADE_SEC : 1.0;
        const double time   = audio_time_at(shown);

        id<MTLCommandBuffer> scene = [queue commandBuffer];
        video_scene(scene, size.width, size.height, time, (float)fmin(fmax(fade, 0.0), 1.0), atomic_load(&headroom));
#ifdef DEBUG_BUILD
        const unsigned int number = debug_scene(scene, time, start);
#endif
        [scene commit];

        id<CAMetalDrawable> drawable = [layer nextDrawable];                              // waits for the display
        if (!drawable) continue;
        id<MTLCommandBuffer> film = [queue commandBuffer];
        video_film(film, drawable.texture);
#ifdef DEBUG_BUILD
        debug_present(drawable, number);
#endif
        [drawable addPresentedHandler:^(id<MTLDrawable> done) {
            if (done.presentedTime <= 0.0) return;                                        // the frame was dropped
            atomic_store(&origin, done.presentedTime - (double)frame * refresh);
            atomic_fetch_add(&warm, 1);
        }];
        [film presentDrawable:drawable];
        [film commit];

        const double rest = start + 0.5 * refresh - host_time();                          // a hidden window does not wait
        if (rest > 0.0) usleep((useconds_t)(rest * 1e6));
    }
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
    layer.device                         = MTLCreateSystemDefaultDevice();
    layer.pixelFormat                    = VIDEO_PIXEL_FORMAT;
    layer.colorspace                     = space;
    layer.wantsExtendedDynamicRangeContent = YES;
    layer.opaque                         = NO;                 // macOS may hand opaque layers straight to the display.
                                                               // Every change between the two paths costs a picture.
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
#ifdef DEBUG_BUILD
        if (debug_main(argc, argv)) return 0;
        const bool hidden = debug_hidden;
#else
        const bool hidden = false;
        (void)argc, (void)argv;
        audio_prepare(0.0);
#endif
        NSApplication *app    = NSApplication.sharedApplication;
        NSScreen      *screen = NSScreen.screens.firstObject;   // the display with the menu bar
        if (!screen) {
            fputs("alexdemo-64k: no display\n", stderr);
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
            return 1;
        }
        if (!hidden) {
            [app activateIgnoringOtherApps:YES];
            CGDisplayHideCursor(kCGDirectMainDisplay);
        }
        renderer.refresh          = 1.0 / (double)screen.maximumFramesPerSecond;
        renderer.qualityOfService = NSQualityOfServiceUserInteractive;
        [renderer start];

        // Starts the music once the picture runs smoothly, and ends the run. Neither waits forever for frames,
        // so a sleeping or locked display cannot hang the demo.
        const double  launch  = host_time();
        __block bool  playing = false;
        [NSTimer scheduledTimerWithTimeInterval:0.02 repeats:YES block:^(NSTimer *timer) {
            const double now = host_time(), escape = atomic_load(&escape_time);
            atomic_store(&headroom, (float)screen.maximumExtendedDynamicRangeColorComponentValue);
            if (!hidden && CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, KEY_ESCAPE)) leave();   // without focus
            if (!playing && audio_ready() && (atomic_load(&warm) > WARM_FRAMES || now > launch + 5.0)) {
                playing = true;
                audio_start();
            }
            if (escape > 0.0 ? now > escape + FADE_SEC + 0.1 : audio_time_at(now) >= LENGTH_SEC) {
                [timer invalidate];
                audio_stop();
                atomic_store(&over, true);
                for (int i = 0; i < 100 && !renderer.finished; i++) usleep(2000);          // no drawing during the exit
#ifdef DEBUG_BUILD
                debug_report();
#endif
                [NSProcessInfo.processInfo endActivity:activity];
                [app terminate:nil];                                                                   // exit code 0
            }
        }];
        [app run];
    }
    return 0;
}
