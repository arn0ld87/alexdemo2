#import "video.h"
#import "score.h"
#import "stage.h"

// build/shader.metal is config.h followed by shader.metal, placed into the binary as plain text.
__asm__(".section __TEXT,__const\n"
        ".private_extern _shader_source\n"
        "_shader_source: .incbin \"build/shader.metal\"\n"
        ".byte 0\n"
        ".text\n");
extern const char shader_source[];

#define HDR     MTLPixelFormatRGBA16Float
#define DEPTH   MTLPixelFormatDepth32Float
#define SAMPLES 4
#define SCALE   0.7485                          // 3420 x 2224 output: the scene is drawn with the 2560 x 1664 pixels of the panel
#define LEVELS  6                               // halves of the halo

static id<MTLRenderPipelineState> sharp, blurred, lint, down, up, film;
static id<MTLDepthStencilState>   writes, reads;
static id<MTLBuffer>              weave;
static id<MTLTexture>             color, depth, picture, front, halo[LEVELS];

typedef enum { REPLACE, OVER, ADD } Blend;

static id<MTLRenderPipelineState> pipeline(id<MTLLibrary> library, NSString *vertex, NSString *fragment, MTLPixelFormat format,
                                           bool scene, Blend blend, NSError **error)
{
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction   = [library newFunctionWithName:vertex];
    d.fragmentFunction = [library newFunctionWithName:fragment];
    MTLRenderPipelineColorAttachmentDescriptor *c = d.colorAttachments[0];
    c.pixelFormat = format;
    if (scene) {
        d.rasterSampleCount          = SAMPLES;
        d.depthAttachmentPixelFormat = DEPTH;
    }
    if (blend != REPLACE) {
        c.blendingEnabled             = YES;
        c.sourceRGBBlendFactor        = c.sourceAlphaBlendFactor = MTLBlendFactorOne;
        c.destinationRGBBlendFactor   = c.destinationAlphaBlendFactor = blend == ADD ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
    }
    return [library.device newRenderPipelineStateWithDescriptor:d error:error];
}

NSString *video_init(id<MTLDevice> device)
{
    if (!score_length) score_init();
    stage_init();
    weave = [device newBufferWithBytes:draft length:sizeof draft options:MTLResourceStorageModeShared];

    NSError           *error   = nil;
    MTLCompileOptions *options = [MTLCompileOptions new];
    options.languageVersion    = MTLLanguageVersion3_1;
    options.mathMode           = MTLMathModeRelaxed;                  // the default may drop NaN, which thread_vertex uses to discard
    id<MTLLibrary> library = [device newLibraryWithSource:@(shader_source) options:options error:&error];
    if (!library) return error.localizedDescription;
    if (!(sharp   = pipeline(library, @"thread_vertex", @"sharp_fragment", HDR, true, REPLACE, &error)) ||
        !(blurred = pipeline(library, @"thread_vertex", @"blurred_fragment", HDR, true, OVER, &error)) ||
        !(lint    = pipeline(library, @"lint_vertex", @"lint_fragment", HDR, true, ADD, &error)) ||
        !(down    = pipeline(library, @"screen_vertex", @"down_fragment", HDR, false, REPLACE, &error)) ||
        !(up      = pipeline(library, @"screen_vertex", @"up_fragment", HDR, false, ADD, &error)) ||
        !(film    = pipeline(library, @"screen_vertex", @"film_fragment", VIDEO_PIXEL_FORMAT, false, REPLACE, &error)))
        return error.localizedDescription;

    MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new];
    d.depthCompareFunction = MTLCompareFunctionGreater;                                  // reversed depth
    reads                  = [device newDepthStencilStateWithDescriptor:d];
    d.depthWriteEnabled    = YES;
    writes                 = [device newDepthStencilStateWithDescriptor:d];
    return nil;
}

static id<MTLTexture> texture(id<MTLDevice> device, MTLPixelFormat format, NSUInteger width, NSUInteger height, bool tile_only)
{
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
    d.usage       = MTLTextureUsageRenderTarget | (tile_only ? 0 : MTLTextureUsageShaderRead);
    d.storageMode = tile_only ? MTLStorageModeMemoryless : MTLStorageModePrivate;
    if (tile_only) d.textureType = MTLTextureType2DMultisample, d.sampleCount = SAMPLES;
    return [device newTextureWithDescriptor:d];
}

static void fit(id<MTLDevice> device, NSUInteger width, NSUInteger height)
{
    if (picture.width == width && picture.height == height) return;
    color   = texture(device, HDR, width, height, true);
    depth   = texture(device, DEPTH, width, height, true);
    picture = texture(device, HDR, width, height, false);
    front   = texture(device, HDR, width, height, false);
    for (int i = 0; i < LEVELS; i++) halo[i] = texture(device, HDR, MAX(width >> (i + 1), 1u), MAX(height >> (i + 1), 1u), false);
}

static void fullscreen(id<MTLCommandBuffer> commands, id<MTLRenderPipelineState> state, id<MTLTexture> target, MTLLoadAction load,
                       const Frame *frame, const id<MTLTexture> *sources, int count)
{
    MTLRenderPassDescriptor *pass        = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture     = target;
    pass.colorAttachments[0].loadAction  = load;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder  = [commands renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:state];
    [encoder setFragmentBytes:frame length:sizeof *frame atIndex:0];
    for (int i = 0; i < count; i++) [encoder setFragmentTexture:sources[i] atIndex:(NSUInteger)i];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

static void threads(id<MTLRenderCommandEncoder> encoder, unsigned kind, int count, int segments, bool soft)
{
    if (count <= 0) return;
    const Pass pass = { kind, (unsigned)segments, soft };
    [encoder setVertexBytes:&pass length:sizeof pass atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:(NSUInteger)(2 * segments + 2) instanceCount:(NSUInteger)count];
}

static void scene(id<MTLCommandBuffer> commands, id<MTLTexture> result, const Frame *frame, Cast cast, bool loom, bool solo)
{
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture        = color;
    pass.colorAttachments[0].resolveTexture = result;
    pass.colorAttachments[0].loadAction     = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor     = MTLClearColorMake(0, 0, 0, 0);
    pass.colorAttachments[0].storeAction    = MTLStoreActionMultisampleResolve;
    pass.depthAttachment.texture            = depth;
    pass.depthAttachment.loadAction         = MTLLoadActionClear;
    pass.depthAttachment.clearDepth         = 0;
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    [encoder setVertexBytes:frame length:sizeof *frame atIndex:0];
    [encoder setVertexBuffer:weave offset:0 atIndex:2];
    [encoder setFragmentBytes:frame length:sizeof *frame atIndex:0];
    for (int soft = 0; soft < 2; soft++) {                                               // sharp threads first, then the blurred ones
        [encoder setRenderPipelineState:soft ? blurred : sharp];
        [encoder setDepthStencilState:soft ? reads : writes];
        if (loom && (!soft || frame->lens.y > 0.01f)) {
            threads(encoder, WEFT, cast.wefts, cast.weft_segments, soft);
            threads(encoder, WARP, cast.warps, cast.warp_segments, soft);
        }
        if (solo) threads(encoder, SOLO, cast.solos, 420, soft);
    }
    if (loom && cast.lint) {
        [encoder setRenderPipelineState:lint];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)cast.lint];
    }
    [encoder endEncoding];
}

static Frame frame;                             // of the latest scene

void video_scene(id<MTLCommandBuffer> commands, double width, double height, double time, float fade, float headroom)
{
    fit(commands.device, (NSUInteger)lround(width * SCALE), (NSUInteger)lround(height * SCALE));
    const Cast cast = stage(time < 0 ? 0 : time, (float)picture.width, (float)picture.height, &frame);
    frame.size.w  = fade;
    frame.clock.w = headroom;

    // At the end the cloth melts into a glow behind the last thread, which stays sharp in a picture of its own.
    const bool apart = time > 57.4;
    scene(commands, picture, &frame, cast, true, !apart);
    if (apart) scene(commands, front, &frame, cast, false, true);

    fullscreen(commands, down, halo[0], MTLLoadActionDontCare, &frame, &picture, 1);
    for (int i = 1; i < LEVELS; i++) fullscreen(commands, down, halo[i], MTLLoadActionDontCare, &frame, &halo[i - 1], 1);
    for (int i = LEVELS - 2; i >= 0; i--) fullscreen(commands, up, halo[i], MTLLoadActionLoad, &frame, &halo[i + 1], 1);
}

void video_film(id<MTLCommandBuffer> commands, id<MTLTexture> target)
{
    const id<MTLTexture> sources[] = { picture, halo[0], halo[1], halo[4], front };
    fullscreen(commands, film, target, MTLLoadActionDontCare, &frame, sources, 5);
}
