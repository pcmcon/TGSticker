#ifndef TG_HTTP_H
#define TG_HTTP_H

#include "tg_download.h"
#include <curl/curl.h>

struct tg_session {
    CURL *handle;
    const struct tg_proxy_protocol *proxy; /* 仅手动模式使用静态协议表。 */
    long socks_auth; /* 会话建立时确定，重试和并发请求复用。 */
    const tg_config *config;
    tg_options options;
    bool rate_limited;
};

typedef struct {
    unsigned char *data;
    size_t length, capacity, limit;
    bool too_large;
} tg_buffer;

typedef enum { PROBE, GET_ME, GET_SET, GET_FILE, GET_BYTES, GET_THUMBNAIL } request_kind;

bool tg_cancelled(const tg_session *session);
tg_result tg_fetch(tg_session *session, const char *id, tg_buffer *body);
/* 成功时调用方接管 response->data，失败时由 HTTP 层回收。 */
tg_result tg_http(tg_session *session, request_kind kind, const char *value,
                  tg_buffer *response, tg_check_report *report);

#endif
