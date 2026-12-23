#include "convert.h"

#include <png.h>
#include <stdlib.h>
#include <string.h>
#include <webp/decode.h>

tg_result tg_webp_to_png(const unsigned char *data, size_t length, tg_bytes *png)
{
    *png = (tg_bytes){0};
    WebPBitstreamFeatures features;
    if (length < 12 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WEBP", 4) ||
        WebPGetFeatures(data, length, &features) != VP8_STATUS_OK) {
        return (tg_result){TG_FILE, "WebP 文件头无效。"};
    }
    if (features.has_animation) {
        return (tg_result){TG_UNAVAILABLE, "动态 WebP 需要动画组件。"};
    }
    /* 先限制单边和像素总量，再做乘法、分配和解码。 */
    int width = features.width;
    int height = features.height;
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
        width * height > 4 * 1024 * 1024) {
        return (tg_result){TG_FILE, "图片尺寸超过安全上限。"};
    }

    /* 直接传递非预乘 RGBA。预乘会让半透明边缘的 RGB 变暗。 */
    unsigned char *rgba = WebPDecodeRGBA(data, length, NULL, NULL);
    if (!rgba) return (tg_result){TG_FILE, "WebP 解码失败，数据可能已截断。"};

    tg_result result = tg_rgba_to_png(rgba, width, height, png);
    WebPFree(rgba);
    return result;
}

/* 借用调用者的非预乘 RGBA，像素内存仍归解码器或渲染调用方。 */
tg_result tg_rgba_to_png(const unsigned char *rgba, unsigned width, unsigned height, tg_bytes *png)
{
    png_image image = {0};
    image.version = PNG_IMAGE_VERSION;
    image.width = (png_uint_32)width;
    image.height = (png_uint_32)height;
    image.format = PNG_FORMAT_RGBA;
    /* 按编码上界预留空间，避免为了计算长度重复压缩。 */
    png_alloc_size_t capacity = PNG_IMAGE_PNG_SIZE_MAX(image);
    unsigned char *output = malloc(capacity);
    bool success = output && png_image_write_to_memory(&image, output, &capacity,
                                                        0, rgba, 0, NULL);
    png_image_free(&image);
    if (!success) {
        free(output);
        return (tg_result){TG_FILE, "无法生成 PNG。"};
    }
    png->data = output;
    /* libpng 通过指针改写 capacity。成功时它已从缓冲区容量变成实际编码字节数。 */
    png->length = capacity;
    return (tg_result){TG_OK, NULL};
}
