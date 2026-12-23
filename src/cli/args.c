#include "cli.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static cli_command find_command(const char *text)
{
    if (strcmp(text, "check") == 0) return CMD_CHECK;
    if (strcmp(text, "list") == 0) return CMD_LIST;
    if (strcmp(text, "download") == 0) return CMD_DOWNLOAD;
    if (strcmp(text, "convert") == 0) return CMD_CONVERT;
    return CMD_NONE;
}

static bool is_help(const char *text)
{
    return strcmp(text, "--help") == 0 || strcmp(text, "-h") == 0;
}

/* 先拒绝符号和空白，再检查转换范围及结束位置，避免把 12px 当作 12。 */
static bool read_number(const char *text, unsigned int *number, bool allow_zero)
{
    if (*text < '0' || *text > '9') {
        return false;
    }
    errno = 0;
    char *end;
    unsigned long value = strtoul(text, &end, 10);
    if (errno == ERANGE || *end != '\0' || value > UINT_MAX ||
        (!allow_zero && value == 0)) {
        return false;
    }
    *number = (unsigned int)value;
    return true;
}

static bool valid_format(const char *value, bool download)
{
    return strcmp(value, "png") == 0 || strcmp(value, "gif") == 0 ||
           strcmp(value, "auto") == 0 ||
           (download && strcmp(value, "original") == 0);
}

static const char *parse_option(cli_args *args, const char *key, const char *value)
{
    bool download = args->command == CMD_DOWNLOAD;
    bool convert = args->command == CMD_CONVERT;
    bool media = download || convert;

    if (!convert && (strcmp(key, "-x") == 0 || strcmp(key, "--proxy") == 0)) {
        if (strchr(value, '@') != NULL) {
            return "代理地址不能包含用户名或密码。";
        }
        args->proxy = value;
    } else if (strcmp(key, "--config") == 0) {
        args->config = value;
    } else if (download && strcmp(key, "--select") == 0) {
        args->selection = value;
    } else if (media && strcmp(key, "--on-conflict") == 0) {
        args->conflict = value;
    } else if (media && strcmp(key, "--format") == 0) {
        if (!valid_format(value, download)) {
            return "当前命令不支持此格式。";
        }
        args->format = value;
    } else if (media && strcmp(key, "--output") == 0) {
        args->output = value;
    } else if (!convert && strcmp(key, "--connect-timeout") == 0) {
        if (!read_number(value, &args->connect_timeout, false)) return "连接超时必须是正整数。";
    } else if (!convert && strcmp(key, "--timeout") == 0) {
        if (!read_number(value, &args->timeout, false)) return "传输超时必须是正整数。";
    } else if (!convert && strcmp(key, "--retry") == 0) {
        args->retry_set = true;
        if (!read_number(value, &args->retry, true)) return "重试次数必须是非负整数。";
    } else if (!convert && strcmp(key, "--concurrency") == 0) {
        if (!read_number(value, &args->concurrency, false)) return "并发数必须是正整数。";
    } else if (media && strcmp(key, "--frame") == 0) {
        if (!read_number(value, &args->frame, false)) return "帧编号从 1 开始。";
    } else if (media && strcmp(key, "--size") == 0) {
        if (!read_number(value, &args->size, false)) return "尺寸必须是正整数。";
    } else if (media && strcmp(key, "--fps") == 0) {
        if (!read_number(value, &args->fps, false)) return "帧率必须是正整数。";
    } else {
        return "未知选项或选项不适用于当前命令。";
    }
    return NULL;
}

const char *parse_args(int argc, char **argv, cli_args *args)
{
    *args = (cli_args){0};
    if (argc == 1 || (argc == 2 && is_help(argv[1]))) {
        args->help = true;
        return NULL;
    }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        args->version = true;
        return NULL;
    }

    args->command = find_command(argv[1]);
    if (args->command == CMD_NONE) {
        return "未知命令，请使用 tgsticker --help。";
    }
    if (argc == 3 && is_help(argv[2])) {
        args->help = true;
        return NULL;
    }

    /* 遇到单独的 -- 之后不再识别选项，允许输入以减号开头的文件名。 */
    bool positional_only = false;
    for (int i = 2; i < argc; ++i) {
        const char *key = argv[i];
        if (!positional_only && strcmp(key, "--") == 0) {
            positional_only = true;
        } else if (positional_only || key[0] != '-') {
            if (args->command == CMD_CHECK || args->input != NULL || !*key) {
                return "位置参数多余或为空。";
            }
            args->input = key;
        } else if (args->command != CMD_CONVERT && strcmp(key, "--no-proxy") == 0) {
            args->no_proxy = true;
        } else if (args->command == CMD_DOWNLOAD && strcmp(key, "--keep-original") == 0) {
            args->keep_original = true;
        } else if (args->command == CMD_DOWNLOAD && strcmp(key, "--no-keep-original") == 0) {
            args->no_keep_original = true;
        } else {
            if (i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == '-') {
                return "选项未知或缺少有效的值。";
            }
            const char *error = parse_option(args, key, argv[++i]);
            if (error != NULL) {
                return error;
            }
        }
    }

    if (args->command != CMD_CHECK && !args->input) {
        return "缺少贴纸包名称、链接或本地路径。";
    }
    if (args->proxy && args->no_proxy) {
        return "--proxy 与 --no-proxy 不能同时使用。";
    }
    if (args->keep_original && args->no_keep_original) {
        return "--keep-original 与 --no-keep-original 不能同时使用。";
    }
    if (args->frame && (!args->format || strcmp(args->format, "png") != 0)) {
        return "--frame 需要同时指定 --format png。";
    }
    return NULL;
}
