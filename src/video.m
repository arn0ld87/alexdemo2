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

typedef struct {
    id<MTLRenderPipelineState> sharp, blurred, lint, down, up, film;
    id<MTLDepthStencilState> writes, reads;
    id<MTLBuffer> weave;
} Pipelines;
static Pipelines states;

// Single owner (renderer or offline caller). ARC releases partially allocated sets.
typedef struct {
    id<MTLTexture> color, depth, picture, front, halo[LEVELS];
} Targets;
static Targets targets;
static Frame current;                 // valid between a successful scene and its film
static bool sceneReady;

#ifdef DEBUG_BUILD
static bool fail_at(const char *step)
{
    const char *fault = getenv("ALEX_VIDEO_FAULT");
    return fault && !strcmp(step, fault);
}
#else
#define fail_at(step) false
#endif

typedef enum { REPLACE, OVER, ADD } Blend;

static id<MTLRenderPipelineState> pipeline(id<MTLLibrary> library, NSString *vertex, NSString *fragment, MTLPixelFormat format,
                                           bool scene, Blend blend, NSError **error)
{
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction   = [library newFunctionWithName:vertex];
    d.fragmentFunction = [library newFunctionWithName:fragment];
    if (!d.vertexFunction || !d.fragmentFunction) return nil;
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
    Pipelines next = {0};
    sceneReady = false;
    if (!device || ![device supportsTextureSampleCount:SAMPLES]) return @"no Metal device with 4x MSAA";
    stage_init();
    next.weave = [device newBufferWithBytes:draft length:sizeof draft options:MTLResourceStorageModeShared];

    if (!next.weave || fail_at("weave")) return @"cannot allocate weaving draft";
    NSError           *error   = nil;
    MTLCompileOptions *options = [MTLCompileOptions new];
    options.languageVersion    = MTLLanguageVersion3_1;
    options.mathMode           = MTLMathModeRelaxed;                  // the default may drop NaN, which thread_vertex uses to discard
    id<MTLLibrary> library = [device newLibraryWithSource:@(shader_source) options:options error:&error];
    if (!library) return error.localizedDescription ?: @"cannot compile Metal shader or pipeline";
    if (!(next.sharp   = pipeline(library, @"thread_vertex", @"sharp_fragment", HDR, true, REPLACE, &error)) ||
        !(next.blurred = pipeline(library, @"thread_vertex", @"blurred_fragment", HDR, true, OVER, &error)) ||
        !(next.lint    = pipeline(library, @"lint_vertex", @"lint_fragment", HDR, true, ADD, &error)) ||
        !(next.down    = pipeline(library, @"screen_vertex", @"down_fragment", HDR, false, REPLACE, &error)) ||
        !(next.up      = pipeline(library, @"screen_vertex", @"up_fragment", HDR, false, ADD, &error)) ||
        !(next.film    = pipeline(library, @"screen_vertex", @"film_fragment", VIDEO_PIXEL_FORMAT, false, REPLACE, &error)))
        return error.localizedDescription ?: @"cannot compile Metal shader or pipeline";

    MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new];
    d.depthCompareFunction = MTLCompareFunctionGreater;                                  // reversed depth
    next.reads                  = [device newDepthStencilStateWithDescriptor:d];
    d.depthWriteEnabled    = YES;
    next.writes                 = [device newDepthStencilStateWithDescriptor:d];
    if (!next.writes || !next.reads || fail_at("depth")) return @"cannot create depth states";
    states = next;
    targets = (Targets){0};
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

static bool fit(id<MTLDevice> device, NSUInteger width, NSUInteger height)
{
    if (!states.weave || states.weave.device != device || !width || !height) return false;
    if (targets.picture.width == width && targets.picture.height == height) return true;
    Targets next = {0};
    next.color   = texture(device, HDR, width, height, true);
    next.depth   = texture(device, DEPTH, width, height, true);
    next.picture = texture(device, HDR, width, height, false);
    next.front   = fail_at("front") ? nil : texture(device, HDR, width, height, false);
    if (!next.color || !next.depth || !next.picture || !next.front) return false;
    for (int i = 0; i < LEVELS; i++) {
        if (i == 3 && fail_at("halo")) return false;
        next.halo[i] = texture(device, HDR, MAX(width >> (i + 1), 1u), MAX(height >> (i + 1), 1u), false);
        if (!next.halo[i]) return false;
    }
    targets = next;
    return true;
}

static bool fullscreen(id<MTLCommandBuffer> commands, id<MTLRenderPipelineState> state, id<MTLTexture> target, MTLLoadAction load,
                       const Frame *frame, const id<MTLTexture> *sources, int count)
{
    MTLRenderPassDescriptor *pass        = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture     = target;
    pass.colorAttachments[0].loadAction  = load;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder  = [commands renderCommandEncoderWithDescriptor:pass];
    if (!encoder) return false;
    [encoder setRenderPipelineState:state];
    [encoder setFragmentBytes:frame length:sizeof *frame atIndex:0];
    for (int i = 0; i < count; i++) [encoder setFragmentTexture:sources[i] atIndex:(NSUInteger)i];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    return true;
}

static void threads(id<MTLRenderCommandEncoder> encoder, unsigned kind, int count, int segments, bool soft)
{
    if (count <= 0) return;
    const Pass pass = { kind, (unsigned)segments, soft };
    [encoder setVertexBytes:&pass length:sizeof pass atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:(NSUInteger)(2 * segments + 2) instanceCount:(NSUInteger)count];
}

static bool scene(id<MTLCommandBuffer> commands, id<MTLTexture> result, const Frame *frame, Cast cast, bool loom, bool solo)
{
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture        = targets.color;
    pass.colorAttachments[0].resolveTexture = result;
    pass.colorAttachments[0].loadAction     = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor     = MTLClearColorMake(0, 0, 0, 0);
    pass.colorAttachments[0].storeAction    = MTLStoreActionMultisampleResolve;
    pass.depthAttachment.texture            = targets.depth;
    pass.depthAttachment.loadAction         = MTLLoadActionClear;
    pass.depthAttachment.clearDepth         = 0;
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    if (!encoder) return false;
    [encoder setVertexBytes:frame length:sizeof *frame atIndex:0];
    [encoder setVertexBuffer:states.weave offset:0 atIndex:2];
    [encoder setFragmentBytes:frame length:sizeof *frame atIndex:0];
    for (int soft = 0; soft < 2; soft++) {                                               // sharp threads first, then the blurred ones
        [encoder setRenderPipelineState:soft ? states.blurred : states.sharp];
        [encoder setDepthStencilState:soft ? states.reads : states.writes];
        if (loom && (!soft || frame->lens.y > 0.01f)) {
            threads(encoder, WEFT, cast.wefts, cast.weft_segments, soft);
            threads(encoder, WARP, cast.warps, cast.warp_segments, soft);
        }
        if (solo) threads(encoder, SOLO, cast.solos, 420, soft);
    }
    if (loom && cast.lint) {
        [encoder setRenderPipelineState:states.lint];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)cast.lint];
    }
    [encoder endEncoding];
    return true;
}

bool video_scene(id<MTLCommandBuffer> commands, double width, double height, double time, float fade, float headroom)
{
    sceneReady = false;
    if (!commands || !fit(commands.device, (NSUInteger)lround(width * SCALE), (NSUInteger)lround(height * SCALE))) {
        fprintf(stderr, "cannot prepare Metal scene at %.0f x %.0f\n", width, height);
        return false;
    }
    const Cast cast = stage(time < 0 ? 0 : time, (float)targets.picture.width, (float)targets.picture.height, &current);
    current.size.w  = fade;
    current.clock.w = headroom;

    // CPU and shader decide on the exact same rounded time.
    const bool apart = current.clock.x > APART_SEC;
    if (!scene(commands, targets.picture, &current, cast, true, !apart)) return false;
    if (apart && !scene(commands, targets.front, &current, cast, false, true)) return false;

    for (int i = 0; i < LEVELS; i++) {
        const id<MTLTexture> source = i ? targets.halo[i - 1] : targets.picture;
        if (!fullscreen(commands, states.down, targets.halo[i], MTLLoadActionDontCare, &current, &source, 1)) return false;
    }
    for (int i = LEVELS - 2; i >= 0; i--)
        if (!fullscreen(commands, states.up, targets.halo[i], MTLLoadActionLoad, &current, &targets.halo[i + 1], 1)) return false;
    sceneReady = true;
    return true;
}

bool video_film(id<MTLCommandBuffer> commands, id<MTLTexture> target)
{
    if (!sceneReady) return false;
    sceneReady = false;
    const id<MTLTexture> sources[] = { targets.picture, targets.halo[0], targets.halo[1], targets.halo[4], targets.front };
    return commands && target && fullscreen(commands, states.film, target, MTLLoadActionDontCare, &current, sources, 5);
}
