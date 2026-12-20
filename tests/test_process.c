#include "../src/platform/process.h"
#include <stdlib.h>

static bool stop(void *context)
{
    unsigned *calls = context;
    return ++*calls == 4;
}

int main(void)
{
    unsigned calls = 0;
    tg_options options = {.context = &calls, .cancelled = stop};
    unsigned char data[] = {1};
    tg_bytes input = {data, 1}, output = {0};
    char *args[] = {"ffmpeg", "-test", NULL};
    tg_result result = tg_run_media(NULL, args, &input, &options, &output);
    free(output.data);
    return result.code == TG_CANCELLED && calls == 4 ? 0 : 1;
}
