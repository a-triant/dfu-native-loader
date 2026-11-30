// DFU in-process ASTC encoder plugin.
//
// The managed cooker loads this shared library and keeps one context per
// worker. The API deliberately exposes only opaque handles and byte buffers;
// no C++ ABI crosses the P/Invoke boundary.
#include "astcenc.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

extern "C" {

struct DfuAstcContext {
    astcenc_context* context;
    astcenc_config config;
    uint32_t block;
};

void* dfu_astc_create(int block, int preset) {
    if (block != 6 && block != 8 && block != 12)
        return nullptr;
    float quality = preset == 0 ? 0.0f :
        preset == 10 ? 10.0f :
        preset == 60 ? 60.0f :
        preset == 98 ? 98.0f : -1.0f;
    if (quality < 0.0f)
        return nullptr;

    DfuAstcContext* wrapper = new (std::nothrow) DfuAstcContext();
    if (!wrapper)
        return nullptr;
    wrapper->block = (uint32_t)block;
    astcenc_error status = astcenc_config_init(
        ASTCENC_PRF_LDR, (unsigned)block, (unsigned)block, 1, quality, 0,
        &wrapper->config);
    if (status != ASTCENC_SUCCESS) {
        delete wrapper;
        return nullptr;
    }
    status = astcenc_context_alloc(&wrapper->config, 1, &wrapper->context, nullptr);
    if (status != ASTCENC_SUCCESS) {
        delete wrapper;
        return nullptr;
    }
    return wrapper;
}

int dfu_astc_encode(void* handle, const uint8_t* rgba, int width, int height,
    uint8_t* output, int output_capacity, int* output_length) {
    if (!handle || !rgba || !output || !output_length ||
        width <= 0 || height <= 0 || output_capacity < 0)
        return 1;
    DfuAstcContext* wrapper = static_cast<DfuAstcContext*>(handle);
    uint32_t blocks_x = ((uint32_t)width + wrapper->block - 1) / wrapper->block;
    uint32_t blocks_y = ((uint32_t)height + wrapper->block - 1) / wrapper->block;
    size_t needed = (size_t)blocks_x * blocks_y * 16;
    if (needed > (size_t)output_capacity)
        return 2;

    astcenc_image image;
    image.dim_x = (unsigned)width;
    image.dim_y = (unsigned)height;
    image.dim_z = 1;
    image.data_type = ASTCENC_TYPE_U8;
    void* slice = const_cast<uint8_t*>(rgba);
    image.data = &slice;
    const astcenc_swizzle swizzle = {
        ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    astcenc_error status = astcenc_compress_image(
        wrapper->context, &image, &swizzle, output, (size_t)output_capacity, 0);
    if (status != ASTCENC_SUCCESS)
        return 3;
    status = astcenc_compress_reset(wrapper->context);
    if (status != ASTCENC_SUCCESS)
        return 4;
    *output_length = (int)needed;
    return 0;
}

void dfu_astc_destroy(void* handle) {
    if (!handle)
        return;
    DfuAstcContext* wrapper = static_cast<DfuAstcContext*>(handle);
    if (wrapper->context)
        astcenc_context_free(wrapper->context);
    delete wrapper;
}

}  // extern "C"
