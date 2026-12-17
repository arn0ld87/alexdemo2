// Check recovery on the same renderer. No display or audio device needed.
#import "../src/video.m"
#include <assert.h>

int main(void)
{
    @autoreleasepool {
        score_init();
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            fputs("Metal GPU required, rendering not run\n", stderr);
            return 77;
        }
        assert(!video_init(device));
        id<MTLBuffer> draftBuffer = states.weave;
        setenv("ALEX_VIDEO_FAULT", "depth", 1);
        assert(video_init(device) && states.weave == draftBuffer);
        unsetenv("ALEX_VIDEO_FAULT");
        assert(fit(device, 64, 64));
        id<MTLTexture> original = targets.picture;
        for (NSString *fault in @[@"front", @"halo"]) {
            setenv("ALEX_VIDEO_FAULT", fault.UTF8String, 1);
            assert(!fit(device, 128, 128));
            assert(!fit(device, 128, 128));
            assert(targets.picture == original && targets.front && targets.halo[LEVELS-1]);
        }
        unsetenv("ALEX_VIDEO_FAULT");
        assert(fit(device, 128, 128) && targets.picture != original && targets.front.width == 128);
        puts("Metal: retry after partial resize, complete targets");
    }
}
