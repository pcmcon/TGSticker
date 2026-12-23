#include "gui.h"

#include <string.h>
#include <webp/decode.h>

static bool safe_size(UINT width, UINT height)
{
    return width && height && width <= 1024 && height <= 1024;
}

/* 统一为预乘 BGRA 后再缩放。这里的白底仅供列表显示，不影响导出的 PNG。 */
static HBITMAP fit_image(IWICImagingFactory *factory, IWICBitmapSource *source)
{
    UINT width, height;
    if (FAILED(IWICBitmapSource_GetSize(source, &width, &height)) ||
        !safe_size(width, height)) return NULL;

    UINT longest = width > height ? width : height;
    UINT w = (width * PREVIEW_SIDE + longest - 1) / longest;
    UINT h = (height * PREVIEW_SIDE + longest - 1) / longest;
    IWICFormatConverter *converter = NULL;
    IWICBitmapScaler *scaler = NULL;
    HBITMAP bitmap = NULL;
    if (FAILED(IWICImagingFactory_CreateFormatConverter(factory, &converter))) goto done;
    if (FAILED(IWICFormatConverter_Initialize(converter, source, &GUID_WICPixelFormat32bppPBGRA,
               WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) goto done;
    if (FAILED(IWICImagingFactory_CreateBitmapScaler(factory, &scaler))) goto done;
    if (FAILED(IWICBitmapScaler_Initialize(scaler, (IWICBitmapSource *)converter, w, h,
                                          WICBitmapInterpolationModeFant))) goto done;
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = PREVIEW_SIDE;
    info.bmiHeader.biHeight = -PREVIEW_SIDE;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *pixels = NULL;
    bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (!bitmap) goto done;
    UINT stride = PREVIEW_SIDE * 4;
    UINT size = stride * PREVIEW_SIDE;
    UINT offset = (PREVIEW_SIDE - h) / 2 * stride + (PREVIEW_SIDE - w) / 2 * 4;
    memset(pixels, 255, size);
    if (FAILED(IWICBitmapScaler_CopyPixels(scaler, NULL, stride, size - offset,
                                           (BYTE *)pixels + offset))) {
        DeleteObject(bitmap);
        bitmap = NULL;
        goto done;
    }
    for (BYTE *pixel = pixels; pixel < (BYTE *)pixels + size; pixel += 4) {
        unsigned white = 255 - pixel[3];
        for (int channel = 0; channel < 3; ++channel) {
            unsigned value = pixel[channel] + white;
            pixel[channel] = (BYTE)(value > 255 ? 255 : value);
        }
        pixel[3] = 255;
    }
done:
    if (scaler) IWICBitmapScaler_Release(scaler);
    if (converter) IWICFormatConverter_Release(converter);
    return bitmap;
}

HBITMAP decode_preview(IWICImagingFactory *factory, const tg_thumbnail *thumbnail)
{
    BYTE *data = thumbnail->data;
    size_t length = thumbnail->length;
    if (!factory || length < 12 || length > 1024 * 1024) return NULL;
    HBITMAP bitmap = NULL;
    if (!memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4)) {
        WebPBitstreamFeatures f;
        if (WebPGetFeatures(data, length, &f) != VP8_STATUS_OK || f.has_animation ||
            !safe_size((UINT)f.width, (UINT)f.height)) return NULL;
        BYTE *pixels = WebPDecodeBGRA(data, length, NULL, NULL);
        if (!pixels) return NULL;
        IWICBitmap *source = NULL;
        if (SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(factory, f.width, f.height,
                      &GUID_WICPixelFormat32bppBGRA, f.width * 4, f.width * f.height * 4,
                      pixels, &source))) {
            bitmap = fit_image(factory, (IWICBitmapSource *)source);
            IWICBitmap_Release(source);
        }
        WebPFree(pixels);
    } else if (data[0] == 0xff && data[1] == 0xd8) {
        IWICStream *stream = NULL;
        IWICBitmapDecoder *decoder = NULL;
        IWICBitmapFrameDecode *frame = NULL;
        if (SUCCEEDED(IWICImagingFactory_CreateStream(factory, &stream)) &&
            SUCCEEDED(IWICStream_InitializeFromMemory(stream, data, (DWORD)length)) &&
            SUCCEEDED(IWICImagingFactory_CreateDecoder(factory, &GUID_ContainerFormatJpeg, NULL, &decoder)) &&
            SUCCEEDED(IWICBitmapDecoder_Initialize(decoder, (IStream *)stream, WICDecodeMetadataCacheOnDemand)) &&
            SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame))) {
            bitmap = fit_image(factory, (IWICBitmapSource *)frame);
        }
        /* 每一步都可能失败。按帧、解码器、流的逆序释放已取得的接口，再由调用方释放输入字节。 */
        if (frame) IWICBitmapFrameDecode_Release(frame);
        if (decoder) IWICBitmapDecoder_Release(decoder);
        if (stream) IWICStream_Release(stream);
    }
    return bitmap;
}
