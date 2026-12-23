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

struct tg_proxy_protocol {
    const char *prefix, *name;
    long type;
};

static const struct tg_proxy_protocol protocols[] = {
    {"http://", "HTTP", CURLPROXY_HTTP},
    {"https://", "HTTPS", CURLPROXY_HTTPS},
    {"socks5://", "SOCKS5", CURLPROXY_SOCKS5},
    {"socks5h://", "SOCKS5H", CURLPROXY_SOCKS5_HOSTNAME}
};

static bool valid_address(const char *url, const char *host)
{
    if (strpbrk(host, "/?#@\\ \r\n\t%")) return false;
    const char *colon = strrchr(host, ':');
    if (!colon || colon == host || !colon[1]) return false;
    for (const char *p = colon + 1; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    unsigned long port = strtoul(colon + 1, NULL, 10);
    if (!port || port > 65535) return false;
    CURLU *parsed = curl_url();
    if (!parsed) return false;
    /* SOCKS 是代理协议，不是可下载的 URL 协议。只对上表已匹配的前缀放宽检查。 */
    bool ok = curl_url_set(parsed, CURLUPART_URL, url,
                           CURLU_DISALLOW_USER | CURLU_NON_SUPPORT_SCHEME) == CURLUE_OK;
    curl_url_cleanup(parsed);
    return ok;
}

static bool is_socks(long type)
{
    return type == CURLPROXY_SOCKS5 || type == CURLPROXY_SOCKS5_HOSTNAME;
}

static tg_result select_proxy(tg_session *s)
{
    const char *url = s->config->proxy;
    for (size_t i = 0; i < sizeof(protocols) / sizeof(protocols[0]); ++i) {
        size_t n = strlen(protocols[i].prefix);
        if (strncmp(url, protocols[i].prefix, n)) continue;
        if (!valid_address(url, url + n))
            return (tg_result){TG_INVALID, "代理地址无效，请使用 协议://主机:端口。"};
        s->proxy = &protocols[i];
        break;
    }
    if (!s->proxy)
        return (tg_result){TG_INVALID, "手动代理支持 http://、https://、socks5:// 和 socks5h://。"};
    const curl_version_info_data *info = curl_version_info(CURLVERSION_NOW);
    if (s->proxy->type == CURLPROXY_HTTPS && (!info || !(info->features & CURL_VERSION_HTTPS_PROXY)))
        return (tg_result){TG_UNAVAILABLE, "当前 libcurl 不支持 HTTPS 代理。"};
    const char *user = s->options.proxy_user;
    const char *password = s->options.proxy_password;
    if (user && !*user) {
        user = NULL;
        s->options.proxy_user = NULL;
    }
    if (password && *password && !user)
        return (tg_result){TG_INVALID, "使用代理密码时请填写代理用户名。"};
    if (is_socks(s->proxy->type) && user) {
        if (strlen(user) > 255 || (password && strlen(password) > 255))
            return (tg_result){TG_INVALID, "SOCKS5 用户名和密码分别最多 255 字节。"};
        /* libcurl 8.23 起可要求代理必须认证，更早版本按标准协商。 */
        s->socks_auth = CURLAUTH_BASIC;
        if (info && info->version_num >= 0x081700) s->socks_auth |= (long)CURLAUTH_ONLY;
    }
    return success;
}

tg_result tg_open(tg_session **out, const tg_config *c, const tg_options *options)
{
    *out = NULL;
    const char *error = tg_config_validate(c);
    if (error) return (tg_result){TG_INVALID, error};
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        return (tg_result){TG_INTERNAL, "无法初始化网络库。"};
    }
    tg_session *s = calloc(1, sizeof(*s));
    if (!s || !(s->handle = curl_easy_init())) {
        free(s);
        curl_global_cleanup();
        return (tg_result){TG_INTERNAL, "无法创建请求句柄。"};
    }
    /* 只保存配置地址。选项虽按值复制，其中的字符串和回调上下文仍归调用方。 */
    s->config = c;
    s->options = *options;
    if (c->mode == TG_MANUAL) {
        tg_result result = select_proxy(s);
        if (result.code) {
            tg_close(s);
            return result;
        }
    }
    *out = s;
    return success;
}

void tg_close(tg_session *s)
{
    if (!s) return;
    if (s->multi) curl_multi_cleanup(s->multi);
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
        /* 先用临时指针接收结果。扩容失败时旧指针仍有效，统一清理路径还要用它。 */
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
static bool configure(tg_session *s, CURL *h, const char *url, bool probe, tg_buffer *b)
{
    const tg_config *c = s->config;
    curl_easy_reset(h);
/* SET 宏让每次设置都检查返回值。do ... while (0) 使展开后的代码像一条语句。 */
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
        /* 手动模式清空绕过列表，即使环境设置 NO_PROXY=*，也不能绕开指定代理。 */
        SET(CURLOPT_NOPROXY, "");
        SET(CURLOPT_PROXYTYPE, s->proxy->type);
        if (is_socks(s->proxy->type)) {
            /* 没有凭据时为零，只允许免认证，不协商系统 GSSAPI 凭据。 */
            SET(CURLOPT_SOCKS5_AUTH, s->socks_auth);
        } else {
            SET(CURLOPT_HTTPPROXYTUNNEL, 1L);
            if (s->proxy->type == CURLPROXY_HTTPS) {
                SET(CURLOPT_PROXY_SSL_VERIFYPEER, 1L);
                SET(CURLOPT_PROXY_SSL_VERIFYHOST, 2L);
#ifdef TG_LOCAL_TEST
                const char *proxy_ca = getenv("TG_TEST_PROXY_CA");
                SET(CURLOPT_PROXY_CAINFO, proxy_ca ? proxy_ca : ca);
#endif
            }
            if (s->options.proxy_user) SET(CURLOPT_PROXYAUTH, (long)CURLAUTH_BASIC);
        }
        if (s->options.proxy_user) {
            SET(CURLOPT_PROXYUSERNAME, s->options.proxy_user);
            SET(CURLOPT_PROXYPASSWORD, s->options.proxy_password ? s->options.proxy_password : "");
        }
    }
#undef SET
    return true;
}

#if LIBCURL_VERSION_NUM >= 0x074900
static tg_result socks_error(CURL *handle, bool *retry)
{
    long reason = 0;
    curl_easy_getinfo(handle, CURLINFO_PROXY_ERROR, &reason);
    switch (reason) {
    case CURLPX_NO_AUTH:
    case CURLPX_USER_REJECTED:
        return (tg_result){TG_NETWORK, "SOCKS5 代理认证失败，请检查用户名、密码和认证方式。"};
    case CURLPX_RESOLVE_HOST:
        *retry = true;
        return (tg_result){TG_NETWORK, "SOCKS5 目标 DNS 解析失败。"};
    case CURLPX_REPLY_HOST_UNREACHABLE:
    case CURLPX_REPLY_NETWORK_UNREACHABLE:
    case CURLPX_REPLY_CONNECTION_REFUSED:
        *retry = true;
        return (tg_result){TG_NETWORK, "SOCKS5 代理无法连接目标。"};
    default:
        return (tg_result){TG_NETWORK, "SOCKS5 代理握手或隧道建立失败。"};
    }
}
#endif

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

/* 串行和并发请求共用判定逻辑。传输完成只说明拿到了结果，还要检查隧道与 HTTP 状态。 */
static tg_result finish(tg_session *s, CURL *h, CURLcode code, bool probe, tg_buffer *b,
                          tg_check_report *report, bool *retry, unsigned *wait, bool *limited)
{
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
        report->proxy_protocol = s->proxy ? s->proxy->name : NULL;
        /* SOCKS 没有 HTTP CONNECT 状态码，目标 TLS 成功也能确认隧道可用。 */
        report->tunnel = tunnel == 200 || (proxy && !tunnel && code == CURLE_OK);
        report->tls = code == CURLE_OK && (!tunnel || tunnel == 200);
    }
    if (s->proxy && s->proxy->type == CURLPROXY_HTTPS && !tunnel &&
        (code == CURLE_SSL_CONNECT_ERROR || code == CURLE_PEER_FAILED_VERIFICATION ||
         code == CURLE_SSL_CACERT_BADFILE))
        return (tg_result){TG_NETWORK, "HTTPS 代理 TLS 握手或证书验证失败。"};
    if (b->too_large) code = CURLE_FILESIZE_EXCEEDED;
#if LIBCURL_VERSION_NUM >= 0x074900
    if (code == CURLE_PROXY) return socks_error(h, retry);
#endif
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
        *limited = true;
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

/* 只接受请求种类和对应参数，由这里固定目标主机。包含凭据的地址不得写入诊断信息。 */
static tg_result prepare(tg_session *s, CURL *handle, request_kind kind,
                         const char *value, tg_buffer *b)
{
    const char *origin = "https://api.telegram.org";
#ifdef TG_LOCAL_TEST
    /* 仅测试目标编译这一段，测试端口只能指向本机。 */
    char local[64];
    const char *port = getenv("TG_TEST_PORT");
    if (!port || !*port || strlen(port) > 5 || strspn(port, "0123456789") != strlen(port))
        return (tg_result){TG_INTERNAL, "缺少测试端口。"};
    const char *host = getenv("TG_TEST_LOCALHOST") ? "localhost" : "127.0.0.1";
    snprintf(local, sizeof(local), "https://%s:%s", host, port);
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
    if (!configure(s, handle, url, kind == PROBE, b))
        return (tg_result){TG_INTERNAL, "请求选项设置失败。"};
    return success;
}

static unsigned backoff(unsigned attempt)
{
    return 250u << (attempt < 4 ? attempt : 4);
}

static void delay(tg_session *s, unsigned wait)
{
    while (wait && !tg_cancelled(s)) {
        unsigned slice = wait > 100 ? 100 : wait;
        tg_sleep_ms(slice);
        wait -= slice;
    }
}

tg_result tg_http(tg_session *s, request_kind kind, const char *value,
                  tg_buffer *b, tg_check_report *report)
{
    for (unsigned attempt = 0; ; ++attempt) {
        if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
        tg_result result = prepare(s, s->handle, kind, value, b);
        if (result.code) return result;
        bool retry = false;
        unsigned wait = backoff(attempt);
        s->rate_limited = false;
        result = finish(s, s->handle, curl_easy_perform(s->handle), kind == PROBE,
                        b, report, &retry, &wait, &s->rate_limited);
        if (!result.code) return success;
        free(b->data);
        b->data = NULL;
        if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
        if (!retry || attempt >= s->config->retries) return result;
        delay(s, wait);
    }
}

typedef struct {
    CURL *handle;
    bool active, pending;
} transfer_slot;

static const tg_result multi_error = {TG_INTERNAL, "并发网络调度失败。"};

/* 每轮只加入首次请求或需要重试的槽。先处理完在途响应，再按最长等待时间
   统一重试，避免较晚返回的 429 被其他成功响应清除。 */
static tg_result run_round(tg_session *s, request_kind kind, tg_request *requests,
                           transfer_slot *slots, size_t count, unsigned attempt,
                           unsigned *wait, bool *again)
{
    for (size_t i = 0; i < count; ++i) {
        transfer_slot *slot = &slots[i];
        if (!slot->pending) continue;
        if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
        slot->pending = false;
        tg_request *r = &requests[i];
        free(r->body.data);
        r->body = (tg_buffer){0};
        r->result = prepare(s, slot->handle, kind, r->value, &r->body);
        if (r->result.code == TG_API) continue;
        if (r->result.code) {
            r->fatal = true;
            return r->result;
        }
        if (curl_multi_add_handle(s->multi, slot->handle) != CURLM_OK) return multi_error;
        slot->active = true;
    }

    int running;
    do {
        if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
        if (curl_multi_perform(s->multi, &running) != CURLM_OK) return multi_error;
        int left;
        CURLMsg *msg;
        while ((msg = curl_multi_info_read(s->multi, &left))) {
            if (msg->msg != CURLMSG_DONE) continue;
            size_t i = 0;
            /* 完成顺序可能与提交顺序不同。用句柄找回原槽，不能把第一个响应当作第一张贴纸。 */
            while (i < count && slots[i].handle != msg->easy_handle) ++i;
            if (i == count) return multi_error;
            tg_request *r = &requests[i];
            bool retry = false;
            unsigned pause = backoff(attempt);
            /* 移除句柄后 msg 失效，先读取结果。限流状态只属于本次响应。 */
            bool limited = false;
            r->result = finish(s, slots[i].handle, msg->data.result, false,
                               &r->body, NULL, &retry, &pause, &limited);
            if (curl_multi_remove_handle(s->multi, slots[i].handle) != CURLM_OK)
                return multi_error;
            slots[i].active = false;
            if (retry && attempt < s->config->retries) {
                slots[i].pending = true;
                *again = true;
                if (pause > *wait) *wait = pause;
            } else if (limited || (r->result.code && r->result.code != TG_API)) {
                s->rate_limited = limited;
                r->fatal = true;
                return r->result;
            }
        }
        if (running) {
#if LIBCURL_VERSION_NUM >= 0x074200
            /* 等待网络事件而非空转。限制单次等待时间，让安静的连接也有机会响应取消。 */
            if (curl_multi_poll(s->multi, NULL, 0, 100, NULL) != CURLM_OK) return multi_error;
#else
            int ready = 0;
            if (curl_multi_wait(s->multi, NULL, 0, 100, &ready) != CURLM_OK) return multi_error;
            if (!ready) tg_sleep_ms(10);
#endif
        }
    } while (running);
    return success;
}

tg_result tg_http_batch(tg_session *s, request_kind kind, tg_request *requests, size_t count)
{
    transfer_slot slots[TG_MAX_CONCURRENCY] = {0};
    if (count > TG_MAX_CONCURRENCY) return multi_error;
    if (tg_cancelled(s)) return (tg_result){TG_CANCELLED, "已取消。"};
    size_t first = 0;
    while (first < count && (!requests[first].value || requests[first].result.code)) ++first;
    if (first == count) return success;
    if (!s->multi) s->multi = curl_multi_init();
    if (!s->multi) return multi_error;
    tg_result result = multi_error;
    for (size_t i = 0; i < count; ++i) {
        if (!requests[i].value || requests[i].result.code) continue;
        slots[i].handle = curl_easy_init();
        if (!slots[i].handle) goto done;
        slots[i].pending = true;
    }
    for (unsigned attempt = 0; ; ++attempt) {
        unsigned wait = 0;
        bool again = false;
        result = run_round(s, kind, requests, slots, count, attempt, &wait, &again);
        if (result.code || !again) break;
        delay(s, wait);
    }
done:
    for (size_t i = 0; i < count; ++i) {
        /* 提前返回时可能还有在途请求。先从 multi 摘下句柄，再释放句柄本身。 */
        if (slots[i].active) curl_multi_remove_handle(s->multi, slots[i].handle);
        if (slots[i].handle) curl_easy_cleanup(slots[i].handle);
    }
    return result;
}
