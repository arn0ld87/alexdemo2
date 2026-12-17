// Draws the picture for any moment of the piece. Drawing is a pure function of its arguments,
// so the live run and the offline stills use exactly the same code.
#import "config.h"
#import <Metal/Metal.h>

#define VIDEO_PIXEL_FORMAT MTLPixelFormatRGBA16Float    // linear Display P3, values above 1 use EDR headroom

// Compiles the embedded shader source. Returns nil on success, otherwise a readable reason.
NSString *video_init(id<MTLDevice> device);

void video_draw(id<MTLCommandBuffer> commands, id<MTLTexture> target, double time, float fade, float headroom);
