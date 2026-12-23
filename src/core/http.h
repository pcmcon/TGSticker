#ifndef TG_HTTP_H
#define TG_HTTP_H

#include "tg_download.h"
#include <curl/curl.h>

struct tg_session {
    /* 单请求复用 easy 句柄。批量下载另用 multi 管理多个独立的 easy 句柄。 */
    CURL *handle;
    CURLM *multi;
    const struct tg_proxy_protocol *proxy; /* 仅手动模式使用静态协议表。 */
    long socks_auth; /* 会话建立时确定，重试和并发请求复用。 */
    const tg_config *config;
    tg_options options;
    bool rate_limited;
};

typedef struct {
    unsigned char *data;
    /* 依次为有效字节数、已分配空间和允许的最大正文长度，结束符只占用分配空间。 */
    size_t length, capacity, limit;
    bool too_large;
} tg_buffer;

typedef enum { PROBE, GET_ME, GET_SET, GET_FILE, GET_BYTES, GET_THUMBNAIL } request_kind;

bool tg_cancelled(const tg_session *session);
/* 每个槽对应一个原始编号。跳过项不设置 value，调用方释放每个 body。 */
typedef struct {
    const char *value;
    tg_buffer body;
    tg_result result;
    bool fatal; /* 标记触发整批中止的具体请求。 */
} tg_request;

/* 返回值表示是否中止整批。即使返回成功，也要逐项查看 requests[i].result。 */
tg_result tg_http_batch(tg_session *s, request_kind kind, tg_request *requests, size_t count);
tg_result tg_fetch_batch(tg_session *s, tg_request *requests, size_t count);
/* 成功时调用方接管 response->data，失败时由 HTTP 层回收。 */
tg_result tg_http(tg_session *session, request_kind kind, const char *value,
                  tg_buffer *response, tg_check_report *report);

#endif
