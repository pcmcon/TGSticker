#ifndef TG_CONVERT_H
#define TG_CONVERT_H

#include "tg_download.h"

typedef struct {
    unsigned char *data;
    size_t length;
} tg_bytes;

/* 成功时调用方用 free 释放 png->data，输入始终由调用方持有。 */
tg_result tg_webp_to_png(const unsigned char *data, size_t length, tg_bytes *png);
const char *tg_format(const tg_config *config, const char *request, tg_media type);
bool tg_output_exists(const char *base, const char *ext);
tg_result tg_write_output(const char *base, const char *ext, const tg_bytes *bytes,
                          tg_conflict policy, const tg_options *options, bool *written);

#endif
