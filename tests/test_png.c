#include "../src/core/convert.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 4x2 无损 WebP 的原始像素。低 alpha 时检查 RGB 可发现错误的预乘。
   每四个数依次是红、绿、蓝和透明度。不能用字符串比较，像素中允许出现零字节。 */
static const unsigned char expected[] = {
    0, 0, 0, 0,       246, 79, 29, 1,    18, 222, 123, 64,  231, 67, 199, 127,
    210, 85, 7, 128,  2, 76, 223, 192,   33, 48, 251, 254,  255, 255, 255, 255
};

static bool check_pixels(const tg_bytes *png)
{
    png_image image = {0};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, png->data, png->length)) return false;
    unsigned char pixels[sizeof(expected)];
    bool ok = image.width == 4 && image.height == 2 && image.format == PNG_FORMAT_RGBA &&
              png_image_finish_read(&image, NULL, pixels, 0, NULL) &&
              memcmp(pixels, expected, sizeof(expected)) == 0;
    png_image_free(&image);
    return ok;
}

int main(void)
{
    unsigned char data[256];
    FILE *file = fopen("alpha.webp", "rb");
    if (!file) return 1;
    size_t size = fread(data, 1, sizeof(data), file);
    fclose(file);
    tg_bytes png;
    tg_result result = tg_webp_to_png(data, size, &png);
    if (result.code != TG_OK) return 1;
    bool ok = check_pixels(&png);
    free(png.data);
    if (!ok) {
        fprintf(stderr, "PNG dimensions, RGB or alpha mismatch\n");
        return 1;
    }
    if (tg_webp_to_png(data, 24, &png).code != TG_FILE || png.data) return 1;

    /* VP8L 的两个 14 位尺寸字段全置 1，声称每边 16384 像素。 */
    data[21] = data[22] = data[23] = 0xff;
    data[24] = 0x1f;
    result = tg_webp_to_png(data, size, &png);
    if (result.code != TG_FILE || png.data || !strstr(result.message, "尺寸")) return 1;
    return 0;
}
