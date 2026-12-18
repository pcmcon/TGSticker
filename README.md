# TGSticker 0.2.0

TGSticker 是轻量的 Telegram 贴纸命令行下载工具。第二阶段支持网络诊断、贴纸列表和原件下载。静态、动画和视频原件分别保存为 WebP、TGS 和 WebM。格式转换、GUI、并发和手动 SOCKS 代理将在后续阶段提供。

## Windows 快速使用

在便携目录打开 PowerShell。以下 check 会尝试访问 Telegram。没有 Token 时仅测试连接、代理隧道和 TLS。

```powershell
.\tgsticker.exe --version
.\tgsticker.exe download --help
.\tgsticker.exe check
.\tgsticker.exe check -x http://127.0.0.1:7890
```

真实查询和下载使用你自己的 Bot Token。PowerShell 7 可用隐藏输入临时设置当前进程的环境变量。把 example 换成实际贴纸包名，操作后清除临时凭据。

```powershell
$env:TG_BOT_TOKEN = Read-Host "Bot Token" -MaskInput
try {
    .\tgsticker.exe list https://t.me/addstickers/example
    .\tgsticker.exe download example --select "1,3-5" --format original --output ".\我的贴纸"
} finally {
    Remove-Item Env:TG_BOT_TOKEN -ErrorAction SilentlyContinue
}
```

- 支持 1～64 个 ASCII 字母、数字、下划线组成的短名称，以及上面的 HTTPS 链接。链接可以有一个末尾斜杠，不接受查询参数和片段。
- 不指定 `--select` 会下载整包。编号从 1 开始，范围包含两端，重复编号自动去重。若编号超出实际总数会停止下载。
- 默认目录为 `./stickers/<包名>/`，保留原编号，如 `001.webp`。目录名碰到 Windows 保留名时加下划线。指定输出目录时请使用自己控制的普通目录，避免符号链接或目录联接。
- `--on-conflict skip` 默认跳过已有文件，`overwrite` 成功写好临时文件后再替换，`rename` 追加序号。按 Ctrl+C 取消。已提交文件保留。
- 结果写入 stdout，逐张进度和诊断写入 stderr。当前只支持 `--format original`。其他格式和 convert 返回 8，不会生成伪转换文件。

## 配置与代理

可复制 config.example.json 为 config.json，使用 `--config ./config.json` 显式加载。相对路径按当前工作目录解释。命令行参数优先于配置，再使用内置默认值。配置必须是 UTF-8 JSON，最大 64 KiB，字段区分大小写，拒绝未知字段、重复字段和配置中的密码。convert 部分及 keep_original 预留给转换阶段。

| 模式 | 选择方式 | 行为 |
| --- | --- | --- |
| auto | 默认 | 沿用 libcurl 的 HTTPS_PROXY、ALL_PROXY、NO_PROXY 等环境规则，不读取 Windows PAC |
| manual | `-x http://127.0.0.1:7890` 或 `--proxy` | HTTP CONNECT，覆盖 NO_PROXY，代理失败即终止 |
| direct | `--no-proxy` | 忽略环境代理，强制直连 |

手动代理必须给出端口。支持域名、IPv4、方括号 IPv6。7890 只是示例。配置手动代理时同时设置 network.proxy_mode 为 manual 及 network.proxy_url。不要把用户名和密码写在地址中。手动 HTTP Basic 认证通过 TG_PROXY_USER、TG_PROXY_PASSWORD 单独传入，只在可信的本机代理或受保护的网络中使用。HTTP 代理到客户端这一段的代理认证信息没有 TLS 保护。

`--connect-timeout` 默认 10 秒，`--timeout` 默认每次传输 60 秒，两者取值 1～86400。`--retry` 默认 3 次，取值 0～10。遇到 429 按 retry_after 等待，超过 300 秒时报告限流并停止该请求的重试。当前 `--concurrency` 仅支持 1。单次 API 响应上限 2 MiB，单个原件 20 MiB，串行下载在内存中检查文件头后再写入同目录临时文件。

## 退出码与排错

| 退出码 | 含义及检查方向 |
| --- | --- |
| 0 | 成功，已存在并跳过也算成功 |
| 1 | 内部错误，检查内存和运行环境 |
| 2 | 检查参数、配置文件或选择编号 |
| 3 | DNS、代理、TLS、超时或连接失败。407 请检查代理认证，证书错误请检查系统时间与证书信任 |
| 4 | 缺少 Token 或认证失败 |
| 5 | Telegram API、响应格式、远端文件路径或文件头错误 |
| 6 | 本地目录或写入失败 |
| 7 | 只有部分贴纸处理成功 |
| 8 | 功能暂未实现 |
| 130 | 主动取消 |

## 从源码构建

需要 C17 编译器、CMake 3.20+、libcurl 7.62+（含 HTTPS 和代理支持）及 cJSON。优先选用已修复安全问题的维护版本。默认不查找 GUI、动画组件或测试服务。以下命令使用 Ninja，CTest 随 CMake 提供。

### Windows x64

在源码根目录使用已加入 PATH 的 MinGW-w64 GCC 和 Ninja。首次运行依赖脚本会获取 curl 8.24.0 和 cJSON 1.7.19，检查 SHA-256，使用 Schannel 构建 HTTP/HTTPS 静态库。全部产物放在 build-deps 下。离线时可提前将脚本指定的两个源码压缩包放入该目录。普通项目配置和编译不会下载依赖。

```powershell
cmake -P cmake/windows-deps.cmake
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Debug -DTG_BUILD_GUI=OFF -DTG_ENABLE_ANIMATION=OFF -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build-release
cmake --install build-release --prefix dist/TGSticker
```

使用上述 Windows 配置时，便携目录中的 licenses 包含 curl 和 cJSON 的声明。程序使用 Windows 系统库和 UCRT，无需随包附带其他 DLL。不要混用不同编译器产生的静态库。

### Linux 和 macOS

先准备系统开发库，例如 Ubuntu 的 libcurl4-openssl-dev、libcjson-dev。未在这些平台实测。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/tgsticker --help
```

### 测试与学习

默认 42 项离线测试不需要账号。可选第 43 项 local.https 需要开发机上的 Python 3.9+ 和支持 -addext 的 OpenSSL 命令行。它启动本机模拟服务，生成临时证书和虚构凭据。生产程序不接受测试端点或测试 CA。若 OpenSSL 不在 PATH，请附加 `-DTG_OPENSSL=完整可执行文件路径`。

```powershell
cmake -S . -B build -DTG_TEST_HTTPS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Windows 11 x64、MinGW-w64 GCC 16.2.0、CMake 4.4.4、Ninja 1.13.2 下，Debug 和 Release 均通过 43 项离线测试。Release 额外启用 GCC 的 `-Werror -fanalyzer`。未使用真实账号联调。源码仓库还包含 [学习指南](docs/LEARNING.md) 和 [开发任务书](TGSticker-Codex.md)。
