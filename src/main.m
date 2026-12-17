// Window, Escape and lifetime. The main thread only handles the window and the exit. A second thread owns
// Metal and the display link, so nothing that happens to the window can delay a frame.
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

#define KEY_ESCAPE 53

static _Atomic double escape_time;             // host time of the key press, 0 while the piece runs
static _Atomic float  headroom = 1.0f;         // brightest displayable value relative to SDR white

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

@interface Renderer : NSThread <CAMetalDisplayLinkDelegate>
@property CAMetalLayer *layer;
@end

@implementation Renderer {
    id<MTLCommandQueue> queue;
}

- (void)main
{
    NSString *error = video_init(self.layer.device);
    if (error) {
        fprintf(stderr, "alexdemo-64k: %s\n", error.UTF8String);
        exit(1);
    }
    queue = [self.layer.device newCommandQueue];
    while (!audio_ready()) usleep(5000);
    audio_start();

    CAMetalDisplayLink *link = [[CAMetalDisplayLink alloc] initWithMetalLayer:self.layer];
    link.delegate = self;
    [link addToRunLoop:NSRunLoop.currentRunLoop forMode:NSDefaultRunLoopMode];
    [NSRunLoop.currentRunLoop run];
}

- (void)metalDisplayLink:(CAMetalDisplayLink *)link needsUpdate:(CAMetalDisplayLinkUpdate *)update
{
    // The picture shows what is heard in the moment the frame reaches the panel.
    const double shown   = update.targetPresentationTimestamp;
    const double escape  = atomic_load(&escape_time);
    const double fade    = escape > 0.0 ? 1.0 - (shown - escape) / FADE_SEC : 1.0;
    const double time    = audio_time_at(shown);

    id<MTLCommandBuffer> commands = [queue commandBuffer];
    video_draw(commands, update.drawable.texture, time, (float)fmin(fmax(fade, 0.0), 1.0), atomic_load(&headroom));
#ifdef DEBUG_BUILD
    debug_frame(commands, update, time);
#endif
    [commands presentDrawable:update.drawable];
    [commands commit];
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
    layer.opaque                         = YES;
    layer.contentsScale                  = screen.backingScaleFactor;
    layer.drawableSize                   = [screen convertRectToBacking:screen.frame].size;
    CGColorSpaceRelease(space);

    window.contentView.layer      = layer;                     // the view hosts the layer, AppKit never draws into it
    window.contentView.wantsLayer = YES;
    window.backgroundColor        = NSColor.blackColor;
    window.level                  = CGShieldingWindowLevel();  // above menu bar, Dock and notifications
    window.collectionBehavior     = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                                    NSWindowCollectionBehaviorFullScreenAuxiliary;
    [window makeKeyAndOrderFront:nil];
    return layer;
}

int main(int argc, const char **argv)
{
    @autoreleasepool {
#ifdef DEBUG_BUILD
        if (debug_main(argc, argv)) return 0;
#else
        (void)argc, (void)argv;
        audio_prepare(0.0);
#endif
        NSApplication *app    = NSApplication.sharedApplication;
        NSScreen      *screen = NSScreen.screens.firstObject;   // the display with the menu bar
        if (!screen) {
            fputs("alexdemo-64k: no display\n", stderr);
            return 1;
        }
        app.activationPolicy    = NSApplicationActivationPolicyRegular;
        app.presentationOptions = NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
        id activity = [NSProcessInfo.processInfo
            beginActivityWithOptions:NSActivityUserInitiated | NSActivityIdleDisplaySleepDisabled | NSActivityLatencyCritical
                              reason:@"AlexDemo"];

        Renderer *renderer = [Renderer new];
        renderer.layer     = open_window(screen);
        if (!renderer.layer.device) {
            fputs("alexdemo-64k: no Metal device\n", stderr);
            return 1;
        }
        [app activateIgnoringOtherApps:YES];
        CGDisplayHideCursor(kCGDirectMainDisplay);
        renderer.qualityOfService = NSQualityOfServiceUserInteractive;
        [renderer start];

        // Ends the run. It does not depend on frames being drawn, so a sleeping or locked display cannot hang the demo.
        [NSTimer scheduledTimerWithTimeInterval:0.02 repeats:YES block:^(NSTimer *timer) {
            const double now = host_time(), escape = atomic_load(&escape_time);
            atomic_store(&headroom, (float)screen.maximumExtendedDynamicRangeColorComponentValue);
            if (CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, KEY_ESCAPE)) leave();   // without focus
            if (escape > 0.0 ? now > escape + FADE_SEC + 0.1 : audio_time_at(now) >= LENGTH_SEC) {
                [timer invalidate];
                audio_stop();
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
