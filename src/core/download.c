#include "http.h"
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
    return b->length >= 12 && !memcmp(b->data, "RIFF", 4) && !memcmp(b->data + 8, "WEBP", 4);
}

static tg_result save_one(tg_session *s, const tg_sticker *item, const char *dir,
                          size_t number, tg_summary *summary)
{
    const char *ext = item->media == TG_VIDEO ? "webm" : item->media == TG_ANIMATED ? "tgs" : "webp";
    tg_conflict policy = s->config->conflict;
    char path[4480];
    tg_buffer body = {0};
    tg_result result = {TG_FILE, "保存失败，请检查目录权限及可用空间。"};
    for (unsigned suffix = 0; suffix < 10000; ++suffix) {
        if (tg_cancelled(s)) break;
        if (suffix) snprintf(path, sizeof(path), "%s/%03zu_%u.%s", dir, number, suffix, ext);
        else snprintf(path, sizeof(path), "%s/%03zu.%s", dir, number, ext);
        save_result status = EXISTS;
        if (policy == TG_OVERWRITE || !tg_exists(path)) {
            if (!body.data) {
                tg_result fetched = tg_fetch(s, item->file_id, &body);
                if (fetched.code) return fetched;
                if (!matches(&body, item->media)) {
                    result = (tg_result){TG_API, "文件头与贴纸类型不匹配。"};
                    break;
                }
            }
            status = tg_save(path, body.data, body.length, policy == TG_OVERWRITE, &s->options);
        }
        if (status == SAVED) {
            ++summary->saved;
            result = (tg_result){TG_OK, "已保存"};
            break;
        }
        if (status == EXISTS && policy == TG_SKIP) {
            ++summary->skipped;
            result = (tg_result){TG_OK, "已跳过"};
            break;
        }
        if (status != EXISTS || policy != TG_RENAME) break;
    }
    free(body.data);
    if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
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
        if (s->options.progress) s->options.progress(s->options.context, i + 1, item);
        if (item.code) {
            result = item;
            if (item.code == TG_CANCELLED) goto done;
            ++summary->failed;
            /* 限流重试用尽后不能立刻用下一张贴纸绕过等待时间。 */
            if (item.code == TG_AUTH || item.code == TG_NETWORK || s->rate_limited) break;
        }
    }
    if (summary->failed && (summary->saved || summary->skipped)) {
        result = (tg_result){TG_PARTIAL, "部分贴纸未能保存。"};
    }
done:
    free(selected);
    return result;
}
