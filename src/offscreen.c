#define COBJMACROS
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

#elif defined(_WIN32)
#include <d3d11.h>

const char *offscreen_environment(Offscreen *o, int samples, sg_environment *environment)
{
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *context = NULL;
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &device, NULL,
                                   &context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &device, NULL, &context);
    if (FAILED(hr)) return "no Direct3D 11 device available";
    o->device = device;
    o->context = context;
    o->samples = samples;
    *environment = (sg_environment){
        .defaults = {.color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH_STENCIL,
                     .sample_count = samples},
        .d3d11 = {.device = device, .device_context = context},
    };
    return NULL;
}

static const char *create_readback(Offscreen *o)
{
    D3D11_TEXTURE2D_DESC desc = {
        .Width = (UINT)o->width,
        .Height = (UINT)o->height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_STAGING,
        .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
    };
    ID3D11Texture2D *staging = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D((ID3D11Device *)o->device, &desc, NULL, &staging)))
        return "cannot create the readback texture";
    o->buffer = staging;
    return NULL;
}

const char *offscreen_read(Offscreen *o, uint8_t *pixels, int stride)
{
    ID3D11DeviceContext *context = (ID3D11DeviceContext *)o->context;
    ID3D11Resource *staging = (ID3D11Resource *)o->buffer;
    sg_d3d11_image_info info = sg_d3d11_query_image_info(o->samples > 1 ? o->resolve : o->color);
    ID3D11DeviceContext_CopyResource(context, staging, (ID3D11Resource *)info.res);
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(context, staging, 0, D3D11_MAP_READ, 0, &mapped)))
        return "reading the rendered frame failed";
    for (int y = 0; y < o->height; y++)
        memcpy(pixels + (size_t)y * stride, (const uint8_t *)mapped.pData + (size_t)y * mapped.RowPitch,
               (size_t)o->width * 4);
    ID3D11DeviceContext_Unmap(context, staging, 0);
    return NULL;
}

static void release_native(Offscreen *o)
{
    if (o->buffer) ID3D11Texture2D_Release((ID3D11Texture2D *)o->buffer);
    if (o->context) ID3D11DeviceContext_Release((ID3D11DeviceContext *)o->context);
    if (o->device) ID3D11Device_Release((ID3D11Device *)o->device);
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
