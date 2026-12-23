#include "../src/platform/files.h"

#include <stdio.h>
#include <string.h>

/* 在临时文件关闭后、替换成品之前观察并取消，覆盖最晚的取消时机。 */
static bool stop_before_commit(void *context)
{
    bool *seen = context;
    *seen = tg_exists("cancel-test.bin.0.part");
    return true;
}

int main(void)
{
    const char *path = "cancel-test.bin";
    const unsigned char original[] = "original";
    const unsigned char replacement[] = "new";
    bool seen = false;
    tg_options options = {0};
    if (tg_save(path, original, sizeof(original), false, &options) != SAVED) return 1;
    options.cancelled = stop_before_commit;
    /* 核心库只转交这个地址。回调写入 seen，测试便能区分“确实执行了取消”和“写入提前失败”。 */
    options.context = &seen;
    save_result state = tg_save(path, replacement, sizeof(replacement), true, &options);
    unsigned char actual[sizeof(original)] = {0};
    FILE *file = tg_read_file(path);
    if (!file) return 1;
    size_t size = fread(actual, 1, sizeof(actual), file);
    fclose(file);
    if (remove(path) || state != WRITE_ERROR || !seen ||
        tg_exists("cancel-test.bin.0.part") || size != sizeof(original) ||
        memcmp(actual, original, size)) return 1;
    return 0;
}
