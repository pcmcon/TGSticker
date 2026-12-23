#include "../platform/process.h"
#include <cJSON.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { JSON_LIMIT = 4 * 1024 * 1024 };
typedef struct {
    unsigned width, height, frames, millifps;
} animation_info;

static const tg_result invalid = {TG_FILE, "TGS 文件损坏、含图片资源或超出动画限制。"};

static bool unpack(const tg_bytes *source, tg_bytes *json)
{
    if (!source->length || source->length > 256 * 1024) return false;
    json->data = malloc(JSON_LIMIT + 1);
    if (!json->data) return false;
    z_stream stream = {0};
    stream.next_in = source->data;
    stream.avail_in = (uInt)source->length;
    stream.next_out = json->data;
    stream.avail_out = JSON_LIMIT + 1;
    /* 加 16 让 zlib 识别 gzip 封装。即使初始化失败，外层 tg_tgs 也会释放 json->data。 */
    if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK) return false;
    int status = inflate(&stream, Z_FINISH);
    json->length = stream.total_out;
    bool ok = status == Z_STREAM_END && !stream.avail_in && json->length <= JSON_LIMIT;
    inflateEnd(&stream);
    if (!ok || memchr(json->data, 0, json->length)) return false;
    json->data[json->length] = 0;
    return true;
}

static double number(const cJSON *object, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsNumber(item) && isfinite(item->valuedouble) ? item->valuedouble : -1;
}

static bool inspect(const char *json, animation_info *info)
{
    /* 先限制嵌套深度，避免把深层数组交给递归 JSON 解析器。 */
    unsigned depth = 0, separators = 0;
    bool quoted = false;
    for (const char *p = json; *p; ++p) {
        if (quoted && *p == '\\' && p[1]) ++p;
        else if (*p == '"') quoted = !quoted;
        else if (!quoted && *p == ',' && ++separators > 250000) return false;
        else if (!quoted && (*p == '[' || *p == '{')) {
            if (++depth > 64) return false;
        } else if (!quoted && (*p == ']' || *p == '}')) {
            if (!depth) return false;
            --depth;
        }
    }
    cJSON *root = cJSON_ParseWithOpts(json, NULL, 1);
    if (!root) return false;
    double w = number(root, "w"), h = number(root, "h"), fps = number(root, "fr");
    double first = number(root, "ip"), end = number(root, "op");
    const cJSON *layers = cJSON_GetObjectItemCaseSensitive(root, "layers");
    const cJSON *assets = cJSON_GetObjectItemCaseSensitive(root, "assets");
    int count = cJSON_GetArraySize(layers);
    bool valid = w >= 1 && h >= 1 && w <= 1024 && h <= 1024 && w == floor(w) && h == floor(h)
        && fps >= 1 && fps <= 60 && first >= 0 && end <= 100000 && end > first
        && round(end) > round(first) && round(end) - round(first) <= 300
        && cJSON_IsArray(layers) && count && count <= 1024
        && (!assets || (cJSON_IsArray(assets) && cJSON_GetArraySize(assets) <= 256));
    const cJSON *asset;
    cJSON_ArrayForEach(asset, assets) {
        const cJSON *nested = cJSON_GetObjectItemCaseSensitive(asset, "layers");
        if (!cJSON_IsArray(nested) || cJSON_GetObjectItemCaseSensitive(asset, "p") ||
            cJSON_GetObjectItemCaseSensitive(asset, "u")) valid = false;
        count += cJSON_GetArraySize(nested);
        if (!valid || count > 1024) {
            valid = false;
            break;
        }
    }
    if (valid) {
        /* Lottie 的 op 是不包含在内的结束帧，避免在循环末尾重复一帧。 */
        *info = (animation_info){(unsigned)w, (unsigned)h, (unsigned)(round(end) - round(first)),
                                 (unsigned)round(fps * 1000)};
    }
    cJSON_Delete(root);
    return valid;
}

static tg_result convert(const tg_bytes *json, animation_info info, bool gif,
                         const tg_options *options, tg_bytes *output)
{
    unsigned first = gif || !options->frame ? 1 : options->frame;
    if (first > info.frames) return (tg_result){TG_FILE, "TGS 帧号越界。"};
    if (gif && options->fps && info.frames * options->fps * 1000u > 300 * info.millifps)
        return (tg_result){TG_FILE, "GIF 超过 300 帧，请降低帧率。"};
    unsigned width = info.width, height = info.height;
    if (options->size) {
        unsigned longest = width > height ? width : height;
        width = (width * options->size + longest / 2) / longest;
        height = (height * options->size + longest / 2) / longest;
        if (!width) width = 1;
        if (!height) height = 1;
    }
    char w[12], h[12], index[12], count[12];
    snprintf(w, sizeof(w), "%u", width);
    snprintf(h, sizeof(h), "%u", height);
    snprintf(index, sizeof(index), "%u", first);
    snprintf(count, sizeof(count), "%u", gif ? info.frames : 1);
    char *renderer[] = {"tg-render", w, h, index, count, NULL};
    if (!gif) {
        tg_bytes pixels = {0};
        /* 只提取一帧时不启动编码器。渲染器返回的是原始像素，随后由 libpng 编码。 */
        tg_result result = tg_run_media(renderer, NULL, json, options, &pixels);
        if (!result.code) {
            result = pixels.length == (size_t)width * height * 4
                ? tg_rgba_to_png(pixels.data, width, height, output) : invalid;
        }
        free(pixels.data);
        return result;
    }

    char dimensions[32], rate[24], timing[24] = "", filter[256];
    snprintf(dimensions, sizeof(dimensions), "%ux%u", width, height);
    snprintf(rate, sizeof(rate), "%u/1000", info.millifps);
    if (options->fps) snprintf(timing, sizeof(timing), "fps=%u,", options->fps);
    snprintf(filter, sizeof(filter), "[0:v:0]%sformat=rgba" TG_GIF_PALETTE "[out]", timing);
    char *encoder[] = {
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-protocol_whitelist", "pipe",
        "-f", "rawvideo", "-pixel_format", "rgba", "-video_size", dimensions, "-framerate", rate,
        "-i", "pipe:0", "-filter_complex_threads", "1", "-filter_complex", filter,
        "-map", "[out]", "-threads", "1", "-fps_mode", "passthrough", "-fs", "33554432",
        "-c:v", "gif", "-f", "gif", "-loop", "0", "pipe:1", NULL
    };
    tg_result result = tg_run_media(renderer, encoder, json, options, output);
    if (!result.code && !tg_complete_gif(output->data, output->length)) {
        free(output->data);
        *output = (tg_bytes){0};
        return (tg_result){TG_FILE, "TGS 转 GIF 输出不完整。"};
    }
    return result;
}

tg_result tg_tgs(const tg_bytes *source, bool gif, const tg_options *options, tg_bytes *output)
{
    if (options->size > 1024 || options->fps > 60 || options->frame > 300 ||
        (!gif && options->fps) || (gif && options->frame))
        return (tg_result){TG_INVALID, "TGS 动画参数无效。"};
    tg_bytes json = {0};
    animation_info info;
    tg_result result = invalid;
    if (unpack(source, &json) && inspect((const char *)json.data, &info))
        result = convert(&json, info, gif, options, output);
    free(json.data);
    return result;
}
