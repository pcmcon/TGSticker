#include "http.h"
#include "convert.h"
#include "../platform/files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool reserved(const char *name)
{
    char upper[5] = {0};
    if (strlen(name) > 4) return false;
    for (size_t i = 0; i < sizeof(upper) - 1 && name[i]; ++i) {
        char c = name[i];
        upper[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
    }
    return !strcmp(upper, "CON") || !strcmp(upper, "NUL") || !strcmp(upper, "PRN") ||
           !strcmp(upper, "AUX") || ((!strncmp(upper, "COM", 3) || !strncmp(upper, "LPT", 3)) &&
                                     upper[3] >= '0' && upper[3] <= '9');
}

static bool matches(const tg_buffer *b, tg_media media)
{
    if (media == TG_VIDEO) return b->length >= 4 && !memcmp(b->data, "\x1a\x45\xdf\xa3", 4);
    if (media == TG_ANIMATED) return b->length >= 3 && !memcmp(b->data, "\x1f\x8b\x08", 3);
    if (b->length < 20 || memcmp(b->data, "RIFF", 4) || memcmp(b->data + 8, "WEBP", 4)) {
        return false;
    }
    /* RIFF 的小端长度不包含开头 8 字节，截断的响应不能作为完整原件保存。 */
    const unsigned char *p = b->data + 4;
    size_t declared = p[0] | ((size_t)p[1] << 8) | ((size_t)p[2] << 16) | ((size_t)p[3] << 24);
    return declared >= 12 && declared <= b->length - 8;
}

static tg_result save_one(tg_session *s, const tg_sticker *item, const char *dir,
                          size_t number, tg_summary *summary)
{
    const tg_config *config = s->config;
    const tg_options *options = &s->options;
    const char *ext = item->media == TG_VIDEO ? "webm" : item->media == TG_ANIMATED ? "tgs" : "webp";
    const char *format = tg_format(config, options->format ? options->format : "original", item->media);
    if (!format) return (tg_result){TG_INVALID, "输出格式无效。"};
    bool original = !strcmp(format, "original");
    bool keep = original || config->keep_original;
    char base[4480];
    snprintf(base, sizeof(base), "%s/%03zu", dir, number);

    bool need_raw = keep && !(config->conflict == TG_SKIP && tg_output_exists(base, ext));
    bool need_encoded = !original && !(config->conflict == TG_SKIP && tg_output_exists(base, format));
    bool saved_raw = false, saved_encoded = false;
    tg_buffer body = {0};
    tg_bytes encoded = {0};
    tg_result result = {TG_OK, NULL};
    if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
    if (need_raw || need_encoded) {
        result = tg_fetch(s, item->file_id, &body);
        if (result.code) return result;
        if (!matches(&body, item->media)) {
            result = (tg_result){TG_API, "文件头与贴纸类型不匹配。"};
            goto done;
        }
    }

    tg_bytes raw = {body.data, body.length};
    if (need_encoded) {
        result = tg_encode(item->media, format, &raw, options, &encoded);
        if (result.code == TG_CANCELLED) goto done;
        if (result.code) {
            /* 解码失败时尽量留存原件，但不能拿坏数据替换已有成品。 */
            tg_result backup = tg_write_output(base, ext, &raw, TG_SKIP, options, &saved_raw);
            if (backup.code) result = backup;
            else ++summary->retained;
            goto done;
        }
    }
    if (need_raw) {
        result = tg_write_output(base, ext, &raw, config->conflict, options, &saved_raw);
        if (result.code) goto done;
    }
    if (need_encoded) {
        result = tg_write_output(base, format, &encoded, config->conflict, options, &saved_encoded);
        if (result.code) goto done;
    }
    if (saved_raw || saved_encoded) {
        ++summary->saved;
        result.message = !saved_encoded ? "已保存原件" :
                         !strcmp(format, "gif") ? "已保存 GIF" : "已保存 PNG";
    } else {
        ++summary->skipped;
        result.message = "已跳过";
    }
done:
    free(encoded.data);
    free(body.data);
    return result;
}

tg_result tg_download(tg_session *s, const tg_set *set, const char *selection, tg_summary *summary)
{
    *summary = (tg_summary){0};
    bool *selected = calloc(set->count, sizeof(*selected));
    if (!selected) return (tg_result){TG_INTERNAL, "无法分配选择列表。"};
    tg_result result = {TG_INVALID, "编号超出贴纸包范围。"};
    if (!tg_parse_selection(selection, set->count, selected)) goto done;

    /* 目录只由经过白名单检查的短名称组成，不使用标题或远端路径。 */
    tg_set_name safe;
    if (!tg_parse_link(set->name.name, &safe)) {
        result = (tg_result){TG_INVALID, "贴纸包目录名无效。"};
        goto done;
    }
    char dir[4352];
    snprintf(dir, sizeof(dir), "%s/%s%s", s->config->output, reserved(safe.name) ? "_" : "", safe.name);
    if (!tg_make_directory(dir)) {
        result = (tg_result){TG_FILE, "无法创建安全的输出目录。"};
        goto done;
    }

    result = (tg_result){TG_OK, NULL};
    for (size_t i = 0; i < set->count; ++i) {
        if (!selected[i]) continue;
        tg_result item = save_one(s, &set->items[i], dir, i + 1, summary);
        if (s->options.progress) s->options.progress(s->options.context, i + 1, NULL, item);
        if (item.code) {
            result = item;
            if (item.code == TG_CANCELLED) goto done;
            ++summary->failed;
            /* 限流重试用尽后不能立刻用下一张贴纸绕过等待时间。 */
            if (item.code == TG_AUTH || item.code == TG_NETWORK || s->rate_limited) break;
        }
    }
    if (summary->failed && (summary->saved || summary->skipped)) {
        result = (tg_result){TG_PARTIAL, "部分贴纸未完成下载或转换。"};
    }
done:
    free(selected);
    return result;
}
