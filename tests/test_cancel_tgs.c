#include "../src/core/convert.h"
#include <stdio.h>
#include <stdlib.h>

/* 测试用 FFmpeg 故意不读管道，使渲染器阻塞在第一帧，父进程仍须响应取消。 */
static bool stop(void *context)
{
    unsigned *calls = context;
    return ++*calls >= 5;
}

int main(void)
{
    unsigned char data[4096];
    FILE *file = fopen("alpha.tgs", "rb");
    if (!file) return 1;
    tg_bytes input = {data, fread(data, 1, sizeof(data), file)}, output = {0};
    fclose(file);
    unsigned calls = 0;
    tg_options options = {.size = 1024, .cancelled = stop, .context = &calls};
    tg_result result = tg_tgs(&input, true, &options, &output);
    free(output.data);
    return result.code == TG_CANCELLED && !output.length ? 0 : 1;
}
