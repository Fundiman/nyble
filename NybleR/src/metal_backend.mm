#include "metal_backend.h"
#include "shader_bridge.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cctype>
#include <string>

#import <CoreFoundation/CoreFoundation.h>
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

/* Implemented by the GLFW window bridge; kind 3 is an AppKit NSWindow*. */
extern "C" void *nybler_glfw_native_window(NyblerGlfwWindow *window, int *kind);
enum { NYBLER_GLFW_NATIVE_COCOA = 3 };

/* The public objects store opaque +1 references in void* backend fields.
 * These macros keep the ownership correct with or without ARC enabled. */
#if __has_feature(objc_arc)
#define NYBLER_RETAIN_TO_VOID(obj) ((void *)CFBridgingRetain(obj))
#define NYBLER_BORROW_FROM_VOID(type, ptr) ((type)(__bridge id)(ptr))
#define NYBLER_RELEASE_VOID(ptr) \
  do { if (ptr) CFBridgingRelease((CFTypeRef)(ptr)); } while (0)
#define NYBLER_OBJC_RELEASE(obj) do { (void)(obj); } while (0)
#define NYBLER_SUPER_DEALLOC() do { } while (0)
#else
#define NYBLER_RETAIN_TO_VOID(obj) ((void *)[(obj) retain])
#define NYBLER_BORROW_FROM_VOID(type, ptr) ((type)(ptr))
#define NYBLER_RELEASE_VOID(ptr) \
  do { if (ptr) [(id)(ptr) release]; } while (0)
#define NYBLER_OBJC_RELEASE(obj) [(obj) release]
#define NYBLER_SUPER_DEALLOC() [super dealloc]
#endif

typedef struct NyblerMetalBindingInfo {
  uint32_t binding;
  uint32_t visibility;
  NyblerBindingType type;
  int has_dynamic_offset;
} NyblerMetalBindingInfo;

/* ---- Private boxes stored in the void* backend fields -------------------- */

@interface NyblerMetalBufferBox : NSObject
@property (nonatomic, strong) id<MTLBuffer> buffer;
@end

@implementation NyblerMetalBufferBox
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_buffer);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalTextureBox : NSObject
@property (nonatomic, strong) id<MTLTexture> texture;
/* Surface drawables are owned by the CAMetalLayer, not by this box. */
@property (nonatomic, assign) int borrowed;
@property (nonatomic, assign) uint32_t width;
@property (nonatomic, assign) uint32_t height;
@end

@implementation NyblerMetalTextureBox
- (void)dealloc {
  if (!_borrowed) NYBLER_OBJC_RELEASE(_texture);
  NYBLER_SUPER_DEALLOC();
}
@end

/* A view owns its MTLTexture view object but borrows the parent texture. */
@interface NyblerMetalTextureViewBox : NSObject
@property (nonatomic, strong) id<MTLTexture> texture;
@end

@implementation NyblerMetalTextureViewBox
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_texture);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalSamplerBox : NSObject
@property (nonatomic, strong) id<MTLSamplerState> sampler;
@end

@implementation NyblerMetalSamplerBox
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_sampler);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalLayoutBox : NSObject {
 @public
  NyblerMetalBindingInfo *entries;
  size_t count;
}
@end

@implementation NyblerMetalLayoutBox
- (void)dealloc {
  free(entries);
  entries = NULL;
  count = 0;
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalBoundResource : NSObject
@property (nonatomic, assign) uint32_t binding;
@property (nonatomic, assign) NyblerBindingType type;
@property (nonatomic, assign) uint32_t visibility;
@property (nonatomic, strong) id<MTLBuffer> buffer;
@property (nonatomic, assign) NSUInteger offset;
@property (nonatomic, strong) id<MTLTexture> texture;
@property (nonatomic, strong) id<MTLSamplerState> sampler;
@end

@implementation NyblerMetalBoundResource
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_buffer);
  NYBLER_OBJC_RELEASE(_texture);
  NYBLER_OBJC_RELEASE(_sampler);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalGroupBox : NSObject
@property (nonatomic, strong) NSMutableArray *resources;
@end

@implementation NyblerMetalGroupBox
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_resources);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalPipelineBox : NSObject
@property (nonatomic, strong) id<MTLRenderPipelineState> state;
@property (nonatomic, assign) MTLPrimitiveType primitive;
@end

@implementation NyblerMetalPipelineBox
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_state);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalComputePipelineBox : NSObject
@property (nonatomic, strong) id<MTLComputePipelineState> state;
@property (nonatomic, assign) NSUInteger threads_x;
@property (nonatomic, assign) NSUInteger threads_y;
@property (nonatomic, assign) NSUInteger threads_z;
@end

@implementation NyblerMetalComputePipelineBox
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_state);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalBufferCopyRecord : NSObject
@property (nonatomic, strong) id<MTLBuffer> destination_gpu;
@property (nonatomic, assign) uint8_t *destination_cpu;
@property (nonatomic, assign) NSUInteger destination_offset;
@property (nonatomic, assign) NSUInteger size;
@end

@implementation NyblerMetalBufferCopyRecord
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_destination_gpu);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalCopyRecord : NSObject
@property (nonatomic, strong) id<MTLBuffer> temporary;
@property (nonatomic, strong) id<MTLBuffer> destination_gpu;
@property (nonatomic, assign) uint8_t *destination_cpu;
@property (nonatomic, assign) NSUInteger destination_offset;
@property (nonatomic, assign) NSUInteger source_bytes_per_row;
@property (nonatomic, assign) NSUInteger destination_bytes_per_row;
@property (nonatomic, assign) NSUInteger bytes_per_row;
@property (nonatomic, assign) NSUInteger rows;
@property (nonatomic, assign) NSUInteger slices;
@property (nonatomic, assign) NSUInteger rows_per_image;
@end

@implementation NyblerMetalCopyRecord
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_temporary);
  NYBLER_OBJC_RELEASE(_destination_gpu);
  NYBLER_SUPER_DEALLOC();
}
@end

@interface NyblerMetalContextImpl : NSObject
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, strong) id<MTLCommandQueue> queue;
@property (nonatomic, strong) CAMetalLayer *layer;
/* Borrowed from GLFW; never retained or released here. */
@property (nonatomic, assign) NSWindow *window;
@property (nonatomic, strong) id<CAMetalDrawable> current_drawable;
@property (nonatomic, strong) id<MTLTexture> current_texture;
@property (nonatomic, strong) NSMutableArray *pending_copies;
@property (nonatomic, assign) CGFloat contents_scale;
@end

@implementation NyblerMetalContextImpl
- (void)dealloc {
  NYBLER_OBJC_RELEASE(_device);
  NYBLER_OBJC_RELEASE(_queue);
  NYBLER_OBJC_RELEASE(_layer);
  NYBLER_OBJC_RELEASE(_current_drawable);
  NYBLER_OBJC_RELEASE(_current_texture);
  NYBLER_OBJC_RELEASE(_pending_copies);
  NYBLER_SUPER_DEALLOC();
}
@end

/* ---- Small helpers ------------------------------------------------------- */

static NyblerMetalContextImpl *nybler_metal_context(NyblerDevice *device) {
  if (!device || !device->backend_context) return nil;
  return NYBLER_BORROW_FROM_VOID(NyblerMetalContextImpl *, device->backend_context);
}

static NyblerMetalContextImpl *nybler_metal_surface_context(NyblerSurface *surface) {
  if (!surface || !surface->device) return nybler_metal_context(NULL);
  NyblerMetalContextImpl *context = nybler_metal_context(surface->device);
  if (!context && surface->backend_context) {
    context = NYBLER_BORROW_FROM_VOID(NyblerMetalContextImpl *, surface->backend_context);
  }
  return context;
}

static MTLPixelFormat nybler_metal_pixel_format(NyblerTextureFormat format) {
  switch (format) {
    case NYBLER_TEXTURE_FORMAT_R8_UNORM: return MTLPixelFormatR8Unorm;
    case NYBLER_TEXTURE_FORMAT_RG8_UNORM: return MTLPixelFormatRG8Unorm;
    case NYBLER_TEXTURE_FORMAT_RGBA8_UNORM: return MTLPixelFormatRGBA8Unorm;
    case NYBLER_TEXTURE_FORMAT_BGRA8_UNORM: return MTLPixelFormatBGRA8Unorm;
    case NYBLER_TEXTURE_FORMAT_R16_FLOAT: return MTLPixelFormatR16Float;
    case NYBLER_TEXTURE_FORMAT_R32_FLOAT: return MTLPixelFormatR32Float;
    case NYBLER_TEXTURE_FORMAT_RG32_FLOAT: return MTLPixelFormatRG32Float;
    case NYBLER_TEXTURE_FORMAT_RGBA32_FLOAT: return MTLPixelFormatRGBA32Float;
    case NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS: return MTLPixelFormatDepth24Unorm_Stencil8;
    case NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT: return MTLPixelFormatDepth32Float;
    default: return MTLPixelFormatInvalid;
  }
}

static uint32_t nybler_metal_bytes_per_pixel(NyblerTextureFormat format) {
  switch (format) {
    case NYBLER_TEXTURE_FORMAT_R8_UNORM: return 1;
    case NYBLER_TEXTURE_FORMAT_RG8_UNORM:
    case NYBLER_TEXTURE_FORMAT_R16_FLOAT: return 2;
    case NYBLER_TEXTURE_FORMAT_RGBA8_UNORM:
    case NYBLER_TEXTURE_FORMAT_BGRA8_UNORM:
    case NYBLER_TEXTURE_FORMAT_R32_FLOAT:
    case NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS:
    case NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT: return 4;
    case NYBLER_TEXTURE_FORMAT_RG32_FLOAT: return 8;
    case NYBLER_TEXTURE_FORMAT_RGBA32_FLOAT: return 16;
    default: return 0;
  }
}

static int nybler_metal_is_depth_format(NyblerTextureFormat format) {
  return format == NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS ||
         format == NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT;
}

static uint32_t nybler_metal_mip_size(uint32_t size, uint32_t level) {
  uint32_t value = size >> level;
  return value ? value : 1;
}

static MTLTextureType nybler_metal_texture_type(
  NyblerTextureViewDimension dimension,
  uint32_t layer_count
) {
  switch (dimension) {
    case NYBLER_TEXTURE_VIEW_DIMENSION_2D_ARRAY:
    case NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY:
      return layer_count > 1 ? MTLTextureType2DArray : MTLTextureType2D;
    case NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D:
    case NYBLER_TEXTURE_VIEW_DIMENSION_2D:
    default:
      return MTLTextureType2D;
  }
}

static MTLTextureUsage nybler_metal_texture_usage(uint32_t usage) {
  /* Metal has no explicit copy-source/copy-dst usage bits; both are implicit
   * for a texture that is otherwise renderable or sampleable. */
  NSUInteger result = 0;
  if (usage & NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT) result |= MTLTextureUsageRenderTarget;
  if (usage & NYBLER_TEXTURE_USAGE_TEXTURE_BINDING) result |= MTLTextureUsageShaderRead;
  if (usage & NYBLER_TEXTURE_USAGE_STORAGE_BINDING) {
    result |= MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
  }
  if (usage & (NYBLER_TEXTURE_USAGE_COPY_SRC | NYBLER_TEXTURE_USAGE_COPY_DST)) {
    result |= MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
  }
  return (MTLTextureUsage)result;
}

static MTLSamplerAddressMode nybler_metal_address_mode(NyblerAddressMode mode) {
  switch (mode) {
    case NYBLER_ADDRESS_MODE_REPEAT: return MTLSamplerAddressModeRepeat;
    case NYBLER_ADDRESS_MODE_MIRROR_REPEAT: return MTLSamplerAddressModeMirrorRepeat;
    case NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE:
    default: return MTLSamplerAddressModeClampToEdge;
  }
}

static MTLSamplerMinMagFilter nybler_metal_minmag_filter(NyblerFilterMode filter) {
  return filter == NYBLER_FILTER_MODE_LINEAR
    ? MTLSamplerMinMagFilterLinear
    : MTLSamplerMinMagFilterNearest;
}

static MTLSamplerMipFilter nybler_metal_mip_filter(NyblerFilterMode filter) {
  return filter == NYBLER_FILTER_MODE_LINEAR
    ? MTLSamplerMipFilterLinear
    : MTLSamplerMipFilterNearest;
}

static MTLCompareFunction nybler_metal_compare(NyblerCompareFunction compare) {
  switch (compare) {
    case NYBLER_COMPARE_FUNCTION_NEVER: return MTLCompareFunctionNever;
    case NYBLER_COMPARE_FUNCTION_LESS: return MTLCompareFunctionLess;
    case NYBLER_COMPARE_FUNCTION_EQUAL: return MTLCompareFunctionEqual;
    case NYBLER_COMPARE_FUNCTION_LESS_EQUAL: return MTLCompareFunctionLessEqual;
    case NYBLER_COMPARE_FUNCTION_GREATER: return MTLCompareFunctionGreater;
    case NYBLER_COMPARE_FUNCTION_NOT_EQUAL: return MTLCompareFunctionNotEqual;
    case NYBLER_COMPARE_FUNCTION_GREATER_EQUAL: return MTLCompareFunctionGreaterEqual;
    case NYBLER_COMPARE_FUNCTION_ALWAYS: return MTLCompareFunctionAlways;
    case NYBLER_COMPARE_FUNCTION_NONE:
    default: return MTLCompareFunctionNever;
  }
}

static MTLVertexFormat nybler_metal_vertex_format(NyblerVertexFormat format) {
  switch (format) {
    case NYBLER_VERTEX_FORMAT_FLOAT32: return MTLVertexFormatFloat;
    case NYBLER_VERTEX_FORMAT_FLOAT32X2: return MTLVertexFormatFloat2;
    case NYBLER_VERTEX_FORMAT_FLOAT32X3: return MTLVertexFormatFloat3;
    case NYBLER_VERTEX_FORMAT_FLOAT32X4: return MTLVertexFormatFloat4;
    default: return MTLVertexFormatInvalid;
  }
}

static uint32_t nybler_metal_vertex_components(NyblerVertexFormat format) {
  switch (format) {
    case NYBLER_VERTEX_FORMAT_FLOAT32: return 1;
    case NYBLER_VERTEX_FORMAT_FLOAT32X2: return 2;
    case NYBLER_VERTEX_FORMAT_FLOAT32X3: return 3;
    case NYBLER_VERTEX_FORMAT_FLOAT32X4: return 4;
    default: return 0;
  }
}

static MTLPrimitiveType nybler_metal_primitive(NyblerPrimitiveTopology topology) {
  switch (topology) {
    case NYBLER_PRIMITIVE_TOPOLOGY_POINT_LIST: return MTLPrimitiveTypePoint;
    case NYBLER_PRIMITIVE_TOPOLOGY_LINE_LIST: return MTLPrimitiveTypeLine;
    case NYBLER_PRIMITIVE_TOPOLOGY_LINE_STRIP: return MTLPrimitiveTypeLineStrip;
    case NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP: return MTLPrimitiveTypeTriangleStrip;
    case NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:
    default: return MTLPrimitiveTypeTriangle;
  }
}

static NSUInteger nybler_metal_align_row(NSUInteger bytes_per_row) {
  return (bytes_per_row + 255u) & ~(NSUInteger)255u;
}

static NSString *nybler_metal_string(const uint8_t *data, size_t size) {
  if (!data || size > (size_t)NSUIntegerMax) return nil;
  return [[NSString alloc] initWithBytes:data
                                  length:(NSUInteger)size
                                encoding:NSUTF8StringEncoding];
}

static const char *nybler_metal_label(const char *label) {
  return label ? label : "nybler";
}

static void nybler_metal_apply_layer_size(
  NyblerMetalContextImpl *context,
  NyblerSurface *surface,
  uint32_t width,
  uint32_t height
) {
  if (!context || !context.layer) return;

  NSView *content = context.window ? [context.window contentView] : nil;
  CGRect bounds = content ? [content bounds] : CGRectZero;
  CGFloat width_points = bounds.size.width > 0 ? bounds.size.width : (CGFloat)width;
  CGFloat height_points = bounds.size.height > 0 ? bounds.size.height : (CGFloat)height;
  CGFloat scale = context.contents_scale > 0 ? context.contents_scale : 1.0;

  context.layer.frame = bounds;
  context.layer.contentsScale = scale;
  context.layer.drawableSize = CGSizeMake(width_points * scale, height_points * scale);
  if (surface) {
    surface->width = width;
    surface->height = height;
  }
}

/* ---- Capability detection ------------------------------------------------ */

static int nybler_metal_query_available(void) {
  @autoreleasepool {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    return device ? 1 : 0;
  }
}

int nybler_metal_available(void) {
  static int cached = nybler_metal_query_available();
  return cached;
}

/* ---- Device / surface ---------------------------------------------------- */

NyblerResult nybler_metal_init(
  NyblerDevice *device,
  NyblerSurface *surface,
  NyblerMetalContext **out_context
) {
  if (!out_context) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_context = NULL;
  if (!device || !surface || !surface->window) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (!nybler_metal_available()) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  int kind = 0;
  void *native = nybler_glfw_native_window(surface->window, &kind);
  if (!native || kind != NYBLER_GLFW_NATIVE_COCOA) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  NyblerMetalContextImpl *context = [NyblerMetalContextImpl alloc];
  if (!context) return NYBLER_ERROR_OUT_OF_MEMORY;
  context = [context init];
  if (!context) {
    NYBLER_OBJC_RELEASE(context);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  id<MTLDevice> metal_device = MTLCreateSystemDefaultDevice();
  if (!metal_device) {
    NYBLER_OBJC_RELEASE(context);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  context.device = metal_device;
  context.queue = [metal_device newCommandQueue];
  if (!context.queue) {
    NYBLER_OBJC_RELEASE(context);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  NSWindow *window = NYBLER_BORROW_FROM_VOID(NSWindow *, native);
  NSView *content = [window contentView];
  if (!content) {
    NYBLER_OBJC_RELEASE(context);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  context.window = window;

  [content setWantsLayer:YES];
  CAMetalLayer *layer = nil;
  CALayer *existing = [content layer];
  if ([existing isKindOfClass:[CAMetalLayer class]]) {
    layer = (CAMetalLayer *)existing;
  } else {
    layer = [CAMetalLayer layer];
    if (!layer) {
      NYBLER_OBJC_RELEASE(context);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    [content setLayer:layer];
  }
  context.layer = layer;
  layer.device = metal_device;
  layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
  layer.opaque = YES;

  CGFloat scale = 1.0;
  if ([window respondsToSelector:@selector(backingScaleFactor)]) {
    scale = [window backingScaleFactor];
  }
  if (!(scale > 0)) scale = 1.0;
  context.contents_scale = scale;
  context.pending_copies = [NSMutableArray array];
  if (!context.pending_copies) {
    NYBLER_OBJC_RELEASE(context);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  nybler_metal_apply_layer_size(context, surface, surface->width, surface->height);
  *out_context = (NyblerMetalContext *)NYBLER_RETAIN_TO_VOID(context);
  NYBLER_OBJC_RELEASE(context);
  return NYBLER_OK;
}

void nybler_metal_destroy(NyblerDevice *device) {
  if (!device || !device->backend_context) return;
  void *context = device->backend_context;
  if (device->surface && device->surface->backend_context == context) {
    device->surface->backend_context = NULL;
  }
  NYBLER_RELEASE_VOID(context);
  device->backend_context = NULL;
}

NyblerResult nybler_metal_surface_resize(
  NyblerSurface *surface,
  uint32_t width,
  uint32_t height
) {
  if (!surface || !width || !height) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_surface_context(surface);
  if (!context || !context.layer || !context.queue) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  /* The outstanding drawable belongs to the old drawable size. */
  context.current_drawable = nil;
  context.current_texture = nil;
  nybler_metal_apply_layer_size(context, surface, width, height);
  return NYBLER_OK;
}

NyblerResult nybler_metal_surface_current_texture(
  NyblerSurface *surface,
  NyblerTexture **out_texture
) {
  if (!surface || !out_texture || !*out_texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_surface_context(surface);
  if (!context || !context.layer || !context.queue) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  if (!context.current_drawable || !context.current_texture) {
    id<CAMetalDrawable> drawable = [context.layer nextDrawable];
    if (!drawable || !drawable.texture) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    context.current_drawable = drawable;
    context.current_texture = drawable.texture;
  }

  NyblerTexture *texture = *out_texture;
  NyblerMetalTextureBox *box = nil;
  if (texture->backend) {
    box = NYBLER_BORROW_FROM_VOID(NyblerMetalTextureBox *, texture->backend);
    box.texture = context.current_texture;
    box.borrowed = 1;
    box.width = (uint32_t)context.current_texture.width;
    box.height = (uint32_t)context.current_texture.height;
  } else {
    box = [NyblerMetalTextureBox alloc];
    if (!box) return NYBLER_ERROR_OUT_OF_MEMORY;
    box = [box init];
    if (!box) {
      NYBLER_OBJC_RELEASE(box);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    box.texture = context.current_texture;
    box.borrowed = 1;
    box.width = (uint32_t)context.current_texture.width;
    box.height = (uint32_t)context.current_texture.height;
    texture->backend = NYBLER_RETAIN_TO_VOID(box);
    NYBLER_OBJC_RELEASE(box);
  }
  texture->descriptor.format = NYBLER_TEXTURE_FORMAT_BGRA8_UNORM;
  texture->descriptor.size.width = box.width;
  texture->descriptor.size.height = box.height;
  return NYBLER_OK;
}

NyblerResult nybler_metal_surface_present(NyblerSurface *surface) {
  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_surface_context(surface);
  if (!context || !context.layer || !context.queue) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  id<CAMetalDrawable> drawable = context.current_drawable;
  if (drawable) [drawable present];
  context.current_drawable = nil;
  context.current_texture = nil;

  /* surface.c reuses the same NyblerTexture across frames, so refresh its
   * backend now; the next frame's public current_texture() is then valid. */
  if (surface->current_texture) {
    id<CAMetalDrawable> next = [context.layer nextDrawable];
    if (next && next.texture) {
      context.current_drawable = next;
      context.current_texture = next.texture;
      if (surface->current_texture->backend) {
        NyblerMetalTextureBox *box = NYBLER_BORROW_FROM_VOID(
          NyblerMetalTextureBox *, surface->current_texture->backend);
        box.texture = next.texture;
        box.borrowed = 1;
        box.width = (uint32_t)next.texture.width;
        box.height = (uint32_t)next.texture.height;
      }
    }
  }
  return NYBLER_OK;
}

/* ---- Buffers ------------------------------------------------------------- */

NyblerResult nybler_metal_create_buffer(NyblerDevice *device, NyblerBuffer *buffer) {
  if (!buffer) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_context(device ? device : buffer->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  NSUInteger length = buffer->size > (uint64_t)NSUIntegerMax
    ? (NSUInteger)NSUIntegerMax
    : (NSUInteger)buffer->size;
  if (length == 0) length = 1;

  id<MTLBuffer> mtl_buffer = nil;
  if (buffer->size && buffer->data) {
    mtl_buffer = [context.device newBufferWithBytes:buffer->data
                                             length:length
                                            options:MTLResourceStorageModeShared];
  } else {
    mtl_buffer = [context.device newBufferWithLength:length
                                             options:MTLResourceStorageModeShared];
  }
  if (!mtl_buffer) return NYBLER_ERROR_OUT_OF_MEMORY;

  NyblerMetalBufferBox *box = [NyblerMetalBufferBox alloc];
  if (!box) {
    NYBLER_OBJC_RELEASE(mtl_buffer);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(mtl_buffer);
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box.buffer = mtl_buffer;
  buffer->backend = NYBLER_RETAIN_TO_VOID(box);
  NYBLER_OBJC_RELEASE(box);
  NYBLER_OBJC_RELEASE(mtl_buffer);
  return NYBLER_OK;
}

void nybler_metal_destroy_buffer(NyblerBuffer *buffer) {
  if (!buffer || !buffer->backend) return;
  NYBLER_RELEASE_VOID(buffer->backend);
  buffer->backend = NULL;
}

NyblerResult nybler_metal_write_buffer(
  NyblerBuffer *buffer,
  uint64_t offset,
  const void *data,
  size_t size
) {
  if (!buffer || !data) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!buffer->backend) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (offset > buffer->size || (uint64_t)size > buffer->size - offset) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  NyblerMetalBufferBox *box = NYBLER_BORROW_FROM_VOID(NyblerMetalBufferBox *, buffer->backend);
  id<MTLBuffer> mtl_buffer = box.buffer;
  if (!mtl_buffer || offset > mtl_buffer.length ||
      (uint64_t)size > (uint64_t)mtl_buffer.length - offset) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (size) memcpy((uint8_t *)mtl_buffer.contents + offset, data, size);
  return NYBLER_OK;
}

/* ---- Textures ------------------------------------------------------------ */

NyblerResult nybler_metal_create_texture(NyblerDevice *device, NyblerTexture *texture) {
  if (!texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_context(device ? device : texture->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  const NyblerTextureDescriptor *descriptor = &texture->descriptor;
  MTLPixelFormat format = nybler_metal_pixel_format(descriptor->format);
  uint32_t bpp = nybler_metal_bytes_per_pixel(descriptor->format);
  const NyblerExtent3D *size = &descriptor->size;
  int is_depth = nybler_metal_is_depth_format(descriptor->format);
  if (format == MTLPixelFormatInvalid || bpp == 0 || size->width == 0 ||
      size->height == 0 || size->depth_or_array_layers == 0 ||
      descriptor->mip_level_count == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if ((descriptor->sample_count != 1 && descriptor->sample_count != 4) ||
      (descriptor->sample_count == 4 && descriptor->mip_level_count != 1) ||
      (is_depth && descriptor->sample_count != 1)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  MTLTextureDescriptor *mtl_descriptor =
    [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                       width:(NSUInteger)size->width
                                                      height:(NSUInteger)size->height
                                                   mipmapped:NO];
  if (!mtl_descriptor) return NYBLER_ERROR_OUT_OF_MEMORY;
  mtl_descriptor.textureType = size->depth_or_array_layers > 1
    ? MTLTextureType2DArray : MTLTextureType2D;
  mtl_descriptor.mipmapLevelCount = descriptor->mip_level_count;
  mtl_descriptor.arrayLength = size->depth_or_array_layers;
  mtl_descriptor.sampleCount = descriptor->sample_count == 4 ? 4 : 1;
  mtl_descriptor.depth = is_depth ? YES : NO;
  mtl_descriptor.usage = (MTLTextureUsage)(
    nybler_metal_texture_usage(descriptor->usage) | MTLTextureUsageShaderRead);
  mtl_descriptor.storageMode = MTLStorageModeShared;

  id<MTLTexture> mtl_texture = [context.device newTextureWithDescriptor:mtl_descriptor];
  if (!mtl_texture) return NYBLER_ERROR_OUT_OF_MEMORY;

  for (uint32_t level = 0; level < descriptor->mip_level_count; ++level) {
    const void *initial_data = NULL;
    NSUInteger mip_width;
    NSUInteger mip_height;
    NSUInteger row_bytes;
    NSUInteger bytes_per_image;

    if (texture->initial_data_levels && level < texture->initial_data_level_count) {
      initial_data = texture->initial_data_levels[level];
    } else if (level == 0) {
      initial_data = descriptor->initial_data;
    }
    if (!initial_data) continue;
    if (descriptor->sample_count != 1) {
      NYBLER_OBJC_RELEASE(mtl_texture);
      return NYBLER_ERROR_UNSUPPORTED;
    }
    mip_width = (NSUInteger)nybler_metal_mip_size(size->width, level);
    mip_height = (NSUInteger)nybler_metal_mip_size(size->height, level);
    row_bytes = mip_width * (NSUInteger)bpp;
    bytes_per_image = row_bytes * mip_height;
    [mtl_texture replaceRegion:MTLRegionMake2D(0, 0, mip_width, mip_height)
                   mipmapLevel:level
                         slice:0
                     withBytes:initial_data
                   bytesPerRow:row_bytes
                 bytesPerImage:bytes_per_image];
  }

  NyblerMetalTextureBox *box = [NyblerMetalTextureBox alloc];
  if (!box) {
    NYBLER_OBJC_RELEASE(mtl_texture);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(mtl_texture);
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box.texture = mtl_texture;
  box.borrowed = 0;
  box.width = size->width;
  box.height = size->height;
  texture->backend = NYBLER_RETAIN_TO_VOID(box);
  NYBLER_OBJC_RELEASE(box);
  NYBLER_OBJC_RELEASE(mtl_texture);
  return NYBLER_OK;
}

void nybler_metal_destroy_texture(NyblerTexture *texture) {
  if (!texture || !texture->backend) return;
  NYBLER_RELEASE_VOID(texture->backend);
  texture->backend = NULL;
}

NyblerResult nybler_metal_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
) {
  if (!device || !view || !view->texture || !view->texture->backend) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  NyblerMetalContextImpl *context = nybler_metal_context(
    device ? device : view->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  const NyblerTextureViewDescriptor *descriptor = &view->descriptor;
  NyblerMetalTextureBox *parent = NYBLER_BORROW_FROM_VOID(
    NyblerMetalTextureBox *, view->texture->backend);
  id<MTLTexture> parent_texture = parent.texture;
  if (!parent_texture) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  MTLPixelFormat format = nybler_metal_pixel_format(descriptor->format);
  NSUInteger mip_count = descriptor->mip_level_count
    ? (NSUInteger)descriptor->mip_level_count
    : (NSUInteger)(parent_texture.mipmapLevelCount - descriptor->base_mip_level);
  NSUInteger layer_count = descriptor->array_layer_count
    ? (NSUInteger)descriptor->array_layer_count
    : (NSUInteger)(parent_texture.arrayLength - descriptor->base_array_layer);
  if (format == MTLPixelFormatInvalid ||
      descriptor->base_mip_level >= parent_texture.mipmapLevelCount ||
      descriptor->base_array_layer >= parent_texture.arrayLength ||
      mip_count == 0 || layer_count == 0 ||
      (NSUInteger)descriptor->base_mip_level + mip_count > parent_texture.mipmapLevelCount ||
      (NSUInteger)descriptor->base_array_layer + layer_count > parent_texture.arrayLength) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  id<MTLTexture> mtl_view = [parent_texture
    newTextureViewWithPixelFormat:format
                      textureType:nybler_metal_texture_type(
                        descriptor->dimension, (uint32_t)layer_count)
                           levels:NSMakeRange(descriptor->base_mip_level, mip_count)
                           slices:NSMakeRange(descriptor->base_array_layer, layer_count)];
  if (!mtl_view) return NYBLER_ERROR_UNSUPPORTED;

  NyblerMetalTextureViewBox *box = [NyblerMetalTextureViewBox alloc];
  if (!box) {
    NYBLER_OBJC_RELEASE(mtl_view);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(mtl_view);
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box.texture = mtl_view;
  view->backend = NYBLER_RETAIN_TO_VOID(box);
  NYBLER_OBJC_RELEASE(box);
  NYBLER_OBJC_RELEASE(mtl_view);
  return NYBLER_OK;
}

void nybler_metal_destroy_texture_view(NyblerTextureView *view) {
  if (!view || !view->backend) return;
  NYBLER_RELEASE_VOID(view->backend);
  view->backend = NULL;
}

NyblerResult nybler_metal_generate_mipmaps(NyblerTexture *texture) {
  if (!texture || !texture->backend) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalTextureBox *box = NYBLER_BORROW_FROM_VOID(
    NyblerMetalTextureBox *, texture->backend);
  id<MTLTexture> mtl_texture = box.texture;
  if (!mtl_texture) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (mtl_texture.mipmapLevelCount < 2 || mtl_texture.sampleCount != 1) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  return NYBLER_OK;
}

/* ---- Samplers ------------------------------------------------------------ */

NyblerResult nybler_metal_create_sampler(NyblerDevice *device, NyblerSampler *sampler) {
  if (!sampler) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_context(device ? device : sampler->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  MTLSamplerDescriptor *descriptor = [MTLSamplerDescriptor new];
  if (!descriptor) return NYBLER_ERROR_OUT_OF_MEMORY;
  descriptor.sAddressMode = nybler_metal_address_mode(sampler->descriptor.address_mode_u);
  descriptor.tAddressMode = nybler_metal_address_mode(sampler->descriptor.address_mode_v);
  descriptor.rAddressMode = nybler_metal_address_mode(sampler->descriptor.address_mode_w);
  descriptor.minFilter = nybler_metal_minmag_filter(sampler->descriptor.min_filter);
  descriptor.magFilter = nybler_metal_minmag_filter(sampler->descriptor.mag_filter);
  descriptor.mipFilter = nybler_metal_mip_filter(sampler->descriptor.mipmap_filter);
  descriptor.compareFunction = nybler_metal_compare(sampler->descriptor.compare);
  descriptor.lodMinClamp = sampler->descriptor.lod_min_clamp;
  descriptor.lodMaxClamp = sampler->descriptor.lod_max_clamp > sampler->descriptor.lod_min_clamp
    ? sampler->descriptor.lod_max_clamp
    : sampler->descriptor.lod_min_clamp;
  descriptor.label = [NSString stringWithUTF8String:nybler_metal_label(sampler->label)];

  id<MTLSamplerState> state = [context.device newSamplerStateWithDescriptor:descriptor];
  NYBLER_OBJC_RELEASE(descriptor);
  if (!state) return NYBLER_ERROR_OUT_OF_MEMORY;

  NyblerMetalSamplerBox *box = [NyblerMetalSamplerBox alloc];
  if (!box) {
    NYBLER_OBJC_RELEASE(state);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(state);
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box.sampler = state;
  sampler->backend = NYBLER_RETAIN_TO_VOID(box);
  NYBLER_OBJC_RELEASE(box);
  NYBLER_OBJC_RELEASE(state);
  return NYBLER_OK;
}

void nybler_metal_destroy_sampler(NyblerSampler *sampler) {
  if (!sampler || !sampler->backend) return;
  NYBLER_RELEASE_VOID(sampler->backend);
  sampler->backend = NULL;
}

/* ---- Bind group layout / bind group -------------------------------------- */

NyblerResult nybler_metal_create_bind_group_layout(
  NyblerDevice *device,
  NyblerBindGroupLayout *layout
) {
  if (!layout) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_context(device ? device : layout->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  NyblerMetalLayoutBox *box = [NyblerMetalLayoutBox alloc];
  if (!box) return NYBLER_ERROR_OUT_OF_MEMORY;
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  if (layout->entry_count) {
    box->entries = (NyblerMetalBindingInfo *)calloc(
      layout->entry_count, sizeof(NyblerMetalBindingInfo));
    if (!box->entries) {
      NYBLER_OBJC_RELEASE(box);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    for (size_t i = 0; i < layout->entry_count; ++i) {
      box->entries[i].binding = layout->entries[i].binding;
      box->entries[i].visibility = layout->entries[i].visibility;
      box->entries[i].type = layout->entries[i].binding_type;
      box->entries[i].has_dynamic_offset = layout->entries[i].has_dynamic_offset;
    }
    box->count = layout->entry_count;
  }

  layout->backend = NYBLER_RETAIN_TO_VOID(box);
  NYBLER_OBJC_RELEASE(box);
  return NYBLER_OK;
}

void nybler_metal_destroy_bind_group_layout(NyblerBindGroupLayout *layout) {
  if (!layout || !layout->backend) return;
  NYBLER_RELEASE_VOID(layout->backend);
  layout->backend = NULL;
}

static const NyblerMetalBindingInfo *nybler_metal_layout_entry(
  const NyblerBindGroup *group,
  uint32_t binding
) {
  if (!group || !group->layout || !group->layout->backend) return NULL;
  NyblerMetalLayoutBox *layout =
    NYBLER_BORROW_FROM_VOID(NyblerMetalLayoutBox *, group->layout->backend);
  for (size_t i = 0; i < layout->count; ++i) {
    if (layout->entries[i].binding == binding) return &layout->entries[i];
  }
  return NULL;
}

NyblerResult nybler_metal_create_bind_group(NyblerDevice *device, NyblerBindGroup *group) {
  if (!group) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_context(device ? device : group->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  NyblerMetalGroupBox *box = [NyblerMetalGroupBox alloc];
  if (!box) return NYBLER_ERROR_OUT_OF_MEMORY;
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  box.resources = [NSMutableArray arrayWithCapacity:group->entry_count ? group->entry_count : 1];
  if (!box.resources) {
    NYBLER_OBJC_RELEASE(box);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  for (size_t i = 0; i < group->entry_count; ++i) {
    const NyblerBindGroupEntryStorage *entry = &group->entries[i];
    const NyblerMetalBindingInfo *info = nybler_metal_layout_entry(group, entry->binding);
    NyblerBindingType type = info ? info->type : entry->binding_type;
    uint32_t visibility = info ? info->visibility : 0;
    if (info && info->has_dynamic_offset) {
      NYBLER_OBJC_RELEASE(box);
      return NYBLER_ERROR_UNSUPPORTED;
    }

    NyblerMetalBoundResource *resource = [NyblerMetalBoundResource alloc];
    if (!resource) {
      NYBLER_OBJC_RELEASE(box);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    resource = [resource init];
    if (!resource) {
      NYBLER_OBJC_RELEASE(resource);
      NYBLER_OBJC_RELEASE(box);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    resource.binding = entry->binding;
    resource.type = type;
    resource.visibility = visibility;
    resource.offset = (NSUInteger)entry->offset;

    switch (type) {
      case NYBLER_BINDING_TYPE_UNIFORM_BUFFER:
      case NYBLER_BINDING_TYPE_STORAGE_BUFFER:
      case NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER:
        if (!entry->buffer || !entry->buffer->backend) {
          NYBLER_OBJC_RELEASE(resource);
          NYBLER_OBJC_RELEASE(box);
          return NYBLER_ERROR_INVALID_ARGUMENT;
        }
        resource.buffer = NYBLER_BORROW_FROM_VOID(
          NyblerMetalBufferBox *, entry->buffer->backend).buffer;
        break;
      case NYBLER_BINDING_TYPE_TEXTURE:
      case NYBLER_BINDING_TYPE_STORAGE_TEXTURE:
        if (entry->texture_view && entry->texture_view->backend) {
          resource.texture = NYBLER_BORROW_FROM_VOID(
            NyblerMetalTextureViewBox *, entry->texture_view->backend).texture;
        } else if (entry->texture && entry->texture->backend) {
          resource.texture = NYBLER_BORROW_FROM_VOID(
            NyblerMetalTextureBox *, entry->texture->backend).texture;
        } else {
          NYBLER_OBJC_RELEASE(resource);
          NYBLER_OBJC_RELEASE(box);
          return NYBLER_ERROR_INVALID_ARGUMENT;
        }
        break;
      case NYBLER_BINDING_TYPE_SAMPLER:
      case NYBLER_BINDING_TYPE_COMPARISON_SAMPLER:
        if (!entry->sampler || !entry->sampler->backend) {
          NYBLER_OBJC_RELEASE(resource);
          NYBLER_OBJC_RELEASE(box);
          return NYBLER_ERROR_INVALID_ARGUMENT;
        }
        resource.sampler = NYBLER_BORROW_FROM_VOID(
          NyblerMetalSamplerBox *, entry->sampler->backend).sampler;
        break;
      default:
        NYBLER_OBJC_RELEASE(resource);
        NYBLER_OBJC_RELEASE(box);
        return NYBLER_ERROR_UNSUPPORTED;
    }
    [box.resources addObject:resource];
    NYBLER_OBJC_RELEASE(resource);
  }

  group->backend = NYBLER_RETAIN_TO_VOID(box);
  NYBLER_OBJC_RELEASE(box);
  return NYBLER_OK;
}

void nybler_metal_destroy_bind_group(NyblerBindGroup *group) {
  if (!group || !group->backend) return;
  NYBLER_RELEASE_VOID(group->backend);
  group->backend = NULL;
}

/* ---- Pipeline ------------------------------------------------------------ */

static NSUInteger nybler_metal_msl_slot(
  uint32_t binding,
  NyblerBindingType type
) {
  /* Vertex buffers occupy index 0 in the vertex buffer argument table, so all
   * WGSL buffers are shifted by one. Textures and samplers live in separate
   * argument tables and keep their WGSL binding number. */
  switch (type) {
    case NYBLER_BINDING_TYPE_UNIFORM_BUFFER:
    case NYBLER_BINDING_TYPE_STORAGE_BUFFER:
    case NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER:
      return (NSUInteger)binding + 1u;
    case NYBLER_BINDING_TYPE_TEXTURE:
    case NYBLER_BINDING_TYPE_STORAGE_TEXTURE:
    case NYBLER_BINDING_TYPE_SAMPLER:
    case NYBLER_BINDING_TYPE_COMPARISON_SAMPLER:
    default:
      return (NSUInteger)binding;
  }
}

static std::string nybler_metal_strip_comments(const std::string &text) {
  std::string result;
  result.reserve(text.size());
  bool line_comment = false;
  bool block_comment = false;
  for (size_t i = 0; i < text.size(); ++i) {
    const char value = text[i];
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';
    if (line_comment) {
      if (value == '\n') {
        result.push_back(value);
        line_comment = false;
      }
      continue;
    }
    if (block_comment) {
      if (value == '*' && next == '/') {
        block_comment = false;
        ++i;
      } else if (value == '\n') {
        result.push_back(value);
      }
      continue;
    }
    if (value == '/' && next == '/') {
      line_comment = true;
      ++i;
    } else if (value == '/' && next == '*') {
      /* Comments separate WGSL tokens; keep a space when removing one. */
      result.push_back(' ');
      block_comment = true;
      ++i;
    } else {
      result.push_back(value);
    }
  }
  return result;
}

static int nybler_metal_is_space(char value) {
  return std::isspace(static_cast<unsigned char>(value)) != 0;
}

static int nybler_metal_is_ident(char value) {
  const unsigned char byte = static_cast<unsigned char>(value);
  return std::isalnum(byte) != 0 || byte == '_';
}

/* Threadgroup dimensions come from the compute entry point's
 * @workgroup_size attribute. WGSL allows attributes in any order, so the
 * attribute is resolved from the selected function's declaration rather than
 * from the first compute function in the module. */
static void nybler_metal_workgroup_size(
  NyblerShaderModule *module,
  const char *entry_point,
  NSUInteger *out_x,
  NSUInteger *out_y,
  NSUInteger *out_z
) {
  *out_x = 1;
  *out_y = 1;
  *out_z = 1;
  if (!module || !module->source || module->source_size == 0 ||
      !entry_point || !*entry_point) {
    return;
  }

  const std::string text = nybler_metal_strip_comments(std::string(
    reinterpret_cast<const char *>(module->source), module->source_size));
  const size_t name_length = std::strlen(entry_point);
  size_t name = std::string::npos;
  size_t cursor = 0;
  while ((cursor = text.find("fn", cursor)) != std::string::npos) {
    const size_t after_keyword = cursor + 2;
    if (cursor > 0 && nybler_metal_is_ident(text[cursor - 1])) {
      cursor += 2;
      continue;
    }
    if (after_keyword >= text.size() ||
        !nybler_metal_is_space(text[after_keyword])) {
      cursor += 2;
      continue;
    }
    size_t start = after_keyword;
    while (start < text.size() && nybler_metal_is_space(text[start])) ++start;
    if (text.compare(start, name_length, entry_point) != 0) {
      cursor += 2;
      continue;
    }
    const size_t end = start + name_length;
    if (end < text.size() && nybler_metal_is_ident(text[end])) {
      cursor += 2;
      continue;
    }
    name = start;
    break;
  }
  if (name == std::string::npos) return;

  size_t declaration_start = 0;
  for (size_t i = name; i > 0; --i) {
    if (text[i - 1] == '}' || text[i - 1] == ';') {
      declaration_start = i;
      break;
    }
  }
  const size_t attribute = text.find("@workgroup_size", declaration_start);
  if (attribute == std::string::npos || attribute > name) return;
  const size_t open = text.find('(', attribute + 15);
  if (open == std::string::npos || open > name) return;
  const size_t close = text.find(')', open + 1);
  if (close == std::string::npos || close <= open) return;

  const std::string values = text.substr(open + 1, close - open - 1);
  NSUInteger dimensions[3] = {1, 1, 1};
  size_t count = 0;
  size_t position = 0;
  while (count < 3 && position < values.size()) {
    const size_t comma = values.find(',', position);
    const size_t limit = comma == std::string::npos ? values.size() : comma;
    size_t begin = position;
    size_t end = limit;
    while (begin < end && nybler_metal_is_space(values[begin])) ++begin;
    while (end > begin && nybler_metal_is_space(values[end - 1])) --end;

    if (begin < end && values[begin] >= '0' && values[begin] <= '9') {
      const std::string token = values.substr(begin, end - begin);
      char *parse_end = NULL;
      const unsigned long value = strtoul(token.c_str(), &parse_end, 10);
      if (parse_end && (*parse_end == 'u' || *parse_end == 'U' ||
                        *parse_end == 'i' || *parse_end == 'I')) {
        ++parse_end;
      }
      while (parse_end && *parse_end &&
             nybler_metal_is_space(*parse_end)) {
        ++parse_end;
      }
      if (parse_end && *parse_end == '\0' && value > 0) {
        dimensions[count] = (NSUInteger)value;
      }
    }
    ++count;
    if (comma == std::string::npos) break;
    position = comma + 1;
  }
  *out_x = dimensions[0];
  *out_y = dimensions[1];
  *out_z = dimensions[2];
}

static NyblerResult nybler_metal_translate(
  NyblerShaderModule *module,
  const char *entry_point,
  const NyblerShaderBinding *bindings,
  size_t binding_count,
  NSString **out_source
) {
  *out_source = nil;
  if (!module || !entry_point || !*entry_point || !module->source ||
      module->source_size == 0 || module->format != NYBLER_SHADER_FORMAT_WGSL) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  uint8_t *code = NULL;
  size_t code_size = 0;
  char *error = NULL;
  NyblerResult result = nybler_tint_translate_msl(
    module->source, module->source_size, entry_point, bindings, binding_count,
    &code, &code_size, &error);
  if (error) {
    fprintf(stderr, "nybler metal Tint MSL: %s\n", error);
    free(error);
  }
  if (result != NYBLER_OK || !code || code_size == 0) {
    if (code) nybler_shader_code_release(code);
    return result == NYBLER_OK ? NYBLER_ERROR_UNSUPPORTED : result;
  }

  NSString *source = nybler_metal_string(code, code_size);
  nybler_shader_code_release(code);
  if (!source) return NYBLER_ERROR_OUT_OF_MEMORY;
  *out_source = source;
  return NYBLER_OK;
}

static MTLVertexDescriptor *nybler_metal_vertex_descriptor(
  NyblerRenderPipeline *pipeline
) {
  if (!pipeline || pipeline->vertex_attribute_count > 32) return nil;

  uint32_t stride = pipeline->vertex_stride;
  if (stride == 0) {
    for (size_t i = 0; i < pipeline->vertex_attribute_count; ++i) {
      const NyblerVertexAttribute *attribute = &pipeline->vertex_attributes[i];
      uint32_t components = nybler_metal_vertex_components(attribute->format);
      if (!components) return nil;
      uint64_t end = (uint64_t)attribute->offset + components * sizeof(float);
      if (end > stride) stride = (uint32_t)end;
    }
  }
  if (stride == 0) stride = 16;

  MTLVertexDescriptor *descriptor = [MTLVertexDescriptor vertexDescriptor];
  if (!descriptor) return nil;
  for (size_t i = 0; i < pipeline->vertex_attribute_count; ++i) {
    const NyblerVertexAttribute *attribute = &pipeline->vertex_attributes[i];
    MTLVertexFormat format = nybler_metal_vertex_format(attribute->format);
    if (format == MTLVertexFormatInvalid || attribute->shader_location >= 32) return nil;
    MTLVertexAttributeDescriptor *vertex_attribute =
      descriptor.attributes[attribute->shader_location];
    vertex_attribute.format = format;
    vertex_attribute.offset = (NSUInteger)attribute->offset;
    vertex_attribute.bufferIndex = 0;
  }
  descriptor.layouts[0].stride = (NSUInteger)stride;
  descriptor.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
  return descriptor;
}

NyblerResult nybler_metal_create_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
) {
  /* Every Obj-C pointer is declared before the first goto so control never
   * bypasses a non-trivial initialization. */
  NyblerShaderBinding *bindings = NULL;
  NSString *vertex_source = nil;
  NSString *fragment_source = nil;
  NSError *compile_error = nil;
  id<MTLLibrary> vertex_library = nil;
  id<MTLLibrary> fragment_library = nil;
  id<MTLFunction> vertex_function = nil;
  id<MTLFunction> fragment_function = nil;
  MTLVertexDescriptor *vertex_descriptor = nil;
  MTLRenderPipelineDescriptor *descriptor = nil;
  id<MTLRenderPipelineState> state = nil;
  NyblerMetalPipelineBox *box = nil;
  size_t binding_count = 0;
  NyblerResult result = NYBLER_OK;

  if (!pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerMetalContextImpl *context = nybler_metal_context(device ? device : pipeline->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (!pipeline->target_count || !pipeline->targets) return NYBLER_ERROR_UNSUPPORTED;

  MTLPixelFormat target_format = nybler_metal_pixel_format(pipeline->targets[0].format);
  if (target_format == MTLPixelFormatInvalid) return NYBLER_ERROR_UNSUPPORTED;

  const NyblerBindGroupLayout *layout = pipeline->layout;
  if (layout && layout->entry_count) {
    bindings = (NyblerShaderBinding *)calloc(
      layout->entry_count, sizeof(NyblerShaderBinding));
    if (!bindings) return NYBLER_ERROR_OUT_OF_MEMORY;
    binding_count = layout->entry_count;
    for (size_t i = 0; i < binding_count; ++i) {
      const NyblerBindGroupLayoutEntry *entry = &layout->entries[i];
      if (entry->binding == UINT32_MAX) {
        free(bindings);
        return NYBLER_ERROR_UNSUPPORTED;
      }
      bindings[i].group = 0;
      bindings[i].binding = entry->binding;
      bindings[i].slot = (uint32_t)nybler_metal_msl_slot(
        entry->binding, entry->binding_type);
      bindings[i].type = entry->binding_type;
    }
  }

  result = nybler_metal_translate(
    pipeline->vertex_module, pipeline->vertex_entry_point,
    bindings, binding_count, &vertex_source);
  if (result == NYBLER_OK) {
    result = nybler_metal_translate(
      pipeline->fragment_module, pipeline->fragment_entry_point,
      bindings, binding_count, &fragment_source);
  }
  free(bindings);
  if (result != NYBLER_OK) goto fail;

  vertex_library =
    [context.device newLibraryWithSource:vertex_source options:nil error:&compile_error];
  if (!vertex_library) {
    fprintf(stderr, "nybler metal vertex MSL: %s\n",
      [[compile_error localizedDescription] UTF8String]);
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }
  compile_error = nil;
  fragment_library =
    [context.device newLibraryWithSource:fragment_source options:nil error:&compile_error];
  if (!fragment_library) {
    fprintf(stderr, "nybler metal fragment MSL: %s\n",
      [[compile_error localizedDescription] UTF8String]);
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }

  vertex_function = [vertex_library
    newFunctionWithName:[NSString stringWithUTF8String:pipeline->vertex_entry_point]];
  fragment_function = [fragment_library
    newFunctionWithName:[NSString stringWithUTF8String:pipeline->fragment_entry_point]];
  if (!vertex_function || !fragment_function) {
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }

  vertex_descriptor = nybler_metal_vertex_descriptor(pipeline);
  if (!vertex_descriptor && pipeline->vertex_attribute_count) {
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }

  descriptor = [[MTLRenderPipelineDescriptor alloc] init];
  if (!descriptor) {
    result = NYBLER_ERROR_OUT_OF_MEMORY;
    goto fail;
  }
  descriptor.label = [NSString stringWithUTF8String:nybler_metal_label(pipeline->label)];
  descriptor.vertexFunction = vertex_function;
  descriptor.fragmentFunction = fragment_function;
  descriptor.vertexDescriptor = vertex_descriptor;
  descriptor.colorAttachments[0].pixelFormat = target_format;
  if (pipeline->targets[0].blend_enabled) {
    MTLRenderPipelineColorAttachmentDescriptor *attachment = descriptor.colorAttachments[0];
    attachment.blendingEnabled = YES;
    attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
    attachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
  }

  compile_error = nil;
  state = [context.device newRenderPipelineStateWithDescriptor:descriptor
                                                         error:&compile_error];
  if (!state) {
    fprintf(stderr, "nybler metal pipeline: %s\n",
      [[compile_error localizedDescription] UTF8String]);
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }

  box = [NyblerMetalPipelineBox alloc];
  if (!box) {
    result = NYBLER_ERROR_OUT_OF_MEMORY;
    goto fail;
  }
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(box);
    result = NYBLER_ERROR_OUT_OF_MEMORY;
    goto fail;
  }
  box.state = state;
  box.primitive = nybler_metal_primitive(pipeline->topology);
  pipeline->backend = NYBLER_RETAIN_TO_VOID(box);
  result = NYBLER_OK;

fail:
  NYBLER_OBJC_RELEASE(box);
  NYBLER_OBJC_RELEASE(state);
  NYBLER_OBJC_RELEASE(descriptor);
  NYBLER_OBJC_RELEASE(vertex_function);
  NYBLER_OBJC_RELEASE(fragment_function);
  NYBLER_OBJC_RELEASE(vertex_library);
  NYBLER_OBJC_RELEASE(fragment_library);
  NYBLER_OBJC_RELEASE(vertex_source);
  NYBLER_OBJC_RELEASE(fragment_source);
  return result;
}

void nybler_metal_destroy_pipeline(NyblerRenderPipeline *pipeline) {
  if (!pipeline || !pipeline->backend) return;
  NYBLER_RELEASE_VOID(pipeline->backend);
  pipeline->backend = NULL;
}

NyblerResult nybler_metal_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
) {
  NyblerShaderBinding *bindings = NULL;
  NSString *source = nil;
  NSError *compile_error = nil;
  id<MTLLibrary> library = nil;
  id<MTLFunction> function = nil;
  id<MTLComputePipelineState> state = nil;
  NyblerMetalComputePipelineBox *box = nil;
  NSUInteger threads_x = 1;
  NSUInteger threads_y = 1;
  NSUInteger threads_z = 1;
  size_t binding_count = 0;
  NyblerResult result = NYBLER_OK;

  if (!pipeline || !pipeline->module || !pipeline->entry_point) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  NyblerMetalContextImpl *context = nybler_metal_context(
    device ? device : pipeline->device);
  if (!context || !context.device) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  const NyblerBindGroupLayout *layout = pipeline->layout;
  if (layout && layout->entry_count) {
    bindings = (NyblerShaderBinding *)calloc(
      layout->entry_count, sizeof(NyblerShaderBinding));
    if (!bindings) return NYBLER_ERROR_OUT_OF_MEMORY;
    binding_count = layout->entry_count;
    for (size_t i = 0; i < binding_count; ++i) {
      const NyblerBindGroupLayoutEntry *entry = &layout->entries[i];
      if (entry->binding == UINT32_MAX) {
        free(bindings);
        return NYBLER_ERROR_UNSUPPORTED;
      }
      bindings[i].group = 0;
      bindings[i].binding = entry->binding;
      bindings[i].slot = (uint32_t)nybler_metal_msl_slot(
        entry->binding, entry->binding_type);
      bindings[i].type = entry->binding_type;
    }
  }

  result = nybler_metal_translate(
    pipeline->module, pipeline->entry_point, bindings, binding_count, &source);
  free(bindings);
  if (result != NYBLER_OK) goto fail;

  library = [context.device newLibraryWithSource:source
                                         options:nil
                                           error:&compile_error];
  if (!library) {
    fprintf(stderr, "nybler metal compute MSL: %s\n",
      [[compile_error localizedDescription] UTF8String]);
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }
  function = [library newFunctionWithName:
    [NSString stringWithUTF8String:pipeline->entry_point]];
  if (!function) {
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }
  compile_error = nil;
  state = [context.device newComputePipelineStateWithFunction:function
                                                       error:&compile_error];
  if (!state) {
    fprintf(stderr, "nybler metal compute pipeline: %s\n",
      [[compile_error localizedDescription] UTF8String]);
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }

  box = [NyblerMetalComputePipelineBox alloc];
  if (!box) {
    result = NYBLER_ERROR_OUT_OF_MEMORY;
    goto fail;
  }
  box = [box init];
  if (!box) {
    NYBLER_OBJC_RELEASE(box);
    result = NYBLER_ERROR_OUT_OF_MEMORY;
    goto fail;
  }
  box.state = state;
  nybler_metal_workgroup_size(pipeline->module, pipeline->entry_point,
    &threads_x, &threads_y, &threads_z);
  box.threads_x = threads_x;
  box.threads_y = threads_y;
  box.threads_z = threads_z;
  pipeline->backend = NYBLER_RETAIN_TO_VOID(box);
  result = NYBLER_OK;

fail:
  NYBLER_OBJC_RELEASE(box);
  NYBLER_OBJC_RELEASE(state);
  NYBLER_OBJC_RELEASE(function);
  NYBLER_OBJC_RELEASE(library);
  NYBLER_OBJC_RELEASE(source);
  return result;
}

void nybler_metal_destroy_compute_pipeline(NyblerComputePipeline *pipeline) {
  if (!pipeline || !pipeline->backend) return;
  NYBLER_RELEASE_VOID(pipeline->backend);
  pipeline->backend = NULL;
}

/* ---- Execution ----------------------------------------------------------- */

static void nybler_metal_bind_group(
  id<MTLRenderCommandEncoder> encoder,
  NyblerMetalGroupBox *group
) {
  if (!encoder || !group) return;
  for (NyblerMetalBoundResource *resource in group.resources) {
    NSUInteger index;
    uint32_t visibility = resource.visibility;
    /* A zero visibility means the layout did not constrain the binding. */
    int to_vertex = visibility == 0 || (visibility & NYBLER_SHADER_STAGE_VERTEX);
    int to_fragment = visibility == 0 || (visibility & NYBLER_SHADER_STAGE_FRAGMENT);

    switch (resource.type) {
      case NYBLER_BINDING_TYPE_UNIFORM_BUFFER:
      case NYBLER_BINDING_TYPE_STORAGE_BUFFER:
      case NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER:
        /* Metal render encoders expose stage-specific setBuffer methods; the
         * unprefixed setBuffer belongs to compute encoders only. */
        index = (NSUInteger)resource.binding + 1u;
        if (to_vertex) {
          [encoder setVertexBuffer:resource.buffer offset:resource.offset atIndex:index];
        }
        if (to_fragment) {
          [encoder setFragmentBuffer:resource.buffer offset:resource.offset atIndex:index];
        }
        break;
      case NYBLER_BINDING_TYPE_TEXTURE:
      case NYBLER_BINDING_TYPE_STORAGE_TEXTURE:
        index = (NSUInteger)resource.binding;
        if (to_vertex) [encoder setVertexTexture:resource.texture atIndex:index];
        if (to_fragment) [encoder setFragmentTexture:resource.texture atIndex:index];
        break;
      case NYBLER_BINDING_TYPE_SAMPLER:
      case NYBLER_BINDING_TYPE_COMPARISON_SAMPLER:
        index = (NSUInteger)resource.binding;
        if (to_vertex) [encoder setVertexSamplerState:resource.sampler atIndex:index];
        if (to_fragment) [encoder setFragmentSamplerState:resource.sampler atIndex:index];
        break;
      default:
        break;
    }
  }
}

static void nybler_metal_bind_compute_group(
  id<MTLComputeCommandEncoder> encoder,
  NyblerMetalGroupBox *group
) {
  if (!encoder || !group) return;
  for (NyblerMetalBoundResource *resource in group.resources) {
    uint32_t visibility = resource.visibility;
    int to_compute = visibility == 0 ||
      (visibility & NYBLER_SHADER_STAGE_COMPUTE);
    if (!to_compute) continue;

    NSUInteger index = (NSUInteger)resource.binding + 1u;
    switch (resource.type) {
      case NYBLER_BINDING_TYPE_UNIFORM_BUFFER:
      case NYBLER_BINDING_TYPE_STORAGE_BUFFER:
      case NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER:
        [encoder setBuffer:resource.buffer offset:resource.offset atIndex:index];
        break;
      case NYBLER_BINDING_TYPE_TEXTURE:
      case NYBLER_BINDING_TYPE_STORAGE_TEXTURE:
        index = (NSUInteger)resource.binding;
        [encoder setTexture:resource.texture atIndex:index];
        break;
      case NYBLER_BINDING_TYPE_SAMPLER:
      case NYBLER_BINDING_TYPE_COMPARISON_SAMPLER:
        index = (NSUInteger)resource.binding;
        [encoder setSamplerState:resource.sampler atIndex:index];
        break;
      default:
        break;
    }
  }
}

static NyblerResult nybler_metal_encode_buffer_copy(
  NyblerMetalContextImpl *context,
  id<MTLCommandBuffer> command_buffer,
  const NyblerCommand *command,
  NSMutableArray *pending
) {
  NyblerBuffer *source_buffer = command->data.copy_buffer_to_buffer.source;
  NyblerBuffer *destination_buffer =
    command->data.copy_buffer_to_buffer.destination;
  uint64_t source_offset = command->data.copy_buffer_to_buffer.source_offset;
  uint64_t destination_offset =
    command->data.copy_buffer_to_buffer.destination_offset;
  uint64_t size = command->data.copy_buffer_to_buffer.size;
  if (!source_buffer || !source_buffer->backend || !destination_buffer ||
      !destination_buffer->backend || !destination_buffer->data || size == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  NyblerMetalBufferBox *source_box = NYBLER_BORROW_FROM_VOID(
    NyblerMetalBufferBox *, source_buffer->backend);
  NyblerMetalBufferBox *destination_box = NYBLER_BORROW_FROM_VOID(
    NyblerMetalBufferBox *, destination_buffer->backend);
  id<MTLBuffer> source = source_box.buffer;
  id<MTLBuffer> destination = destination_box.buffer;
  if (!source || !destination) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (source_offset > source.length || size > source.length - source_offset ||
      destination_offset > destination.length ||
      size > destination.length - destination_offset) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (size > (uint64_t)NSUIntegerMax) return NYBLER_ERROR_INVALID_ARGUMENT;

  id<MTLBlitCommandEncoder> blit = [command_buffer blitCommandEncoder];
  if (!blit) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  [blit copyFromBuffer:source
          sourceOffset:(NSUInteger)source_offset
              toBuffer:destination
     destinationOffset:(NSUInteger)destination_offset
                  size:(NSUInteger)size];
  [blit endEncoding];

  NyblerMetalBufferCopyRecord *record = [NyblerMetalBufferCopyRecord alloc];
  if (!record) return NYBLER_ERROR_OUT_OF_MEMORY;
  record = [record init];
  if (!record) {
    NYBLER_OBJC_RELEASE(record);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  record.destination_gpu = destination;
  record.destination_cpu = destination_buffer->data + destination_offset;
  record.destination_offset = (NSUInteger)destination_offset;
  record.size = (NSUInteger)size;
  [pending addObject:record];
  NYBLER_OBJC_RELEASE(record);
  return NYBLER_OK;
}

static NyblerResult nybler_metal_encode_copy(
  NyblerMetalContextImpl *context,
  id<MTLCommandBuffer> command_buffer,
  const NyblerCommand *command,
  NSMutableArray *pending
) {
  const NyblerImageCopyTexture *source = &command->data.copy_texture_to_buffer.source;
  const NyblerImageCopyBuffer *destination = &command->data.copy_texture_to_buffer.destination;
  const NyblerExtent3D *size = &command->data.copy_texture_to_buffer.size;
  if (!source->texture || !source->texture->backend ||
      !destination->buffer || !destination->buffer->backend) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (size->width == 0 || size->height == 0 ||
      size->depth_or_array_layers == 0 ||
      nybler_metal_is_depth_format(source->texture->descriptor.format)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  NyblerMetalTextureBox *texture_box = NYBLER_BORROW_FROM_VOID(
    NyblerMetalTextureBox *, source->texture->backend);
  NyblerMetalBufferBox *buffer_box = NYBLER_BORROW_FROM_VOID(
    NyblerMetalBufferBox *, destination->buffer->backend);
  id<MTLTexture> texture = texture_box.texture;
  id<MTLBuffer> destination_gpu = buffer_box.buffer;
  if (!texture || !destination_gpu || !destination->buffer->data) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  if (source->mip_level >= texture.mipmapLevelCount ||
      (uint64_t)source->origin.z + size->depth_or_array_layers >
        texture.arrayLength) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  NSUInteger mip_width = (NSUInteger)nybler_metal_mip_size(
    source->texture->descriptor.size.width, source->mip_level);
  NSUInteger mip_height = (NSUInteger)nybler_metal_mip_size(
    source->texture->descriptor.size.height, source->mip_level);
  if ((uint64_t)source->origin.x + size->width > mip_width ||
      (uint64_t)source->origin.y + size->height > mip_height) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  uint32_t bpp = nybler_metal_bytes_per_pixel(source->texture->descriptor.format);
  if (!bpp) return NYBLER_ERROR_UNSUPPORTED;
  NSUInteger row_size = (NSUInteger)size->width * bpp;
  NSUInteger bytes_per_row = destination->bytes_per_row;
  NSUInteger rows_per_image = destination->rows_per_image
    ? (NSUInteger)destination->rows_per_image : (NSUInteger)size->height;
  if (bytes_per_row < row_size || rows_per_image < size->height) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  NSUInteger required =
    ((NSUInteger)size->depth_or_array_layers - 1) * rows_per_image * bytes_per_row +
    ((NSUInteger)size->height - 1) * bytes_per_row + row_size;
  if (destination->offset > destination->buffer->size ||
      (uint64_t)required > destination->buffer->size - destination->offset) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  NSUInteger metal_bytes_per_row = nybler_metal_align_row(bytes_per_row);
  NSUInteger metal_bytes_per_image = metal_bytes_per_row * size->height;
  NSUInteger temporary_length =
    metal_bytes_per_image * size->depth_or_array_layers;
  id<MTLBuffer> temporary = [context.device newBufferWithLength:temporary_length
                                                        options:MTLResourceStorageModeShared];
  if (!temporary) return NYBLER_ERROR_OUT_OF_MEMORY;

  id<MTLBlitCommandEncoder> blit = [command_buffer blitCommandEncoder];
  if (!blit) {
    NYBLER_OBJC_RELEASE(temporary);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  for (uint32_t slice = 0; slice < size->depth_or_array_layers; ++slice) {
    [blit copyFromTexture:texture
              sourceSlice:(NSUInteger)(source->origin.z + slice)
              sourceLevel:source->mip_level
             sourceOrigin:MTLOriginMake(source->origin.x, source->origin.y, 0)
               sourceSize:MTLSizeMake(size->width, size->height, 1)
                 toBuffer:temporary
          destinationOffset:(NSUInteger)slice * metal_bytes_per_image
     destinationBytesPerRow:metal_bytes_per_row
    destinationBytesPerImage:metal_bytes_per_image];
  }
  [blit endEncoding];

  NyblerMetalCopyRecord *record = [NyblerMetalCopyRecord alloc];
  if (!record) {
    NYBLER_OBJC_RELEASE(temporary);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  record = [record init];
  if (!record) {
    NYBLER_OBJC_RELEASE(temporary);
    NYBLER_OBJC_RELEASE(record);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  record.temporary = temporary;
  record.destination_gpu = destination_gpu;
  record.destination_cpu = destination->buffer->data + destination->offset;
  record.destination_offset = (NSUInteger)destination->offset;
  record.source_bytes_per_row = metal_bytes_per_row;
  record.destination_bytes_per_row = bytes_per_row;
  record.bytes_per_row = row_size;
  record.rows = size->height;
  record.slices = size->depth_or_array_layers;
  record.rows_per_image = rows_per_image;
  [pending addObject:record];

  NYBLER_OBJC_RELEASE(record);
  NYBLER_OBJC_RELEASE(temporary);
  return NYBLER_OK;
}

static void nybler_metal_discard_copies(NSMutableArray *pending) {
  [pending removeAllObjects];
}

static NyblerResult nybler_metal_compact_copies(NSMutableArray *pending) {
  for (id item in pending) {
    if ([item isKindOfClass:[NyblerMetalBufferCopyRecord class]]) {
      NyblerMetalBufferCopyRecord *record =
        (NyblerMetalBufferCopyRecord *)item;
      const uint8_t *source = (const uint8_t *)record.destination_gpu.contents;
      if (!source || !record.destination_cpu) {
        return NYBLER_ERROR_BACKEND_UNAVAILABLE;
      }
      memcpy(record.destination_cpu,
             source + record.destination_offset,
             record.size);
      continue;
    }

    NyblerMetalCopyRecord *record = (NyblerMetalCopyRecord *)item;
    const uint8_t *source = (const uint8_t *)record.temporary.contents;
    uint8_t *destination = record.destination_cpu;
    if (!source || !destination) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    for (NSUInteger slice = 0; slice < record.slices; ++slice) {
      for (NSUInteger row = 0; row < record.rows; ++row) {
        NSUInteger dst_row = slice * record.rows_per_image + row;
        memcpy(destination + dst_row * record.destination_bytes_per_row,
               source + (slice * record.rows + row) * record.source_bytes_per_row,
               record.bytes_per_row);
      }
    }
    NSUInteger compacted =
      (record.slices - 1) * record.rows_per_image * record.destination_bytes_per_row +
      (record.rows - 1) * record.destination_bytes_per_row + record.bytes_per_row;
    if (record.destination_gpu && record.destination_gpu.contents) {
      memcpy((uint8_t *)record.destination_gpu.contents + record.destination_offset,
             destination, compacted);
    }
  }
  [pending removeAllObjects];
  return NYBLER_OK;
}

NyblerResult nybler_metal_execute(
  NyblerDevice *device,
  size_t command_count,
  NyblerCommandBuffer *const *command_buffers
) {
  NyblerMetalContextImpl *context = nybler_metal_context(device);
  if (!context || !context.device || !context.queue || !context.pending_copies) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  if (command_count && !command_buffers) return NYBLER_ERROR_INVALID_ARGUMENT;

  id<MTLCommandBuffer> command_buffer = [context.queue commandBuffer];
  if (!command_buffer) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  id<MTLRenderCommandEncoder> encoder = nil;
  id<MTLComputeCommandEncoder> compute_encoder = nil;
  NyblerMetalPipelineBox *pipeline_box = nil;
  NyblerMetalComputePipelineBox *compute_pipeline_box = nil;
  NyblerMetalGroupBox *group_box = nil;
  NyblerMetalGroupBox *compute_group_box = nil;
  NyblerMetalBufferBox *vertex_box = nil;
  NSUInteger vertex_offset = 0;
  MTLPrimitiveType primitive = MTLPrimitiveTypeTriangle;
  id<MTLTexture> pass_texture = nil;
  MTLClearColor pass_clear = MTLClearColorMake(0.0, 0.0, 0.0, 0.0);
  MTLLoadAction pass_load = MTLLoadActionLoad;
  MTLStoreAction pass_store = MTLStoreActionStore;
  int pass_valid = 0;
  int pass_reopened = 0;
  int compute_pass_valid = 0;
  NyblerResult result = NYBLER_OK;

  auto end_encoder = [&encoder]() {
    if (encoder) {
      [encoder endEncoding];
      encoder = nil;
    }
  };

  auto end_compute_encoder = [&compute_encoder]() {
    if (compute_encoder) {
      [compute_encoder endEncoding];
      compute_encoder = nil;
    }
  };

  auto begin_encoder = [&](MTLLoadAction load) -> NyblerResult {
    if (!pass_texture) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    MTLRenderPassDescriptor *descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    if (!descriptor) return NYBLER_ERROR_OUT_OF_MEMORY;
    MTLRenderPassColorAttachmentDescriptor *attachment = descriptor.colorAttachments[0];
    attachment.texture = pass_texture;
    attachment.loadAction = load;
    attachment.storeAction = pass_store;
    attachment.clearColor = pass_clear;
    encoder = [command_buffer renderCommandEncoderWithDescriptor:descriptor];
    if (!encoder) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    MTLViewport viewport = {
      0.0, 0.0, (double)pass_texture.width, (double)pass_texture.height, 0.0, 1.0
    };
    [encoder setViewport:viewport];
    return NYBLER_OK;
  };

  auto ensure_encoder = [&]() -> NyblerResult {
    if (encoder) return NYBLER_OK;
    if (!pass_valid) return NYBLER_ERROR_UNSUPPORTED;
    NyblerResult status = begin_encoder(pass_reopened ? MTLLoadActionLoad : pass_load);
    if (status == NYBLER_OK) pass_reopened = 1;
    return status;
  };

  for (size_t buffer_index = 0; buffer_index < command_count && result == NYBLER_OK;
       ++buffer_index) {
    const NyblerCommandBuffer *commands = command_buffers[buffer_index];
    if (!commands) {
      result = NYBLER_ERROR_INVALID_ARGUMENT;
      break;
    }
    for (size_t i = 0; i < commands->command_count && result == NYBLER_OK; ++i) {
      const NyblerCommand *command = &commands->commands[i];
      switch (command->kind) {
        case NYBLER_COMMAND_BEGIN_RENDER_PASS: {
          if (command->data.render_pass.attachment_count != 1 ||
              !command->data.render_pass.attachments ||
              !command->data.render_pass.attachments[0].texture ||
              !command->data.render_pass.attachments[0].texture->backend) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          const NyblerRenderPassColorAttachment *attachment =
            &command->data.render_pass.attachments[0];
          NyblerMetalTextureBox *box = NYBLER_BORROW_FROM_VOID(
            NyblerMetalTextureBox *, attachment->texture->backend);
          end_compute_encoder();
          end_encoder();
          compute_pass_valid = 0;
          compute_pipeline_box = nil;
          compute_group_box = nil;
          pass_texture = box.texture;
          if (!pass_texture) {
            result = NYBLER_ERROR_BACKEND_UNAVAILABLE;
            break;
          }
          pass_clear = MTLClearColorMake(attachment->clear_value.r,
                                         attachment->clear_value.g,
                                         attachment->clear_value.b,
                                         attachment->clear_value.a);
          switch (attachment->load_op) {
            case NYBLER_LOAD_OP_CLEAR: pass_load = MTLLoadActionClear; break;
            case NYBLER_LOAD_OP_DONT_CARE: pass_load = MTLLoadActionDontCare; break;
            case NYBLER_LOAD_OP_LOAD:
            default: pass_load = MTLLoadActionLoad; break;
          }
          pass_store = attachment->store_op == NYBLER_STORE_OP_DISCARD
            ? MTLStoreActionDontCare
            : MTLStoreActionStore;
          pass_valid = 1;
          pass_reopened = 0;
          pipeline_box = nil;
          group_box = nil;
          vertex_box = nil;
          vertex_offset = 0;
          result = begin_encoder(pass_load);
          break;
        }

        case NYBLER_COMMAND_SET_PIPELINE: {
          NyblerRenderPipeline *pipeline = command->data.set_pipeline.pipeline;
          if (!pipeline || !pipeline->backend) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          pipeline_box = NYBLER_BORROW_FROM_VOID(
            NyblerMetalPipelineBox *, pipeline->backend);
          primitive = pipeline_box.primitive;
          break;
        }

        case NYBLER_COMMAND_SET_BIND_GROUP: {
          NyblerBindGroup *group = command->data.set_bind_group.group;
          if (!group || !group->backend) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          group_box = NYBLER_BORROW_FROM_VOID(NyblerMetalGroupBox *, group->backend);
          break;
        }

        case NYBLER_COMMAND_SET_VERTEX_BUFFER: {
          NyblerBuffer *buffer = command->data.set_vertex_buffer.buffer;
          if (!buffer || !buffer->backend) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          vertex_box = NYBLER_BORROW_FROM_VOID(NyblerMetalBufferBox *, buffer->backend);
          vertex_offset = (NSUInteger)command->data.set_vertex_buffer.offset;
          if (vertex_box.buffer &&
              vertex_offset > vertex_box.buffer.length) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
          }
          break;
        }

        case NYBLER_COMMAND_DRAW: {
          result = ensure_encoder();
          if (result != NYBLER_OK) break;
          if (!pipeline_box || !pipeline_box.state || !vertex_box || !vertex_box.buffer) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          [encoder setRenderPipelineState:pipeline_box.state];
          nybler_metal_bind_group(encoder, group_box);
          /* Vertex buffers use buffer index 0; WGSL buffer bindings start at 1. */
          [encoder setVertexBuffer:vertex_box.buffer offset:vertex_offset atIndex:0];
          [encoder drawPrimitives:primitive
                      vertexStart:command->data.draw.first_vertex
                      vertexCount:command->data.draw.vertex_count
                    instanceCount:command->data.draw.instance_count
                     baseInstance:command->data.draw.first_instance];
          break;
        }

        case NYBLER_COMMAND_BEGIN_COMPUTE_PASS:
          if (pass_valid || compute_pass_valid) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
            break;
          }
          end_encoder();
          compute_pass_valid = 1;
          compute_pipeline_box = nil;
          compute_group_box = nil;
          break;

        case NYBLER_COMMAND_SET_COMPUTE_PIPELINE: {
          NyblerComputePipeline *pipeline =
            command->data.set_compute_pipeline.pipeline;
          if (!pipeline || !pipeline->backend) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          compute_pipeline_box = NYBLER_BORROW_FROM_VOID(
            NyblerMetalComputePipelineBox *, pipeline->backend);
          break;
        }

        case NYBLER_COMMAND_SET_COMPUTE_BIND_GROUP: {
          NyblerBindGroup *group = command->data.set_compute_bind_group.group;
          if (command->data.set_compute_bind_group.index != 0) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
            break;
          }
          if (!group || !group->backend) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          compute_group_box = NYBLER_BORROW_FROM_VOID(
            NyblerMetalGroupBox *, group->backend);
          break;
        }

        case NYBLER_COMMAND_DISPATCH:
          if (!compute_pass_valid || !compute_pipeline_box ||
              !compute_pipeline_box.state) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
            break;
          }
          if (!compute_encoder) {
            compute_encoder = [command_buffer computeCommandEncoder];
            if (!compute_encoder) {
              result = NYBLER_ERROR_BACKEND_UNAVAILABLE;
              break;
            }
          }
          [compute_encoder setComputePipelineState:compute_pipeline_box.state];
          nybler_metal_bind_compute_group(compute_encoder, compute_group_box);
          [compute_encoder
            dispatchThreadgroups:MTLSizeMake(
              command->data.dispatch.workgroup_count_x,
              command->data.dispatch.workgroup_count_y,
              command->data.dispatch.workgroup_count_z)
            threadsPerThreadgroup:MTLSizeMake(
              compute_pipeline_box.threads_x,
              compute_pipeline_box.threads_y,
              compute_pipeline_box.threads_z)];
          break;

        case NYBLER_COMMAND_END_COMPUTE_PASS:
          if (!compute_pass_valid) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
            break;
          }
          end_compute_encoder();
          compute_pass_valid = 0;
          compute_pipeline_box = nil;
          compute_group_box = nil;
          break;

        case NYBLER_COMMAND_COPY_BUFFER_TO_BUFFER:
          end_compute_encoder();
          end_encoder();
          /* If a draw follows without a new pass, reopening must not clear. */
          pass_reopened = 1;
          result = nybler_metal_encode_buffer_copy(
            context, command_buffer, command, context.pending_copies);
          break;

        case NYBLER_COMMAND_COPY_TEXTURE_TO_BUFFER:
          end_compute_encoder();
          end_encoder();
          /* If a draw follows without a new pass, reopening must not clear. */
          pass_reopened = 1;
          result = nybler_metal_encode_copy(
            context, command_buffer, command, context.pending_copies);
          break;

        case NYBLER_COMMAND_GENERATE_MIPMAPS: {
          NyblerTexture *texture = command->data.generate_mipmaps.texture;
          if (!texture || !texture->backend) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
            break;
          }
          NyblerMetalTextureBox *box = NYBLER_BORROW_FROM_VOID(
            NyblerMetalTextureBox *, texture->backend);
          id<MTLTexture> mtl_texture = box.texture;
          if (!mtl_texture || mtl_texture.mipmapLevelCount < 2 ||
              mtl_texture.sampleCount != 1) {
            result = NYBLER_ERROR_UNSUPPORTED;
            break;
          }
          end_compute_encoder();
          end_encoder();
          pass_reopened = 1;
          id<MTLBlitCommandEncoder> blit = [command_buffer blitCommandEncoder];
          if (!blit) {
            result = NYBLER_ERROR_BACKEND_UNAVAILABLE;
            break;
          }
          [blit generateMipmapsForTexture:mtl_texture];
          [blit endEncoding];
          break;
        }

        case NYBLER_COMMAND_END_RENDER_PASS:
          if (compute_pass_valid) {
            result = NYBLER_ERROR_INVALID_ARGUMENT;
            break;
          }
          end_encoder();
          pass_valid = 0;
          pass_texture = nil;
          break;

        case NYBLER_COMMAND_WRITE_TIMESTAMP:
        case NYBLER_COMMAND_RESOLVE_QUERY_SET:
          result = NYBLER_ERROR_UNSUPPORTED;
          break;

        case NYBLER_COMMAND_NONE:
        default:
          break;
      }
    }
  }

  end_compute_encoder();
  end_encoder();
  if (result == NYBLER_OK) {
    [command_buffer commit];
    [command_buffer waitUntilCompleted];
    if (command_buffer.status == MTLCommandBufferStatusError) {
      fprintf(stderr, "nybler metal command buffer failed: %s\n",
        [[[command_buffer error] localizedDescription] UTF8String]);
      nybler_metal_discard_copies(context.pending_copies);
      result = NYBLER_ERROR_BACKEND_UNAVAILABLE;
    } else {
      result = nybler_metal_compact_copies(context.pending_copies);
    }
  } else {
    nybler_metal_discard_copies(context.pending_copies);
  }
  return result;
}
