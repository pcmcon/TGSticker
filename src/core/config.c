#include "tg_download.h"
#include "../platform/files.h"

#include <cJSON.h>
#include <stdlib.h>
#include <string.h>

static bool copy_text(char *dest, size_t capacity, const cJSON *item)
{
    if (!cJSON_IsString(item) || strlen(item->valuestring) >= capacity) {
        return false;
    }
    strcpy(dest, item->valuestring);
    return true;
}

static bool number(unsigned *dest, const cJSON *item)
{
    if (!cJSON_IsNumber(item) || item->valueint < 0 || item->valuedouble != item->valueint) {
        return false;
    }
    *dest = (unsigned)item->valueint;
    return true;
}

bool tg_conflict_parse(const char *text, tg_conflict *value)
{
    if (strcmp(text, "skip") == 0) *value = TG_SKIP;
    else if (strcmp(text, "overwrite") == 0) *value = TG_OVERWRITE;
    else if (strcmp(text, "rename") == 0) *value = TG_RENAME;
    else return false;
    return true;
}

static bool network_field(tg_config *c, const cJSON *item)
{
    const char *key = item->string;
    if (strcmp(key, "proxy_mode") == 0 && cJSON_IsString(item)) {
        const char *mode = item->valuestring;
        if (strcmp(mode, "auto") == 0) c->mode = TG_AUTO;
        else if (strcmp(mode, "manual") == 0) c->mode = TG_MANUAL;
        else if (strcmp(mode, "direct") == 0) c->mode = TG_DIRECT;
        else return false;
        return true;
    }
    if (strcmp(key, "proxy_url") == 0) return copy_text(c->proxy, sizeof(c->proxy), item);
    if (strcmp(key, "connect_timeout") == 0) return number(&c->connect_timeout, item);
    if (strcmp(key, "transfer_timeout") == 0) return number(&c->timeout, item);
    if (strcmp(key, "retry_count") == 0) return number(&c->retries, item);
    if (strcmp(key, "concurrency") == 0) return number(&c->concurrency, item);
    return false;
}

static bool read_field(tg_config *c, const char *section, const cJSON *item)
{
    const char *key = item->string;
    if (strcmp(section, "network") == 0) return network_field(c, item);
    if (strcmp(section, "download") == 0) {
        if (strcmp(key, "output_dir") == 0) return copy_text(c->output, sizeof(c->output), item);
        if (strcmp(key, "on_conflict") == 0 && cJSON_IsString(item)) {
            return tg_conflict_parse(item->valuestring, &c->conflict);
        }
        if (strcmp(key, "keep_original") == 0 && cJSON_IsBool(item)) {
            c->keep_original = cJSON_IsTrue(item);
            return true;
        }
    }
    if (strcmp(section, "convert") == 0) {
        if (strcmp(key, "static_format") == 0) {
            return copy_text(c->static_format, sizeof(c->static_format), item);
        }
        if (strcmp(key, "animated_format") == 0) {
            return copy_text(c->animated_format, sizeof(c->animated_format), item);
        }
    }
    return false;
}

static bool parse_config(tg_config *c, const cJSON *root)
{
    if (!cJSON_IsObject(root)) return false;
    const cJSON *section, *item;
    cJSON_ArrayForEach(section, root) {
        const char *name = section->string;
        if (!cJSON_IsObject(section) || cJSON_GetObjectItemCaseSensitive(root, name) != section ||
            (strcmp(name, "network") && strcmp(name, "download") && strcmp(name, "convert"))) {
            return false;
        }
        cJSON_ArrayForEach(item, section) {
            /* 拒绝重复字段和拼写错误，避免误用默认代理模式。 */
            if (cJSON_GetObjectItemCaseSensitive(section, item->string) != item ||
                !read_field(c, name, item)) return false;
        }
    }
    return true;
}

const char *tg_config_load(tg_config *c, const char *path)
{
    *c = (tg_config){
        .connect_timeout = 10, .timeout = 60, .retries = 3, .concurrency = 1,
        .output = "./stickers", .keep_original = true,
        .static_format = "png", .animated_format = "gif"
    };
    if (!path) return NULL;

    FILE *file = tg_read_file(path);
    if (!file) return "无法打开配置文件。";
    /* 多读一个字节用于发现超限。未超限时，这个位置也足够补上字符串结束符。 */
    char data[65537];
    size_t length = fread(data, 1, sizeof(data), file);
    bool failed = ferror(file) || length == sizeof(data);
    fclose(file);
    if (failed) return "配置读取失败或文件超过 64 KiB。";
    data[length] = '\0';
    /* 拒绝原始及转义的零字节，避免 JSON 字符串交给 C 字符串函数后被提前截断。 */
    if (memchr(data, 0, length) || strstr(data, "\\u0000")) return "配置含有空字符。";
    cJSON *root = cJSON_ParseWithOpts(data, NULL, true);
    bool ok = parse_config(c, root);
    cJSON_Delete(root);
    return ok ? NULL : "配置文件的 JSON、字段或类型无效。";
}

/* CLI 显式参数覆盖配置以后再校验最终值。 */
const char *tg_config_validate(const tg_config *c)
{
    if (c->mode != TG_MANUAL && c->mode != TG_AUTO && c->mode != TG_DIRECT) {
        return "未知的代理模式。";
    }
    if (!c->connect_timeout || !c->timeout || c->connect_timeout > 86400 ||
        c->timeout > 86400 || c->retries > 10 || !c->concurrency || c->concurrency > TG_MAX_CONCURRENCY) {
        return "超时范围为 1–86400 秒，重试 0–10 次，并发数 1–8。";
    }
    if (!c->output[0]) return "输出目录不能为空。";
    if (c->mode == TG_MANUAL && !*c->proxy) return "手动模式需要代理地址。";
    if (strchr(c->proxy, '@')) return "代理地址不能包含凭据。";
    return tg_validate_formats(c);
}

const char *tg_validate_formats(const tg_config *c)
{
    if (strcmp(c->static_format, "png") && strcmp(c->static_format, "original")) {
        return "静态格式应为 png 或 original。";
    }
    if (strcmp(c->animated_format, "gif") && strcmp(c->animated_format, "png") &&
        strcmp(c->animated_format, "original")) {
        return "动画格式应为 gif、png 或 original。";
    }
    return NULL;
}
