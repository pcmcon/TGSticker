#ifndef TG_DOWNLOAD_H
#define TG_DOWNLOAD_H

#include "tgsticker.h"

enum { TG_MAX_CONCURRENCY = 8 };

typedef enum { TG_AUTO, TG_MANUAL, TG_DIRECT } tg_proxy_mode;
typedef enum { TG_SKIP, TG_OVERWRITE, TG_RENAME } tg_conflict;
typedef enum { TG_STATIC, TG_ANIMATED, TG_VIDEO } tg_media;

typedef struct {
    tg_proxy_mode mode;
    char proxy[512];
    unsigned connect_timeout, timeout, retries, concurrency;
    char output[4096];
    tg_conflict conflict;
    bool keep_original;
    char static_format[16], animated_format[16];
} tg_config;

typedef enum {
    TG_OK = 0, TG_INTERNAL = 1, TG_INVALID = 2, TG_NETWORK = 3,
    TG_AUTH = 4, TG_API = 5, TG_FILE = 6, TG_PARTIAL = 7,
    TG_UNAVAILABLE = 8, TG_CANCELLED = 130
} tg_status;

typedef struct {
    tg_status code;
    const char *message; /* 固定文本，无须释放。 */
} tg_result;

typedef struct {
    char file_id[512];
    char thumbnail_id[512]; /* 可选。空字符串表示没有可用的预览。 */
    tg_media media;
    int width, height;
} tg_sticker;

typedef struct {
    tg_set_name name;
    char title[512];
    size_t count;
    tg_sticker *items; /* 由 tg_get_set 分配，使用完毕后调用 tg_free_set。 */
} tg_set;

typedef struct {
    bool connected, tunnel, tls, auth_attempted, authenticated;
    bool proxy_known, used_proxy;
    const char *proxy_protocol; /* 手动模式的固定协议名，不包含地址或凭据。 */
} tg_check_report;

typedef struct {
    size_t saved, skipped, failed;
    size_t retained; /* 未完成转换但已保留原件的项，计入 failed。 */
} tg_summary;

/* 以下指针仅在会话期间借用。进度回调在执行任务的线程上同步调用。 */
typedef struct {
    const char *token, *proxy_user, *proxy_password;
    const char *format; /* NULL 时下载原件，本地转换使用 auto。 */
    unsigned frame, size, fps; /* 动画专用，0 表示首帧、原尺寸、源时序。 */
    bool (*cancelled)(void *context);
    void (*progress)(void *context, size_t number, const char *filename, tg_result result);
    void *context;
} tg_options;

typedef struct tg_session tg_session;

const char *tg_config_load(tg_config *config, const char *path);
const char *tg_config_validate(const tg_config *config);
const char *tg_validate_formats(const tg_config *config);
bool tg_conflict_parse(const char *text, tg_conflict *value);

tg_result tg_open(tg_session **session, const tg_config *config, const tg_options *options);
void tg_close(tg_session *session);
tg_result tg_check(tg_session *session, tg_check_report *report);
tg_result tg_get_set(tg_session *session, const tg_set_name *name, tg_set *set);
void tg_free_set(tg_set *set);
/* 仅获取 Telegram 提供的缩略图，不用原件代替。成功后调用 tg_free_thumbnail。 */
typedef struct {
    unsigned char *data;
    size_t length;
} tg_thumbnail;
tg_result tg_get_thumbnail(tg_session *session, const tg_sticker *item, tg_thumbnail *out);
void tg_free_thumbnail(tg_thumbnail *image);
tg_result tg_download(tg_session *session, const tg_set *set, const char *selection,
                      tg_summary *summary);

/* 完全离线。output_dir 为 NULL 时保存在源文件旁边。 */
tg_result tg_convert(const char *input, const char *output_dir, const tg_config *config,
                     const tg_options *options, tg_summary *summary);

#endif
