#ifndef TG_PROCESS_H
#define TG_PROCESS_H
#include "../core/convert.h"

/* 仅接受程序内部生成的 ASCII 参数，不接受路径或用户提供的命令。 */
/* 传一个参数数组启动单个程序，传两个则用管道连接。成功后调用方用 free 释放 output->data。 */
tg_result tg_run_media(char **renderer, char **encoder, const tg_bytes *input,
                        const tg_options *options, tg_bytes *output);
#endif
