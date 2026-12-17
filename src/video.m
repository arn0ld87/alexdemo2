#import "video.h"

// build/shader.metal is config.h followed by shader.metal, placed into the binary as plain text.
__asm__(".section __TEXT,__const\n"
        ".private_extern _shader_source\n"
        "_shader_source: .incbin \"build/shader.metal\"\n"
        ".byte 0\n"
        ".text\n");
extern const char shader_source[];

static id<MTLRenderPipelineState> screen;

NSString *video_init(id<MTLDevice> device)
{
    NSError            *error   = nil;
    MTLCompileOptions  *options = [MTLCompileOptions new];
    options.languageVersion     = MTLLanguageVersion3_1;
    id<MTLLibrary> library = [device newLibraryWithSource:@(shader_source) options:options error:&error];
    if (!library) return error.localizedDescription;

    MTLRenderPipelineDescriptor *descriptor   = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction                 = [library newFunctionWithName:@"screen_vertex"];
    descriptor.fragmentFunction               = [library newFunctionWithName:@"screen_fragment"];
    descriptor.colorAttachments[0].pixelFormat = VIDEO_PIXEL_FORMAT;
    screen = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    return screen ? nil : error.localizedDescription;
}

void video_draw(id<MTLCommandBuffer> commands, id<MTLTexture> target, double time, float fade, float headroom)
{
    const Frame frame = {
        .size     = { target.width, target.height },
        .time     = (float)time,
        .fade     = fade,
        .headroom = headroom,
    };
    MTLRenderPassDescriptor *pass    = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture     = target;
    pass.colorAttachments[0].loadAction  = MTLLoadActionDontCare;         // the triangle covers every pixel
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:screen];
    [encoder setFragmentBytes:&frame length:sizeof frame atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}
