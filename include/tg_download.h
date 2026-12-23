#ifndef TG_DOWNLOAD_H
#define TG_DOWNLOAD_H

#include "tgsticker.h"

/** 每批最多处理的贴纸数。增大它也会增加同时驻留内存的原件数量。 */
enum { TG_MAX_CONCURRENCY = 8 };

/** 自动模式遵循代理环境变量，手动模式强制使用指定代理，直连模式忽略环境代理。 */
typedef enum { TG_AUTO, TG_MANUAL, TG_DIRECT } tg_proxy_mode;
/** 目标已存在时依次表示跳过、替换、另取文件名。 */
typedef enum { TG_SKIP, TG_OVERWRITE, TG_RENAME } tg_conflict;
/** Telegram 原件类型，分别对应 WebP、TGS、WebM。输出格式由请求另行指定。 */
typedef enum { TG_STATIC, TG_ANIMATED, TG_VIDEO } tg_media;

/** CLI 和 GUI 共用的最终配置。超时单位为秒，路径和代理地址直接存放在结构体内。 */
typedef struct {
    tg_proxy_mode mode;
    char proxy[512];
    unsigned connect_timeout, timeout, retries, concurrency;
    char output[4096];
    tg_conflict conflict;
    bool keep_original;
    char static_format[16], animated_format[16];
} tg_config;

/** 核心状态值也用作 CLI 退出码。部分失败和主动取消需要单独处理。 */
typedef enum {
    TG_OK = 0, TG_INTERNAL = 1, TG_INVALID = 2, TG_NETWORK = 3,
    TG_AUTH = 4, TG_API = 5, TG_FILE = 6, TG_PARTIAL = 7,
    TG_UNAVAILABLE = 8, TG_CANCELLED = 130
} tg_status;

/** 用 code 判断成败。message 可以为 NULL，例如错误已经通过进度回调报告。 */
typedef struct {
    tg_status code;
    const char *message; /* 固定文本，无须释放。 */
} tg_result;

/** 单张贴纸的元数据。文件标识用于向 Telegram 查询路径，不是本地文件名。 */
typedef struct {
    char file_id[512];
    char thumbnail_id[512]; /* 可选。空字符串表示没有可用的预览。 */
    tg_media media;
    int width, height;
} tg_sticker;

/** 贴纸包拥有 items 数组。直接复制结构体只会复制指针，不会复制数组。 */
typedef struct {
    tg_set_name name;
    char title[512];
    size_t count;
    tg_sticker *items; /* 由 tg_get_set 分配，使用完毕后调用 tg_free_set。 */
} tg_set;

/** 连接诊断。先看 proxy_known 和 auth_attempted，再解释代理与认证结果。 */
typedef struct {
    bool connected, tunnel, tls, auth_attempted, authenticated;
    bool proxy_known, used_proxy;
    const char *proxy_protocol; /* 手动模式的固定协议名，不包含地址或凭据。 */
} tg_check_report;

/** 按贴纸或输入文件计数。一张贴纸同时保存原件和转换结果也只算一次。 */
typedef struct {
    size_t saved, skipped, failed;
    size_t retained; /* 未完成转换但已保留原件的项，计入 failed。 */
} tg_summary;

/** 会话复制选项，但只借用字符串和 context。离线调用时也须保证它们在调用结束前有效。
 * cancelled 返回 true 请求取消。progress 在任务线程同步执行，文件名仅供回调期间读取。
 * 下载时 number 是贴纸原编号，filename 为 NULL。离线时 number 是已处理项数。
 */
typedef struct {
    const char *token, *proxy_user, *proxy_password;
    const char *format; /* NULL 时下载原件，本地转换使用 auto。 */
    unsigned frame, size, fps; /* 动画专用，0 表示首帧、原尺寸、源时序。 */
    bool (*cancelled)(void *context);
    void (*progress)(void *context, size_t number, const char *filename, tg_result result);
    void *context;
} tg_options;

/** 不透明会话。调用方只保存指针，内部网络句柄由核心库管理。 */
typedef struct tg_session tg_session;

/** 先写入默认值，path 非 NULL 时再读取 JSON。成功返回 NULL，失败返回静态诊断文本。 */
const char *tg_config_load(tg_config *config, const char *path);
/** 合并显式选项后校验最终配置。返回 NULL 表示有效，否则返回静态诊断文本。 */
const char *tg_config_validate(const tg_config *config);
/** 仅校验自动转换的格式设置。成功返回 NULL，失败返回静态诊断文本。 */
const char *tg_validate_formats(const tg_config *config);
/** 识别冲突策略并写入 *value，无法识别时返回 false。 */
bool tg_conflict_parse(const char *text, tg_conflict *value);

/** 创建会话并通过 *session 交还调用方，失败时置为 NULL。配置须在关闭前保持有效且不变。 */
tg_result tg_open(tg_session **session, const tg_config *config, const tg_options *options);
/** 请求全部结束后释放会话及网络资源。允许传入 NULL。 */
void tg_close(tg_session *session);
/** 将各阶段诊断写入 report。没有 Token 时只检查连通性，认证标记为未尝试。 */
tg_result tg_check(tg_session *session, tg_check_report *report);
/** 读取已校验包名对应的列表。传入空的输出对象，成功后调用 tg_free_set 释放。 */
tg_result tg_get_set(tg_session *session, const tg_set_name *name, tg_set *set);
/** 释放列表内部的数组并清空结构体，不释放 set 本身。 */
void tg_free_set(tg_set *set);

/** 缩略图是二进制数据，长度由 length 给出，不能用 strlen 计算。 */
typedef struct {
    unsigned char *data;
    size_t length;
} tg_thumbnail;
/** 仅获取 Telegram 提供的缩略图。成功后用 tg_free_thumbnail 释放 out 的内容。 */
tg_result tg_get_thumbnail(tg_session *session, const tg_sticker *item, tg_thumbnail *out);
/** 释放缩略图数据并清空调用方的结构体。 */
void tg_free_thumbnail(tg_thumbnail *image);
/** 同步下载选中项，selection 为 NULL 表示整包。借用列表，重置并填写 summary，返回批次结果。 */
tg_result tg_download(tg_session *session, const tg_set *set, const char *selection,
                      tg_summary *summary);

/** 离线转换单个文件或目录第一层，重置并填写 summary。output_dir 为 NULL 时输出到源文件旁。 */
tg_result tg_convert(const char *input, const char *output_dir, const tg_config *config,
                     const tg_options *options, tg_summary *summary);

#endif
