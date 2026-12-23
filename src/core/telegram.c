#include "http.h"

#include <cJSON.h>
#include <stdlib.h>
#include <string.h>

static const tg_result ok = {TG_OK, NULL};
static const tg_result malformed = {TG_API, "Telegram 返回的数据格式无效。"};

/* 解析后释放响应，分离出的 result 交给调用方。 */
static tg_result parse_api(tg_buffer body, cJSON **out)
{
    tg_result result = ok;
    char *text = (char *)body.data;
    cJSON *root = NULL;
    if (text && !memchr(text, 0, body.length) && !strstr(text, "\\u0000")) {
        root = cJSON_ParseWithOpts(text, NULL, true);
    }
    free(body.data);
    if (!root) return malformed;
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"))) {
        const cJSON *code = cJSON_GetObjectItemCaseSensitive(root, "error_code");
        result = cJSON_IsNumber(code) && code->valueint == 401
            ? (tg_result){TG_AUTH, "Bot Token 无效。"}
            : (tg_result){TG_API, "Telegram API 拒绝了请求。"};
    } else {
        /* 把 result 子树从根节点移出，删除根节点后调用方仍可使用它，最终须单独删除。 */
        *out = cJSON_DetachItemFromObjectCaseSensitive(root, "result");
        if (!cJSON_IsObject(*out)) {
            cJSON_Delete(*out);
            *out = NULL;
            result = malformed;
        }
    }
    cJSON_Delete(root);
    return result;
}

static tg_result api(tg_session *s, request_kind kind, const char *value, cJSON **out)
{
    tg_buffer body;
    tg_result result = tg_http(s, kind, value, &body, NULL);
    if (result.code) return result;
    return parse_api(body, out);
}

tg_result tg_check(tg_session *s, tg_check_report *report)
{
    *report = (tg_check_report){0};
    tg_buffer body;
    tg_result result = tg_http(s, PROBE, "", &body, report);
    if (result.code) return result;
    free(body.data);
    if (!s->options.token || !*s->options.token) return ok;
    report->auth_attempted = true;
    cJSON *user = NULL;
    result = api(s, GET_ME, "", &user);
    if (!result.code && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(user, "is_bot"))) {
        result = malformed;
    }
    report->authenticated = !result.code;
    cJSON_Delete(user);
    return result;
}

static bool read_sticker(const cJSON *obj, tg_sticker *item)
{
    const cJSON *width = cJSON_GetObjectItemCaseSensitive(obj, "width");
    const cJSON *height = cJSON_GetObjectItemCaseSensitive(obj, "height");
    const cJSON *animated = cJSON_GetObjectItemCaseSensitive(obj, "is_animated");
    const cJSON *video = cJSON_GetObjectItemCaseSensitive(obj, "is_video");
    const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj, "file_id"));
    if (!id || !*id || strlen(id) >= sizeof(item->file_id) ||
        !cJSON_IsNumber(width) || !cJSON_IsNumber(height) ||
        width->valueint <= 0 || height->valueint <= 0 ||
        width->valuedouble != width->valueint || height->valuedouble != height->valueint ||
        !cJSON_IsBool(animated) || !cJSON_IsBool(video) ||
        (cJSON_IsTrue(animated) && cJSON_IsTrue(video))) return false;
    strcpy(item->file_id, id);
    const cJSON *thumb = cJSON_GetObjectItemCaseSensitive(obj, "thumbnail");
    const char *preview = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(thumb, "file_id"));
    if (preview && strlen(preview) < sizeof(item->thumbnail_id)) {
        strcpy(item->thumbnail_id, preview);
    }
    item->width = width->valueint;
    item->height = height->valueint;
    item->media = cJSON_IsTrue(video) ? TG_VIDEO : cJSON_IsTrue(animated) ? TG_ANIMATED : TG_STATIC;
    return true;
}

void tg_free_set(tg_set *set)
{
    free(set->items);
    *set = (tg_set){0};
}

tg_result tg_get_set(tg_session *s, const tg_set_name *name, tg_set *set)
{
    *set = (tg_set){0};
    cJSON *root = NULL;
    tg_result result = api(s, GET_SET, name->name, &root);
    if (result.code) return result;
    const char *title = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "title"));
    const cJSON *stickers = cJSON_GetObjectItemCaseSensitive(root, "stickers");
    int count = cJSON_GetArraySize(stickers);
    result = malformed;
    if (!title || strlen(title) >= sizeof(set->title) || !cJSON_IsArray(stickers) ||
        count <= 0 || count > 4096) goto done;

    set->name = *name;
    strcpy(set->title, title);
    /* 终端标题不接受控制字符。 */
    for (char *p = set->title; *p; ++p) {
        if ((unsigned char)*p < 32 || *p == 127) *p = ' ';
    }
    /* 数组归 set 所有。逐项复制字段，避免留下指向临时 JSON 树的字符串指针。 */
    set->items = calloc((size_t)count, sizeof(*set->items));
    if (!set->items) {
        result = (tg_result){TG_INTERNAL, "无法分配贴纸列表。"};
        goto done;
    }
    const cJSON *item;
    cJSON_ArrayForEach(item, stickers) {
        if (!read_sticker(item, &set->items[set->count])) goto done;
        ++set->count;
    }
    result = ok;
done:
    cJSON_Delete(root);
    if (result.code) tg_free_set(set);
    return result;
}

/* 接受逐段组成的相对文件路径，拒绝转义、查询参数、空段及目录跳转。 */
static bool safe_remote_path(const char *path)
{
    if (!path || !*path || strlen(path) > 1024) return false;
    const char *allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
    while (*path) {
        size_t n = strspn(path, allowed);
        if (!n || *path == '.') return false;
        path += n;
        if (!*path) return true;
        if (*path++ != '/') return false;
    }
    return false;
}

static tg_result copy_path(cJSON *file, char path[1025])
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(file, "file_path"));
    if (!safe_remote_path(value)) return (tg_result){TG_API, "拒绝不安全的文件路径。"};
    memcpy(path, value, strlen(value) + 1);
    return ok;
}

static tg_result fetch_file(tg_session *s, const char *id, request_kind kind, tg_buffer *body)
{
    cJSON *file = NULL;
    tg_result result = api(s, GET_FILE, id, &file);
    if (result.code) return result;
    char path[1025];
    result = copy_path(file, path);
    cJSON_Delete(file);
    return result.code ? result : tg_http(s, kind, path, body, NULL);
}

tg_result tg_fetch_batch(tg_session *s, tg_request *requests, size_t count)
{
    char paths[TG_MAX_CONCURRENCY][1025];
    tg_result result = tg_http_batch(s, GET_FILE, requests, count);
    if (result.code) return result;
    for (size_t i = 0; i < count; ++i) {
        tg_request *r = &requests[i];
        if (!r->value || r->result.code) continue;
        cJSON *file = NULL;
        r->result = parse_api(r->body, &file);
        /* parse_api 已释放原缓冲区。清空槽，下一轮请求和出错清理都不会再次释放旧地址。 */
        r->body = (tg_buffer){0};
        if (!r->result.code) r->result = copy_path(file, paths[i]);
        cJSON_Delete(file);
        if (r->result.code == TG_AUTH) {
            r->fatal = true;
            return r->result;
        }
    }
    /* 路径只在同步请求期间借用。第二轮开始前已释放成功的 JSON 响应。 */
    for (size_t i = 0; i < count; ++i) {
        if (requests[i].value && !requests[i].result.code) requests[i].value = paths[i];
    }
    result = tg_http_batch(s, GET_BYTES, requests, count);
    for (size_t i = 0; i < count; ++i) requests[i].value = NULL;
    return result;
}

tg_result tg_get_thumbnail(tg_session *s, const tg_sticker *item, tg_thumbnail *out)
{
    *out = (tg_thumbnail){0};
    if (!*item->thumbnail_id) return (tg_result){TG_UNAVAILABLE, "无缩略图。"};
    if (s->rate_limited) return (tg_result){TG_API, "已暂停预览请求，请稍后再试。"};
    tg_buffer body = {0};
    tg_result result = fetch_file(s, item->thumbnail_id, GET_THUMBNAIL, &body);
    if (!result.code) {
        out->data = body.data;
        out->length = body.length;
    }
    return result;
}

void tg_free_thumbnail(tg_thumbnail *image)
{
    free(image->data);
    *image = (tg_thumbnail){0};
}
