#ifndef TG_CLI_H
#define TG_CLI_H

#include <stdbool.h>

typedef enum {
    CMD_NONE, CMD_CHECK, CMD_LIST, CMD_DOWNLOAD, CMD_CONVERT
} cli_command;

/* 字符串借用 argv 中的内存，在本次命令返回之前有效。 */
typedef struct {
    cli_command command;
    bool help;
    bool version;
    const char *input;
    const char *selection;
    const char *format;
    const char *output;
    const char *config;
    const char *proxy;
    const char *conflict;
    /* 重试次数 0 表示禁用重试，必须另记用户是否提供了该参数。 */
    bool retry_set;
    bool no_proxy;
    bool keep_original;
    bool no_keep_original;
    unsigned int connect_timeout;
    unsigned int timeout;
    unsigned int retry;
    unsigned int concurrency;
    unsigned int frame;
    unsigned int size;
    unsigned int fps;
} cli_args;

/* 成功返回 NULL，失败返回静态诊断文本，不回显用户参数。 */
const char *parse_args(int argc, char **argv, cli_args *args);
int run_cli(int argc, char **argv);

#ifdef _WIN32
void write_windows_text(bool error, const char *text);
#endif

#endif
