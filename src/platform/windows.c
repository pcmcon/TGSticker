#include "../cli/cli.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

/* 重定向时保持 UTF-8 字节，交互终端用宽字符，避免修改用户的代码页。 */
void write_windows_text(bool error, const char *text)
{
    HANDLE stream = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(stream, &mode)) {
        wchar_t buffer[1024];
        int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1,
                                         buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
        DWORD written;
        if (length > 0 && WriteConsoleW(stream, buffer, (DWORD)(length - 1), &written, NULL)) {
            return;
        }
    }
    fputs(text, error ? stderr : stdout);
}

static char *to_utf8(const wchar_t *text)
{
    /* 输入长度 -1 表示包含结尾的空字符，返回值已包含这一字节。 */
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                   NULL, 0, NULL, NULL);
    if (size <= 0) {
        return NULL;
    }
    char *result = malloc((size_t)size);
    if (result && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                      result, size, NULL, NULL)) {
        free(result);
        return NULL;
    }
    return result;
}

int wmain(int argc, wchar_t **wide_argv)
{
    /* 每个元素存一个字符串地址。额外一个位置留给参数列表末尾的空指针。 */
    char **argv = calloc((size_t)argc + 1, sizeof(*argv));
    if (!argv) {
        write_windows_text(true, "无法为命令行参数分配内存。\n");
        return 1;
    }

    int status = 1;
    int converted = 0;
    for (; converted < argc; ++converted) {
        argv[converted] = to_utf8(wide_argv[converted]);
        if (!argv[converted]) {
            write_windows_text(true, "无法将命令行参数转换为 UTF-8。\n");
            goto cleanup;
        }
    }
    status = run_cli(argc, argv);

cleanup:
    /* run_cli 只借用参数。失败时也只释放已经转换成功的部分。 */
    for (int i = 0; i < converted; ++i) {
        free(argv[i]);
    }
    free(argv);
    return status;
}
