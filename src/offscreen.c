#include <string.h>

#include "offscreen.h"

#if defined(__APPLE__)
#import <Metal/Metal.h>

const char *offscreen_environment(Offscreen *o, int samples, sg_environment *environment)
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) return "no Metal device available";
    o->device = CFBridgingRetain(device);
    o->samples = samples;
    *environment = (sg_environment){
        .defaults = {.color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH_STENCIL,
                     .sample_count = samples},
        .metal.device = o->device,
    };
    return NULL;
}

static const char *create_readback(Offscreen *o)
{
    id<MTLDevice> device = (__bridge id<MTLDevice>)o->device;
    id<MTLBuffer> buffer = [device newBufferWithLength:(NSUInteger)o->width * o->height * 4
                                               options:MTLResourceStorageModeShared];
    if (!buffer) return "cannot create the readback buffer";
    o->buffer = CFBridgingRetain(buffer);
    return NULL;
}

const char *offscreen_read(Offscreen *o, uint8_t *pixels, int stride)
{
    sg_mtl_image_info info = sg_mtl_query_image_info(o->samples > 1 ? o->resolve : o->color);
    id<MTLTexture> texture = (__bridge id<MTLTexture>)info.tex[info.active_slot];
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)sg_mtl_command_queue();
    id<MTLBuffer> buffer = (__bridge id<MTLBuffer>)o->buffer;
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake((NSUInteger)o->width, (NSUInteger)o->height, 1) toBuffer:buffer
        destinationOffset:0 destinationBytesPerRow:(NSUInteger)o->width * 4
  destinationBytesPerImage:(NSUInteger)o->width * o->height * 4];
    [blit endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    if (commands.status != MTLCommandBufferStatusCompleted) return "reading the rendered frame failed";
    const uint8_t *source = buffer.contents;
    for (int y = 0; y < o->height; y++)
        memcpy(pixels + (size_t)y * stride, source + (size_t)y * o->width * 4, (size_t)o->width * 4);
    return NULL;
}

static void release_native(Offscreen *o)
{
    if (o->buffer) CFBridgingRelease(o->buffer);
    if (o->device) CFBridgingRelease(o->device);
}

#else

const char *offscreen_environment(Offscreen *o, int samples, sg_environment *environment)
{
    (void)o;
    (void)samples;
    (void)environment;
    return "sim video export is not supported on this platform yet";
}

static const char *create_readback(Offscreen *o)
{
    (void)o;
    return "sim video export is not supported on this platform yet";
}

const char *offscreen_read(Offscreen *o, uint8_t *pixels, int stride)
{
    (void)o;
    (void)pixels;
    (void)stride;
    return "sim video export is not supported on this platform yet";
}

static void release_native(Offscreen *o)
{
    (void)o;
}

#endif

const char *offscreen_targets(Offscreen *o, int width, int height)
{
    o->width = width;
    o->height = height;
    o->color = sg_make_image(&(sg_image_desc){.usage.color_attachment = true, .width = width, .height = height,
                                              .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = o->samples});
    o->depth = sg_make_image(&(sg_image_desc){.usage.depth_stencil_attachment = true, .width = width, .height = height,
                                              .pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL, .sample_count = o->samples});
    o->attachments.colors[0] = sg_make_view(&(sg_view_desc){.color_attachment.image = o->color});
    o->attachments.depth_stencil = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = o->depth});
    int valid = sg_query_image_state(o->color) == SG_RESOURCESTATE_VALID &&
                sg_query_image_state(o->depth) == SG_RESOURCESTATE_VALID;
    if (o->samples > 1) {
        o->resolve = sg_make_image(&(sg_image_desc){.usage.resolve_attachment = true, .width = width, .height = height,
                                                    .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1});
        o->attachments.resolves[0] = sg_make_view(&(sg_view_desc){.resolve_attachment.image = o->resolve});
        valid = valid && sg_query_image_state(o->resolve) == SG_RESOURCESTATE_VALID;
    }
    if (!valid) return "cannot create the render targets";
    return create_readback(o);
}

void offscreen_free(Offscreen *o)
{
    release_native(o);
    memset(o, 0, sizeof *o);
}
