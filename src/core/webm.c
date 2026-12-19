#include "../platform/process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 按 GIF 块边界计数，不能直接搜索逗号，压缩数据内也可能有同一字节。 */
static bool complete_gif(const unsigned char *p, size_t size)
{
    if (size < 14 || memcmp(p, "GIF89a", 6)) return false;
    unsigned frames = 0;
    size_t i = 13;
    if (p[10] & 128) i += 6u << (p[10] & 7);
    while (i < size) {
        unsigned tag = p[i++];
        if (tag == 0x3b) return frames && i == size;
        if (tag == 0x21) ++i;
        else if (tag == 0x2c && size - i >= 9) {
            if (++frames > 300) return false;
            unsigned flags = p[i + 8];
            i += 10; /* 图像描述符和 LZW 最小码长 */
            if (flags & 128) i += 6u << (flags & 7);
        } else return false;
        while (i < size && p[i]) i += 1u + p[i];
        ++i;
    }
    return false;
}

tg_result tg_webm(const tg_bytes *source, bool gif, const tg_options *options, tg_bytes *output)
{
    if (source->length < 4 || memcmp(source->data, "\x1a\x45\xdf\xa3", 4))
        return (tg_result){TG_FILE, "WebM 文件头无效。"};
    if (options->size > 1024 || options->fps > 60 || options->frame > 300)
        return (tg_result){TG_INVALID, "动画参数超出范围。"};
    if (!gif && options->fps)
        return (tg_result){TG_INVALID, "PNG 提帧不能指定帧率。"};
    char scale[128] = "", timing[80] = "", filter[512];
    if (options->size)
        snprintf(scale, sizeof(scale), "scale=%u:%u:force_original_aspect_ratio=decrease,",
                 options->size, options->size);
    if (gif && options->fps) snprintf(timing, sizeof(timing), "fps=%u,", options->fps);
    if (!gif) snprintf(timing, sizeof(timing), "select=eq(n\\,%u),",
                       options->frame ? options->frame - 1 : 0);
    /* 每帧一张调色板，避免整段 RGBA 在 split 的另一支上排队。
       多编码一帧用于发现超限，拒绝把截断的动画当成成功。 */
    int n = snprintf(filter, sizeof(filter), "[0:v:0]%strim=end_frame=301,%sformat=rgba%s[out]",
        timing, scale, gif ? ",split[a][b];[a]palettegen=stats_mode=single:reserve_transparent=1[p];"
        "[b][p]paletteuse=new=1:alpha_threshold=128" : "");
    if (n < 0 || (size_t)n >= sizeof(filter)) return (tg_result){TG_INTERNAL, "滤镜参数过长。"};
    char *args[] = {
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-protocol_whitelist", "pipe",
        "-f", "matroska", "-threads", "2", "-max_pixels", "1048576", "-c:v", "libvpx-vp9",
        "-i", "pipe:0", "-filter_complex_threads", "1", "-filter_complex", filter,
        "-map", "[out]", "-threads", "1", "-frames:v", gif ? "301" : "1",
        "-fps_mode", "passthrough", "-fs", "33554432", "-c:v", gif ? "gif" : "png",
        "-f", gif ? "gif" : "image2pipe", gif ? "-loop" : "-pix_fmt", gif ? "0" : "rgba",
        "pipe:1", NULL
    };
    tg_result result = tg_run_ffmpeg(args, source, options, output);
    if (result.code) return result;
    bool valid = gif ? complete_gif(output->data, output->length) :
        output->length >= 20 && !memcmp(output->data, "\x89PNG\r\n\x1a\n", 8) &&
        !memcmp(output->data + output->length - 8, "IEND", 4);
    if (!valid) {
        free(output->data);
        *output = (tg_bytes){0};
        return (tg_result){TG_FILE, "转换结果不完整或 GIF 超过 300 帧。"};
    }
    return result;
}
