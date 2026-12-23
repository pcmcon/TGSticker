#include "convert.h"
#include "../platform/files.h"

#include <stdlib.h>
#include <string.h>

static const tg_result cancelled = {TG_CANCELLED, "已取消。"};
static const tg_result skipped = {TG_OK, "已跳过"};

static bool stopping(const tg_options *options)
{
    return options->cancelled && options->cancelled(options->context);
}

const char *tg_format(const tg_config *config, const char *request, tg_media type)
{
    const char *format = request;
    if (!strcmp(request, "auto"))
        format = type == TG_STATIC ? config->static_format : config->animated_format;
    /* 扩展名参与拼接路径，公共接口的调用者也只能使用固定格式。 */
    if (!strcmp(format, "original") || !strcmp(format, "png") || !strcmp(format, "gif"))
        return format;
    return NULL;
}

bool tg_output_exists(const char *base, const char *ext)
{
    char path[4608];
    int n = snprintf(path, sizeof(path), "%s.%s", base, ext);
    return n > 0 && (size_t)n < sizeof(path) && tg_path_kind(path) == PATH_REGULAR;
}

/* 下载和转换走相同的冲突策略。即使预检查后出现重名，也不会意外覆盖。 */
tg_result tg_write_output(const char *base, const char *ext, const tg_bytes *bytes,
                          tg_conflict policy, const tg_options *options, bool *written)
{
    /* 跳过也是成功，只有实际生成文件才置为 true。调用方据此区分 saved 和 skipped。 */
    *written = false;
    for (unsigned i = 0; i < 10000; ++i) {
        if (stopping(options)) return cancelled;
        char path[4608];
        int n = i ? snprintf(path, sizeof(path), "%s_%u.%s", base, i, ext)
                  : snprintf(path, sizeof(path), "%s.%s", base, ext);
        if (n < 0 || (size_t)n >= sizeof(path)) return (tg_result){TG_FILE, "输出路径过长。"};
        path_kind kind = tg_path_kind(path);
        if (kind != PATH_MISSING && policy == TG_RENAME) continue;
        if (kind == PATH_DIRECTORY || kind == PATH_OTHER) break;
        if (kind == PATH_REGULAR && policy == TG_SKIP) return skipped;
        save_result status = tg_save(path, bytes->data, bytes->length,
                                     policy == TG_OVERWRITE, options);
        if (status == SAVED) {
            *written = true;
            return (tg_result){TG_OK, "已保存"};
        }
        if (stopping(options)) return cancelled;
        if (status != EXISTS || policy == TG_OVERWRITE) break;
        if (policy == TG_SKIP && tg_path_kind(path) == PATH_REGULAR) return skipped;
        if (policy != TG_RENAME) break;
    }
    return (tg_result){TG_FILE, "保存失败，请检查目标路径、权限及可用空间。"};
}

tg_result tg_encode(tg_media type, const char *format, const tg_bytes *source,
                    const tg_options *options, tg_bytes *output)
{
    if (type == TG_STATIC && !strcmp(format, "png")) {
        if (options->frame > 1)
            return (tg_result){TG_FILE, "静态贴纸只有一帧。"};
        return tg_webp_to_png(source->data, source->length, output);
    }
#ifdef TG_ENABLE_TGS
    if (type == TG_ANIMATED && (!strcmp(format, "gif") || !strcmp(format, "png")))
        return tg_tgs(source, !strcmp(format, "gif"), options, output);
#endif
    if (type == TG_VIDEO && (!strcmp(format, "gif") || !strcmp(format, "png"))) {
#ifdef TG_ENABLE_ANIMATION
        return tg_webm(source, !strcmp(format, "gif"), options, output);
#else
        return (tg_result){TG_UNAVAILABLE, "本版本未启用 WebM 动画组件。"};
#endif
    }
    return (tg_result){TG_UNAVAILABLE, type == TG_ANIMATED ?
        "本版本未启用 TGS 动画组件。" : "静态贴纸仅支持 PNG 和原件。"};
}

static tg_result read_source(const char *path, tg_bytes *source)
{
    FILE *file = tg_read_file(path);
    if (!file) return (tg_result){TG_FILE, "无法打开源文件。"};
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) length = ftell(file);
    if (length <= 0 || length > 20 * 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return (tg_result){TG_FILE, "文件为空、不可读或超过 20 MiB。"};
    }
    /* 先排除 ftell 失败返回的负数，再转为无符号长度，避免把错误值当作巨大容量。 */
    source->length = (size_t)length;
    source->data = malloc(source->length);
    bool ok = source->data && fread(source->data, 1, source->length, file) == source->length;
    fclose(file);
    if (!ok) {
        free(source->data);
        return (tg_result){TG_FILE, "读取源文件失败。"};
    }
    return (tg_result){TG_OK, NULL};
}

typedef struct {
    const char *input_dir, *output_dir;
    const tg_config *config;
    const tg_options *options;
    tg_summary *summary;
    tg_result error;
} batch;

static tg_result convert_file(const batch *job, const char *path, const char *name,
                              tg_media type, bool *written)
{
    const tg_options *options = job->options;
    const char *format = tg_format(job->config, options->format ? options->format : "auto", type);
    if (!format) return (tg_result){TG_INVALID, "输出格式无效。"};
    if (!strcmp(format, "original")) return skipped;

    /* 只替换最后的扩展名。没有指定输出目录时沿用源文件所在目录。 */
    char base[4608];
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) return (tg_result){TG_FILE, "缺少文件名。"};
    int n = job->output_dir
        ? snprintf(base, sizeof(base), "%s/%.*s", job->output_dir, (int)(dot - name), name)
        : snprintf(base, sizeof(base), "%.*s", (int)(dot - path), path);
    if (n <= 0 || (size_t)n >= sizeof(base)) return (tg_result){TG_FILE, "输出路径过长。"};
    if (job->config->conflict == TG_SKIP && tg_output_exists(base, format)) return skipped;

    tg_bytes source, encoded = {0};
    tg_result result = read_source(path, &source);
    if (result.code) return result;
    result = tg_encode(type, format, &source, options, &encoded);
    free(source.data);
    if (result.code) return result;
    if (job->output_dir && !tg_make_directory(job->output_dir)) {
        result = (tg_result){TG_FILE, "无法创建输出目录。"};
    } else {
        result = tg_write_output(base, format, &encoded, job->config->conflict, options, written);
    }
    free(encoded.data);
    return result;
}

static bool detect_type(const char *name, tg_media *type)
{
    const char *dot = strrchr(name, '.');
    if (!dot || strlen(dot) > 5) return false;
    char ext[6] = {0};
    for (size_t i = 0; i < sizeof(ext) - 1 && dot[i]; ++i) {
        char c = dot[i];
        ext[i] = c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
    }
    if (!strcmp(ext, ".webp")) *type = TG_STATIC;
    else if (!strcmp(ext, ".tgs")) *type = TG_ANIMATED;
    else if (!strcmp(ext, ".webm")) *type = TG_VIDEO;
    else return false;
    return true;
}

static const char *filename(const char *path)
{
    const char *name = path;
    for (const char *p = path; *p; ++p) {
        if (*p == '/') name = p + 1;
#ifdef _WIN32
        if (*p == '\\') name = p + 1;
#endif
    }
    return name;
}

static bool visit(const char *entry, void *context)
{
    batch *job = context;
    if (stopping(job->options)) {
        job->error = cancelled;
        return false;
    }
    tg_media type;
    if (!detect_type(entry, &type)) return true;

    char path[4608];
    int n = job->input_dir ? snprintf(path, sizeof(path), "%s/%s", job->input_dir, entry)
                           : snprintf(path, sizeof(path), "%s", entry);
    bool written = false;
    tg_result result = {TG_FILE, "输入路径过长。"};
    if (n > 0 && (size_t)n < sizeof(path)) {
        result = convert_file(job, path, filename(path), type, &written);
    }

    tg_summary *sum = job->summary;
    if (result.code) {
        job->error = result;
        if (result.code == TG_CANCELLED) return false;
        ++sum->failed;
    } else if (written) ++sum->saved;
    else ++sum->skipped;
    if (job->options->progress) {
        job->options->progress(job->options->context, sum->saved + sum->failed + sum->skipped,
                               filename(entry), result);
    }
    return true;
}

tg_result tg_convert(const char *input, const char *output_dir, const tg_config *config,
                     const tg_options *options, tg_summary *summary)
{
    *summary = (tg_summary){0};
    /* 枚举是同步的。把本次转换所需状态集中放在栈上，visit 通过回调参数访问它。 */
    batch job = {.output_dir = output_dir, .config = config, .options = options, .summary = summary};
    path_kind kind = tg_path_kind(input);
    if (kind == PATH_DIRECTORY) {
        job.input_dir = input;
        if (!tg_visit_files(input, visit, &job)) return (tg_result){TG_FILE, "无法完整读取目录。"};
    } else if (kind == PATH_REGULAR) {
        visit(input, &job);
    } else {
        return (tg_result){TG_FILE, "输入路径不存在或不是普通文件或目录。"};
    }
    if (job.error.code == TG_CANCELLED) return cancelled;
    if (summary->saved || summary->skipped) {
        if (summary->failed) return (tg_result){TG_PARTIAL, "部分文件未完成转换。"};
        return (tg_result){TG_OK, NULL};
    }
    /* 逐文件回调已经报告了失败原因，保留退出码，避免 CLI 再次打印同一条错误。 */
    if (summary->failed) {
        if (options->progress) job.error.message = NULL;
        return job.error;
    }
    return (tg_result){TG_FILE, "未找到可处理的贴纸文件。"};
}
