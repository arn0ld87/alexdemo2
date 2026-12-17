// Draws the picture for any moment of the piece. Drawing is a pure function of its arguments,
// so the live run and the offline stills use exactly the same code.
#import "config.h"
#import <Metal/Metal.h>

#define VIDEO_PIXEL_FORMAT MTLPixelFormatRGBA16Float    // linear Display P3, values above 1 use EDR headroom

// Compiles the embedded shader source. Returns nil on success, otherwise a readable reason.
NSString *video_init(id<MTLDevice> device);

// Drawing takes two steps. The scene is nearly all the work and needs no drawable, so it can start early.
// The film step develops the latest scene into the target.
bool video_scene(id<MTLCommandBuffer> commands, double width, double height, double time, float fade, float headroom);
bool video_film(id<MTLCommandBuffer> commands, id<MTLTexture> target);
