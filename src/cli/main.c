#include "cli.h"
#include "tgsticker.h"

#include <stdint.h>
#include <stdio.h>

enum { CLI_OK = 0, CLI_INVALID = 2, CLI_UNAVAILABLE = 8 };

static void write_text(bool error, const char *text)
{
#ifdef _WIN32
    write_windows_text(error, text);
#else
    fputs(text, error ? stderr : stdout);
#endif
}

static void show_help(cli_command command)
{
    switch (command) {
    case CMD_NONE:
        write_text(false,
            "TGSticker " TG_VERSION "  Telegram 贴纸工具\n"
            "用法: tgsticker <命令> [参数] 或 tgsticker --version\n"
            "  check      检查网络、代理、TLS 和身份验证\n"
            "  list       列出贴纸包内容\n"
            "  download   下载整包或指定编号\n"
            "  convert    离线转换文件或目录\n"
            "使用 tgsticker <命令> --help 查看选项。\n"
            "当前仅校验参数、链接和编号，不联网或读写媒体文件。\n"
            "退出码: 0 成功，2 参数错误，8 功能尚未实现。\n");
        return;
    case CMD_CHECK:
        write_text(false, "用法: tgsticker check [网络选项]\n");
        break;
    case CMD_LIST:
        write_text(false, "用法: tgsticker list <包名或链接> [网络选项]\n");
        break;
    case CMD_DOWNLOAD:
        write_text(false,
            "用法: tgsticker download <包名或链接> [选项]\n"
            "  --select 1,3-5    从 1 开始，默认整包，重复编号只选一次\n"
            "  --format original|auto|png|gif  默认 original\n"
            "  --keep-original   转换后保留原件\n"
            "  --output <目录>   默认 ./stickers\n");
        break;
    case CMD_CONVERT:
        write_text(false,
            "用法: tgsticker convert <文件或目录> [选项]\n"
            "  --format auto|png|gif  默认 auto，保留源文件\n"
            "  --output <目录>        输出目录\n");
        break;
    }
    if (command == CMD_DOWNLOAD || command == CMD_CONVERT) {
        write_text(false,
            "  --frame <编号>    配合 --format png，默认第 1 帧\n"
            "  --size <像素>     指定尺寸，默认原始尺寸\n"
            "  --fps <帧率>      默认保留源时序\n");
    }
    if (command != CMD_CONVERT) {
        write_text(false,
            "  -x, --proxy <地址>  手动代理，与 --no-proxy 互斥\n"
            "  --no-proxy          强制直连，默认使用环境代理规则\n"
            "  --connect-timeout <秒>  默认 10\n"
            "  --timeout <秒>          默认 60\n"
            "  --retry <次数>          默认 3，可为 0\n"
            "  --concurrency <数量>    默认 1\n");
    }
    write_text(false,
        "  --config <文件>   配置文件路径\n"
        "当前仅校验参数，以上默认值为后续执行阶段的约定。\n");
}

static int invalid(const char *message)
{
    write_text(true, message);
    write_text(true, "\n");
    return CLI_INVALID;
}

int run_cli(int argc, char **argv)
{
    cli_args args;
    const char *error = parse_args(argc, argv, &args);
    if (error != NULL) {
        return invalid(error);
    }
    if (args.help) {
        show_help(args.command);
        return CLI_OK;
    }
    if (args.version) {
        write_text(false, "TGSticker " TG_VERSION "\n");
        return CLI_OK;
    }

    if (args.command == CMD_LIST || args.command == CMD_DOWNLOAD) {
        tg_set_name set;
        if (!tg_parse_link(args.input, &set)) {
            return invalid("无效的贴纸包名称或链接。");
        }
        /* 尚未取得列表，只检查语法。下载前还要用实际贴纸数量再检查。 */
        if (!tg_parse_selection(args.selection, UINT32_MAX, NULL)) {
            return invalid("无效的编号选择，请使用 1,3-5 这样的正整数或范围。");
        }
    }
    if (args.concurrency > 1) {
        write_text(true, "并发下载尚未实现。\n");
    } else if (args.command == CMD_CONVERT) {
        write_text(true, "离线转换尚未实现。\n");
    } else {
        write_text(true, "联网功能尚未实现。\n");
    }
    return CLI_UNAVAILABLE;
}

#ifndef _WIN32
int main(int argc, char **argv)
{
    return run_cli(argc, argv);
}
#endif
