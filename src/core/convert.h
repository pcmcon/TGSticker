#ifndef TG_CONVERT_H
#define TG_CONVERT_H

#include "tg_download.h"

typedef struct {
    unsigned char *data;
    size_t length;
} tg_bytes;

/* 成功时调用方用 free 释放 png->data，输入始终由调用方持有。 */
tg_result tg_rgba_to_png(const unsigned char *rgba, unsigned width, unsigned height, tg_bytes *png);
tg_result tg_webp_to_png(const unsigned char *data, size_t length, tg_bytes *png);
tg_result tg_encode(tg_media type, const char *format, const tg_bytes *source,
                    const tg_options *options, tg_bytes *output);
#ifdef TG_ENABLE_ANIMATION
/* 相邻字符串在编译时拼接。两条滤镜分支分别生成调色板和应用调色板，供两种动画共用。 */
#define TG_GIF_PALETTE ",split[a][b];[a]palettegen=stats_mode=single:reserve_transparent=1[p];" \
                       "[b][p]paletteuse=new=1:alpha_threshold=128"
bool tg_complete_gif(const unsigned char *p, size_t size);
#ifdef TG_ENABLE_TGS
tg_result tg_tgs(const tg_bytes *source, bool gif, const tg_options *options, tg_bytes *output);
#endif
tg_result tg_webm(const tg_bytes *source, bool gif, const tg_options *options, tg_bytes *output);
#endif
/* 返回借用的格式字符串，可能指向配置内部。非法格式返回 NULL。 */
const char *tg_format(const tg_config *config, const char *request, tg_media type);
bool tg_output_exists(const char *base, const char *ext);
tg_result tg_write_output(const char *base, const char *ext, const tg_bytes *bytes,
                          tg_conflict policy, const tg_options *options, bool *written);

#endif
