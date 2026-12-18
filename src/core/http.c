#include "http.h"
#include "../platform/files.h"

#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const tg_result success = {TG_OK, NULL};

bool tg_cancelled(const tg_session *s)
{
    return s->options.cancelled && s->options.cancelled(s->options.context);
}

static int progress(void *context, curl_off_t total, curl_off_t now,
                    curl_off_t upload, curl_off_t sent)
{
    (void)total;
    (void)now;
    (void)upload;
    (void)sent;
    return tg_cancelled(context);
}

static bool valid_proxy(const char *url)
{
    if (strncmp(url, "http://", 7) || strpbrk(url + 7, "/?#@\\ \r\n\t%")) return false;
    const char *colon = strrchr(url + 7, ':');
    if (!colon || colon == url + 7 || !colon[1]) return false;
    for (const char *p = colon + 1; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    unsigned long port = strtoul(colon + 1, NULL, 10);
    if (!port || port > 65535) return false;
    CURLU *parsed = curl_url();
    if (!parsed) return false;
    bool ok = curl_url_set(parsed, CURLUPART_URL, url, CURLU_DISALLOW_USER) == CURLUE_OK;
    curl_url_cleanup(parsed);
    return ok;
}

tg_result tg_open(tg_session **out, const tg_config *c, const tg_options *options)
{
    *out = NULL;
    const char *error = tg_config_validate(c);
    if (error) return (tg_result){TG_INVALID, error};
    if (c->concurrency != 1) return (tg_result){TG_UNAVAILABLE, "并发下载尚未实现。"};
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        return (tg_result){TG_INTERNAL, "无法初始化网络库。"};
    }
    if (c->mode == TG_MANUAL && !valid_proxy(c->proxy)) {
        curl_global_cleanup();
        return (tg_result){TG_INVALID, "仅支持 http://主机:端口 形式的手动代理。"};
    }
    tg_session *s = calloc(1, sizeof(*s));
    if (!s || !(s->handle = curl_easy_init())) {
        free(s);
        curl_global_cleanup();
        return (tg_result){TG_INTERNAL, "无法创建请求句柄。"};
    }
    s->config = c;
    s->options = *options;
    *out = s;
    return success;
}

void tg_close(tg_session *s)
{
    if (!s) return;
    curl_easy_cleanup(s->handle);
    free(s);
    curl_global_cleanup();
}

/* libcurl 分块回调。独立于 Content-Length 限制实际接收量，并留出 JSON 终止符。 */
static size_t receive(char *data, size_t size, size_t count, void *context)
{
    tg_buffer *b = context;
    if (size && count > (b->limit - b->length) / size) {
        b->too_large = true;
        return 0;
    }
    size_t bytes = size * count;
    size_t needed = b->length + bytes + 1;
    if (needed > b->capacity) {
        size_t capacity = needed * 2;
        if (capacity > b->limit + 1) capacity = b->limit + 1;
        unsigned char *larger = realloc(b->data, capacity);
        if (!larger) return 0;
        b->capacity = capacity;
        b->data = larger;
    }
    memcpy(b->data + b->length, data, bytes);
    b->length += bytes;
    b->data[b->length] = 0;
    return bytes;
}

/* reset 保留连接池。每次重新安装所有安全选项，任意设置失败就停止。 */
static bool configure(tg_session *s, const char *url, bool probe, tg_buffer *b)
{
    CURL *h = s->handle;
    const tg_config *c = s->config;
    curl_easy_reset(h);
#define SET(option, value) do { if (curl_easy_setopt(h, option, value) != CURLE_OK) return false; } while (0)
    SET(CURLOPT_URL, url);
    SET(CURLOPT_FOLLOWLOCATION, 0L);
    SET(CURLOPT_SSL_VERIFYHOST, 2L);
    SET(CURLOPT_SSL_VERIFYPEER, 1L);
    SET(CURLOPT_NOSIGNAL, 1L);
    SET(CURLOPT_CONNECTTIMEOUT, (long)c->connect_timeout);
    SET(CURLOPT_TIMEOUT, (long)c->timeout);
    SET(CURLOPT_CONNECT_ONLY, probe ? 1L : 0L);
    SET(CURLOPT_WRITEFUNCTION, receive);
    SET(CURLOPT_WRITEDATA, b);
    SET(CURLOPT_NOPROGRESS, 0L);
    SET(CURLOPT_XFERINFOFUNCTION, progress);
    SET(CURLOPT_XFERINFODATA, s);
    SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)b->limit);
#ifdef TG_LOCAL_TEST
    const char *ca = getenv("TG_TEST_CA");
    if (!ca) return false;
    SET(CURLOPT_CAINFO, ca);
#endif
    if (c->mode == TG_DIRECT) {
        SET(CURLOPT_PROXY, "");
    } else if (c->mode == TG_MANUAL) {
        SET(CURLOPT_PROXY, c->proxy);
        SET(CURLOPT_NOPROXY, "");
        SET(CURLOPT_HTTPPROXYTUNNEL, 1L);
        if (s->options.proxy_user) {
            SET(CURLOPT_PROXYUSERNAME, s->options.proxy_user);
            SET(CURLOPT_PROXYPASSWORD, s->options.proxy_password ? s->options.proxy_password : "");
            SET(CURLOPT_PROXYAUTH, (long)CURLAUTH_BASIC);
        }
    }
#undef SET
    return true;
}

static tg_result transport_error(CURLcode code, long tunnel, bool proxy, bool *retry)
{
    if (tunnel == 407) return (tg_result){TG_NETWORK, "代理认证失败 (407)。"};
    if (tunnel && tunnel != 200) {
        *retry = tunnel == 502 || tunnel == 503 || tunnel == 504;
        return (tg_result){TG_NETWORK, "代理 CONNECT 隧道失败。"};
    }
    switch (code) {
    case CURLE_OK: return success;
    case CURLE_ABORTED_BY_CALLBACK: return (tg_result){TG_CANCELLED, "已取消。"};
    case CURLE_COULDNT_RESOLVE_PROXY:
        *retry = true;
        return (tg_result){TG_NETWORK, "代理 DNS 解析失败。"};
    case CURLE_COULDNT_RESOLVE_HOST:
        *retry = true;
        return (tg_result){TG_NETWORK, "目标 DNS 解析失败。"};
    case CURLE_COULDNT_CONNECT:
        *retry = true;
        return (tg_result){TG_NETWORK, proxy ? "代理不可达。" : "无法连接目标。"};
    case CURLE_OPERATION_TIMEDOUT:
        *retry = true;
        return (tg_result){TG_NETWORK, "网络请求超时。"};
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CACERT_BADFILE:
        return (tg_result){TG_NETWORK, "TLS 握手或证书验证失败。"};
    case CURLE_FILESIZE_EXCEEDED: return (tg_result){TG_API, "响应超过大小限制。"};
    case CURLE_WRITE_ERROR: return (tg_result){TG_INTERNAL, "无法接收响应。"};
    case CURLE_SEND_ERROR:
    case CURLE_RECV_ERROR:
    case CURLE_PARTIAL_FILE:
    case CURLE_GOT_NOTHING:
        *retry = true;
        return (tg_result){TG_NETWORK, "连接中断或响应不完整。"};
    default: return (tg_result){TG_NETWORK, "网络传输失败。"};
    }
}

static tg_result transfer(tg_session *s, const char *url, bool probe, tg_buffer *b,
                          tg_check_report *report, bool *retry, unsigned *wait)
{
    if (!configure(s, url, probe, b)) return (tg_result){TG_INTERNAL, "请求选项设置失败。"};
    CURL *h = s->handle;
    CURLcode code = curl_easy_perform(h);
    long tunnel = 0, status = 0;
    curl_easy_getinfo(h, CURLINFO_HTTP_CONNECTCODE, &tunnel);
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    bool proxy = tunnel != 0 || s->config->mode == TG_MANUAL;
    bool known = proxy || s->config->mode == TG_DIRECT;
#if LIBCURL_VERSION_NUM >= 0x080700
    long used = 0;
    if (curl_easy_getinfo(h, CURLINFO_USED_PROXY, &used) == CURLE_OK) {
        known = true;
        proxy = proxy || used != 0;
    }
#endif
    if (report) {
        curl_off_t connect_time = 0;
        curl_easy_getinfo(h, CURLINFO_CONNECT_TIME_T, &connect_time);
        report->connected = connect_time > 0 || tunnel || code == CURLE_OK;
        report->proxy_known = known;
        report->used_proxy = proxy;
        report->tunnel = tunnel == 200;
        report->tls = code == CURLE_OK && (!tunnel || tunnel == 200);
    }
    if (b->too_large) code = CURLE_FILESIZE_EXCEEDED;
    tg_result result = transport_error(code, tunnel, proxy, retry);
    if (result.code || probe) return result;
    /* 一些 API 响应使用 HTTP 200 包装错误，同样遵守其中的限流指示。 */
    if (status == 200 && b->data && b->data[0] == '{' &&
        strstr((char *)b->data, "\"error_code\"")) {
        cJSON *root = cJSON_Parse((char *)b->data);
        const cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "error_code");
        if (cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root, "ok")) &&
            cJSON_IsNumber(error) && error->valueint >= 400 && error->valueint < 600) {
            status = error->valueint;
        }
        cJSON_Delete(root);
    }
    if (status == 200) return result;

    if (status == 401) return (tg_result){TG_AUTH, "Bot Token 无效。"};
    if (status == 407) return (tg_result){TG_NETWORK, "代理认证失败 (407)。"};
    if (status == 429) {
        s->rate_limited = true;
        cJSON *root = b->data ? cJSON_Parse((char *)b->data) : NULL;
        const cJSON *params = cJSON_GetObjectItemCaseSensitive(root, "parameters");
        const cJSON *after = cJSON_GetObjectItemCaseSensitive(params, "retry_after");
        /* 等待过长时直接报告限流，绝不提前重试。 */
        *retry = !after || (cJSON_IsNumber(after) && after->valuedouble == after->valueint &&
                             after->valueint >= 0 && after->valueint <= 300);
        if (*retry && after) *wait = (unsigned)after->valueint * 1000;
        cJSON_Delete(root);
        return (tg_result){TG_API, "Telegram 限流 (429)，请稍后重试。"};
    }
    *retry = status == 408 || status == 500 || status == 502 || status == 503 || status == 504;
    if (status == 400) return (tg_result){TG_API, "Telegram 请求无效，请检查包名或文件编号 (400)。"};
    if (status == 403) return (tg_result){TG_API, "Telegram 拒绝访问 (403)。"};
    if (status == 404) return (tg_result){TG_API, "Telegram 资源不存在 (404)。"};
    if (status >= 300 && status < 400) return (tg_result){TG_API, "已拒绝重定向。"};
    return (tg_result){TG_API, "Telegram 服务请求失败。"};
}

tg_result tg_http(tg_session *s, request_kind kind, const char *value,
                  tg_buffer *b, tg_check_report *report)
{
    const char *origin = "https://api.telegram.org";
#ifdef TG_LOCAL_TEST
    /* 仅测试目标编译这一段，测试端口只能指向本机。 */
    char local[64];
    const char *port = getenv("TG_TEST_PORT");
    if (!port || !*port || strlen(port) > 5 || strspn(port, "0123456789") != strlen(port))
        return (tg_result){TG_INTERNAL, "缺少测试端口。"};
    snprintf(local, sizeof(local), "https://127.0.0.1:%s", port);
    origin = local;
#endif
    const char *token = s->options.token;
    char url[2048];
    if (kind == PROBE) {
        snprintf(url, sizeof(url), "%s/", origin);
    } else {
        const char *alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
        if (!token || !*token) return (tg_result){TG_AUTH, "请设置 TG_BOT_TOKEN。"};
        if (strlen(token) > 256 || strspn(token, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-:") != strlen(token))
            return (tg_result){TG_AUTH, "Bot Token 格式无效。"};
        bool file = kind == GET_BYTES || kind == GET_THUMBNAIL;
        if (!file && strspn(value, alphabet) != strlen(value))
            return (tg_result){TG_API, "请求参数包含非法字符。"};
        const char *method = kind == GET_ME ? "getMe" : kind == GET_SET ?
            "getStickerSet?name=" : kind == GET_FILE ? "getFile?file_id=" : "";
        int n = snprintf(url, sizeof(url), "%s/%sbot%s/%s%s", origin,
                         file ? "file/" : "", token, method, value);
        if (n < 0 || (size_t)n >= sizeof(url)) return (tg_result){TG_API, "请求参数过长。"};
    }

    size_t limit_mb = kind == GET_BYTES ? 20u : kind == GET_THUMBNAIL ? 1u : 2u;
    *b = (tg_buffer){.limit = limit_mb * 1024u * 1024u};
    tg_result result = {TG_CANCELLED, "已取消。"};
    for (unsigned attempt = 0; !tg_cancelled(s); ++attempt) {
        bool retry = false;
        unsigned wait = 250u << (attempt < 4 ? attempt : 4);
        b->length = 0;
        if (b->data) b->data[0] = 0;
        s->rate_limited = false;
        result = transfer(s, url, kind == PROBE, b, report, &retry, &wait);
        if (!result.code) return success;
        if (!retry || attempt >= s->config->retries) break;
        while (wait && !tg_cancelled(s)) {
            unsigned slice = wait > 100 ? 100 : wait;
            tg_sleep_ms(slice);
            wait -= slice;
        }
    }
    free(b->data);
    b->data = NULL;
    if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
    return result;
}
