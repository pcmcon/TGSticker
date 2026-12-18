#include "cli.h"
#include "tg_download.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>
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
            "当前支持原件下载，list 和 download 需要 TG_BOT_TOKEN。\n"
            "退出码: 0 成功，1 内部错误，2 参数，3 网络，4 认证，5 API，\n"
            "        6 文件，7 部分失败，8 功能未实现，130 取消。\n");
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
        write_text(false, "  --on-conflict skip|overwrite|rename  默认 skip\n");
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
        "当前支持串行原件下载。转换和并发功能尚未实现。\n");
}

static int invalid(const char *message)
{
    write_text(true, message);
    write_text(true, "\n");
    return CLI_INVALID;
}

static volatile sig_atomic_t interrupted;

static void interrupt(int signal_number)
{
    (void)signal_number;
    interrupted = 1;
}

static bool cancelled(void *context)
{
    (void)context;
    return interrupted != 0;
}

static void progress(void *context, size_t number, tg_result result)
{
    (void)context;
    char line[256];
    snprintf(line, sizeof(line), "[%03zu] %s\n", number, result.message);
    write_text(true, line);
}

static const char *load_config(tg_config *config, const cli_args *args)
{
    const char *error = tg_config_load(config, args->config);
    if (error) return error;
    if (args->proxy) {
        if (strlen(args->proxy) >= sizeof(config->proxy)) return "代理地址过长。";
        strcpy(config->proxy, args->proxy);
        config->mode = TG_MANUAL;
    }
    if (args->no_proxy) config->mode = TG_DIRECT;
    if (args->connect_timeout) config->connect_timeout = args->connect_timeout;
    if (args->timeout) config->timeout = args->timeout;
    if (args->retry_set) config->retries = args->retry;
    if (args->concurrency) config->concurrency = args->concurrency;
    if (args->keep_original) config->keep_original = true;
    if (args->output) {
        if (strlen(args->output) >= sizeof(config->output)) return "输出路径过长。";
        strcpy(config->output, args->output);
    }
    if (args->conflict && !tg_conflict_parse(args->conflict, &config->conflict)) {
        return "重名策略应为 skip、overwrite 或 rename。";
    }
    return tg_config_validate(config);
}

static tg_result show_check(tg_session *session, bool has_token)
{
    tg_check_report report;
    tg_result result = tg_check(session, &report);
    const char *proxy = !report.proxy_known ? "未知" : !report.used_proxy ? "直连" :
        report.tunnel ? "成功" : "未建立";
    const char *auth = !has_token ? "跳过（未提供 Token）" : !report.auth_attempted ?
        "未执行" : report.authenticated ? "成功" : "失败";
    char line[512];
    snprintf(line, sizeof(line), "网络连接: %s\n代理隧道: %s\nTLS: %s\nTelegram 认证: %s\n",
             report.connected ? "成功" : "未建立", proxy,
             report.tls ? "通过" : "未通过或未执行", auth);
    write_text(false, line);
    return result;
}

static void show_set(const tg_set *set)
{
    char line[768];
    snprintf(line, sizeof(line), "%s (%s)  共 %zu 张\n", set->title, set->name.name, set->count);
    write_text(false, line);
    for (size_t i = 0; i < set->count; ++i) {
        const tg_sticker *item = &set->items[i];
        const char *type = item->media == TG_STATIC ? "静态" :
                           item->media == TG_ANIMATED ? "动画" : "视频";
        snprintf(line, sizeof(line), "%03zu  %s  %d x %d\n", i + 1, type, item->width, item->height);
        write_text(false, line);
    }
}

static tg_result execute(const cli_args *args, const tg_set_name *name, const tg_config *config)
{
    tg_options options = {
        .token = getenv("TG_BOT_TOKEN"), .cancelled = cancelled, .progress = progress
    };
    if (config->mode == TG_MANUAL) {
        options.proxy_user = getenv("TG_PROXY_USER");
        options.proxy_password = getenv("TG_PROXY_PASSWORD");
    }
    tg_session *session;
    tg_result result = tg_open(&session, config, &options);
    if (result.code) return result;
    if (args->command == CMD_CHECK) {
        result = show_check(session, options.token && *options.token);
    } else {
        tg_set set;
        result = tg_get_set(session, name, &set);
        if (!result.code && args->command == CMD_LIST) {
            show_set(&set);
        } else if (!result.code) {
            tg_summary summary;
            result = tg_download(session, &set, args->selection, &summary);
            char line[128];
            snprintf(line, sizeof(line), "已保存 %zu，跳过 %zu，失败 %zu\n",
                     summary.saved, summary.skipped, summary.failed);
            if (result.code != TG_INVALID) write_text(false, line);
        }
        tg_free_set(&set);
    }
    tg_close(session);
    return result;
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

    tg_set_name set = {0};
    if (args.command == CMD_LIST || args.command == CMD_DOWNLOAD) {
        if (!tg_parse_link(args.input, &set)) {
            return invalid("无效的贴纸包名称或链接。");
        }
        /* 尚未取得列表，只检查语法。下载前还要用实际贴纸数量再检查。 */
        if (!tg_parse_selection(args.selection, UINT32_MAX, NULL)) {
            return invalid("无效的编号选择，请使用 1,3-5 这样的正整数或范围。");
        }
    }
    if (args.command == CMD_CONVERT) {
        write_text(true, "离线转换尚未实现。\n");
        return CLI_UNAVAILABLE;
    }
    if ((args.format && strcmp(args.format, "original")) || args.fps || args.size) {
        write_text(true, "当前仅支持原件下载，请使用 --format original。\n");
        return CLI_UNAVAILABLE;
    }
    tg_config config;
    error = load_config(&config, &args);
    if (error) return invalid(error);
    signal(SIGINT, interrupt);
    tg_result result = execute(&args, &set, &config);
    if (result.message) {
        write_text(true, result.message);
        write_text(true, "\n");
    }
    return result.code;
}

#ifndef _WIN32
int main(int argc, char **argv)
{
    return run_cli(argc, argv);
}
#endif
