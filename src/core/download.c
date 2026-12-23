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

typedef struct {
    size_t number;
    const char *ext, *format;
    bool need_raw, need_encoded;
} output_plan;

/* 原件和转换结果分别判断。只缺其中一种时仍可能需要下载，但不能覆盖应当跳过的成品。 */
static tg_result plan_output(tg_session *s, const tg_sticker *item, const char *dir,
                             size_t number, output_plan *plan)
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
    *plan = (output_plan){number, ext, format, need_raw, need_encoded};
    return (tg_result){TG_OK, NULL};
}

/* body 按值传入只复制指针和长度等字段。原件由批次释放，这里只释放新编码的结果。 */
static tg_result save_one(tg_session *s, const tg_sticker *item, const char *dir,
                          const output_plan *plan, tg_buffer body, tg_summary *summary)
{
    const tg_config *config = s->config;
    const tg_options *options = &s->options;
    const char *ext = plan->ext, *format = plan->format;
    bool need_raw = plan->need_raw, need_encoded = plan->need_encoded;
    char base[4480];
    snprintf(base, sizeof(base), "%s/%03zu", dir, plan->number);
    bool saved_raw = false, saved_encoded = false;
    tg_bytes encoded = {0};
    tg_result result = {TG_OK, NULL};
    if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
    if (need_raw || need_encoded) {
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
    size_t width = s->config->concurrency;
    if (!width || width > TG_MAX_CONCURRENCY) {
        result = (tg_result){TG_INVALID, "并发数应为 1–8。"};
        goto done;
    }
    size_t next = 0;
    while (next < set->count) {
        /* 每槽最多一个 20 MiB 响应，批次至多 8 槽。转换期间没有在途请求。 */
        /* 两个数组按同一批次下标配对。贴纸原编号在 plan 中，不能用批次下标代替。 */
        output_plan plans[TG_MAX_CONCURRENCY];
        tg_request requests[TG_MAX_CONCURRENCY] = {0};
        size_t count = 0;
        while (next < set->count && count < width) {
            size_t i = next++;
            if (!selected[i]) continue;
            output_plan *plan = &plans[count];
            tg_request *r = &requests[count++];
            r->result = plan_output(s, &set->items[i], dir, i + 1, plan);
            if (r->result.code) {
                plan->number = i + 1;
            } else if (plan->need_raw || plan->need_encoded) {
                r->value = set->items[i].file_id;
            }
        }
        if (!count) break;
        tg_result stop = tg_fetch_batch(s, requests, count);
        for (size_t i = 0; i < count; ++i) {
            size_t number = plans[i].number;
            tg_result item = requests[i].result;
            if (stop.code) {
                /* 批次中止时未完成的响应不能当作文件提交。只报告触发中止的项。 */
                if (!requests[i].fatal) continue;
            } else if (!item.code) {
                item = save_one(s, &set->items[number - 1], dir, &plans[i],
                                requests[i].body, summary);
            }
            free(requests[i].body.data);
            requests[i].body.data = NULL;
            if (s->options.progress) s->options.progress(s->options.context, number, NULL, item);
            if (item.code) {
                result = item;
                if (item.code == TG_CANCELLED) stop = item;
                else ++summary->failed;
            }
            if (stop.code) break;
        }
        if (stop.code) {
            for (size_t i = 0; i < count; ++i) free(requests[i].body.data);
            result = stop;
            if (stop.code == TG_CANCELLED || stop.code == TG_INTERNAL) goto done;
            break;
        }
    }
    if (summary->failed && (summary->saved || summary->skipped)) {
        result = (tg_result){TG_PARTIAL, "部分贴纸未完成下载或转换。"};
    }
done:
    free(selected);
    return result;
}
