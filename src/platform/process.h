#ifndef TG_PROCESS_H
#define TG_PROCESS_H
#include "../core/convert.h"

/* 仅接受程序内部生成的 ASCII 参数，不接受路径或用户提供的命令。 */
tg_result tg_run_media(char **renderer, char **encoder, const tg_bytes *input,
                        const tg_options *options, tg_bytes *output);
#endif
