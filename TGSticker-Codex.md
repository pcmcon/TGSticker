# TGSticker 开发任务书

> 本文保留初期设计目标和阶段验收约定，供学习项目演进时参考。当前协作规则见 [开发交接](docs/HANDOFF.md#长期协作约定)。当前功能、构建命令和授权以 [README](README.md)、[项目许可证](LICENSE) 和 [第三方声明](THIRD_PARTY_NOTICES.md) 为准。

TGSticker 是一款轻量、可移植的 Telegram 贴纸下载与转换工具，面向透明 PNG 和 GIF 收藏，也用作学习 C、Git 和 Win32 编程的示例。

**第一次回复只做环境检查和方案设计，等我确认再开始写代码。** 先阅读项目中已有的说明和代码，检查 Git 状态、编译器、Windows SDK、CMake、构建工具及可用依赖。首次检查不安装软件、不改文件、不读取或打印密钥。给出拟用目录、模块调用关系、依赖获取方式和许可证、主要风险、预计发布体积及估算依据、第一阶段构建与验收命令。无法可靠估算的项目留待实测。

## 1. 先把命令行工具做好

CLI 提供全部下载和转换能力。Windows GUI 是可选入口。两者直接链接同一个核心库，GUI 不启动 CLI 子进程，也不解析终端输出。没有图形桌面的 Ubuntu Server 必须能单独构建、运行和测试 CLI。

| CMake 目标 | 职责 |
| --- | --- |
| `sticker_core` | 静态库，负责链接解析、Telegram API、网络、文件保存及格式转换 |
| `tgsticker` | 跨平台 CLI，负责参数、交互、进度显示和退出码 |
| `tgsticker-gui` | 可选 Win32 界面，负责窗口、控件和用户操作 |

- 优先支持 Windows 10/11 x64 和 Linux x86_64，兼顾 Linux ARM64 与 macOS ARM64 的 CLI。按平台支持 MSVC、GCC 和 Clang。区分已设计、已编译和已运行测试的平台。
- 自有代码用 ISO C17，优先使用 C 标准库，关闭编译器语言扩展。允许调用有稳定 C 接口的第三方库。用 CMake 和 CTest，不要求用户安装 Python、Node.js 或 .NET。
- 默认只构建 CLI。提供独立的 `TG_BUILD_GUI` 和 `TG_ENABLE_ANIMATION` 开关。关闭功能时不查找、不下载、不链接其依赖。Windows 提供免安装的便携目录，列清需随程序分发的 DLL 和许可证。
- 建议使用 `include/`、`src/core/`、`src/platform/`、`src/cli/`、`src/gui/win32/`、`tests/` 和 `docs/`。按功能逐步建文件，避免空框架。
- 核心库只返回结果、错误及进度，通过简单回调支持进度通知和取消。不要在核心库中弹窗、打印进度或调用 exit()。内部统一使用 UTF-8，Windows 文件路径和界面边界转换为 UTF-16。系统特有的目录创建、线程、凭据存储、进程启动等操作按需放入平台适配层。

## 2. CLI 使用体验

以这些命令为设计样例。example 是占位名。支持全局和子命令帮助、版本信息，明确参数冲突、默认值和退出码。

```sh
tgsticker --help
tgsticker check -x http://127.0.0.1:7890
tgsticker list https://t.me/addstickers/example
tgsticker download example --format original --output ./stickers
tgsticker download example --select 1,3-5 --format png --output ./stickers
tgsticker download example -x http://127.0.0.1:7890 --format auto --keep-original
tgsticker download example --no-proxy --config ./config.json
tgsticker convert ./sample.webp --format png --output ./out
tgsticker convert ./sample.tgs --format gif --size 512 --fps 30
```

- `check` 分别报告网络、代理隧道、TLS 和 Telegram 身份验证结果。没有 Token 时仍可测连通性，提示跳过身份验证。不要访问无关的第三方测 IP 服务。
- `list` 显示贴纸包名称、总数、从 1 开始的编号、类型和尺寸。列表、选择和输出文件使用相同编号。
- `download` 支持单张、多张、范围和整包。未指定选择范围时下载整包。区分成功、部分失败、参数错误、网络或认证失败和主动取消。结果写 stdout，进度和诊断写 stderr。
- `convert` 支持本地单文件和目录批量转换。完全离线，无需 Token、网络或代理。保留源文件。

## 3. Telegram 与文件处理

- 开发前核对 [Telegram Bot API](https://core.telegram.org/bots/api) 和 [libcurl 文档](https://curl.se/libcurl/c/)。使用自己的 Bot Token，不依赖第三方下载机器人。
- 从贴纸包链接或 short_name 在本地提取并校验名称。只向预期的 Telegram HTTPS 端点请求数据，禁止把用户输入的任意 URL 当成下载地址。用 getStickerSet 获取列表，getFile 获取文件路径，再下载原件。按 API 元数据区分静态、动画和视频贴纸。
- 默认在输出目录下创建经过清理的贴纸包子目录，按原始编号命名，例如 `001.png`。支持中文、空格、路径穿越防护和 Windows 保留文件名处理。重复文件默认跳过，可选覆盖或自动重命名。
- 下载、转换先写同目录临时文件，成功后再提交到最终路径。失败或取消要清理临时文件，不能破坏已有成品。限制响应大小、解压结果、像素数和帧数。
- 支持取消、超时、有限重试及可配置并发。先实现可靠的串行版本，再增加并发。仅重试临时性错误。遇到 429 遵循 retry_after。其他永久错误给出明确原因。

## 4. HTTP 代理是首版下载功能的验收项

在 `src/core/http.c` 和 `http.h` 中统一封装 libcurl。所有请求，包括连通性检查、身份验证、包信息、缩略图、文件下载及重试，都使用相同的网络配置。禁止在各业务模块重复设置代理。

| 模式 | 行为 |
| --- | --- |
| `auto` | 默认使用 libcurl 的代理环境变量规则，包括 HTTPS_PROXY、ALL_PROXY 和 NO_PROXY。没有匹配代理时可直连。此模式不承诺读取 Windows 系统代理或 PAC |
| `manual` | 对所有 Telegram 请求强制使用指定代理。设置 CURLOPT_PROXY，并将 CURLOPT_NOPROXY 设为空字符串以覆盖环境变量中的绕过列表。配置缺失、代理故障或认证失败均报错，绝不回退到直连 |
| `direct` | 将 CURLOPT_PROXY 设为空字符串，明确忽略环境变量中的代理 |

- `-x` 或 `--proxy <url>` 直接选择 manual，`--no-proxy` 选择 direct。两者同时出现时报参数错误。CLI 显式参数优先于配置文件，再使用程序默认值。只有 auto 模式使用代理环境变量。
- 首先实现 `http://host:port`，通过 HTTP CONNECT 访问 Telegram HTTPS 接口。支持域名、IPv4、方括号 IPv6、无认证及用户名密码认证。随后支持 SOCKS5 和 SOCKS5H。HTTPS 代理按 libcurl 构建能力启用。不支持的协议明确报错。
- 每次创建或复用请求句柄都确保模式正确，检查关键选项的返回值。保持 TLS 证书和主机名验证。区分代理不可达、407、隧道失败、DNS、TLS、超时、Token 无效及 API 错误。
- 支持 `--config`、`--connect-timeout`、`--timeout`、`--retry` 和 `--concurrency`。CLI 与 GUI 共用配置解析、校验和默认值。提供不含密钥的 config.example.json。

以下为本机代理配置示例。7890 仅作示例，不要硬编码。

```json
{
  "network": {
    "proxy_mode": "manual",
    "proxy_url": "http://127.0.0.1:7890",
    "connect_timeout": 10,
    "transfer_timeout": 60,
    "retry_count": 3,
    "concurrency": 1
  },
  "download": {
    "output_dir": "./stickers",
    "keep_original": true,
    "on_conflict": "skip"
  },
  "convert": {
    "static_format": "png",
    "animated_format": "gif"
  }
}
```

### 凭据处理

CLI 优先从 `TG_BOT_TOKEN` 读取 Token，可提供隐藏输入。代理用户名和密码分开传给 libcurl。不要要求把密码写入代理 URL 或命令行。GUI 默认仅在内存中保存敏感信息，可选 Windows DPAPI。不要将凭据、认证头、含 Token 的 Telegram 请求路径或完整 URL 写入日志、错误、截图、示例或 Git。不要为了排错关闭 TLS 验证。

## 5. 格式转换与可选 GUI

- HTTPS 使用 libcurl，JSON 使用 cJSON，WebP 解码使用 libwebp，PNG 编码使用 libpng。先做原件和透明 PNG。避免不必要的缩放、重新编码和透明边缘变黑。
- `original` 原样保存，`auto` 根据配置为静态和动态贴纸分别选择输出。显式指定 PNG 时，动画默认提取首帧，可用 `--frame` 选择帧。缺少动画组件时保留下载的原件并明确报告未完成的转换，不能改后缀冒充转换成功。
- 动画阶段用 rlottie 的 C 接口或经验证的等价方案渲染 TGS，并处理其 gzip 压缩。用 FFmpeg 处理 WebM 和动画编码。优先完成 TGS、WebM 转 GIF，再扩展 APNG 和动态 WebP。支持选择分辨率和帧率，默认尽量保持源时序及长宽比。说明 GIF 的调色板和透明度限制。
- 如使用外部 FFmpeg，采用安全的进程启动接口，传入本地文件和独立参数，不拼接 shell 命令。取消时终止本次任务启动的子进程。纯下载和静态转换不要求安装 FFmpeg。
- GUI 使用简体中文、Win32 Unicode API 和 Common Controls。保留系统标题栏、边框、字体与标准控件，支持高 DPI 和窗口缩放。布局紧凑，顶部放链接和解析按钮，中部放缩略图及多选，下方放格式、目录、下载、取消、进度和状态。网络设置提供代理模式、地址、认证和连接测试。
- 耗时操作交给工作线程，通过 Windows 消息通知主线程更新控件。明确跨线程数据所有权、取消及关闭窗口时的资源回收流程。

## 6. 开发顺序与验收

确认方案后按阶段开发。每阶段都应能独立构建和测试，完成一阶段再进入下一阶段。第一阶段不需要真实 Token 或完整媒体依赖。

| 阶段 | 交付与验收 |
| --- | --- |
| 1. 工程与 CLI | 仅用 C17、CMake、CTest 完成核心库、帮助、版本、链接解析、编号选择和非法输入测试。未实现的命令明确返回失败。关闭 GUI 和动画后可单独构建 |
| 2. 联网下载 | 完成配置、check、list、原件下载和 HTTP 代理。用本地模拟服务验证所有请求走代理、NO_PROXY=* 时手动代理仍生效、代理断开后没有直连、强制直连忽略环境代理、错误信息不含密钥 |
| 3. 静态转换 | 完成透明 PNG、离线转换、重名处理和失败清理。使用带半透明边缘的样本验证尺寸及 alpha 通道 |
| 4. Windows GUI | 接入已测试的核心库，验证缩略图、多选、中文路径、代理测试、取消和关闭窗口。确认无 GUI 的 CLI 仍可独立构建 |
| 5. 动画扩展 | 验证 TGS、WebM 转 GIF 的帧数、透明背景、时长和循环，以及缺少组件时的行为。再完成其他格式 |
| 6. 发布 | 补齐并发和代理扩展，运行跨平台回归测试。分别列出 CLI、GUI、可选媒体组件及依赖的实测体积和测试平台 |

测试默认离线，使用模拟响应或本地测试服务，不依赖真实账号。真实 Telegram 联调单独启用。只能在有证据时报告通过，说明未测试项及原因。每阶段提供实际构建命令、测试摘要和手工验证步骤。

## 7. 让源码适合初学者阅读

- 自定义函数和变量使用清晰的英文 snake_case 名称。优先使用小函数和简单结构体。避免复杂宏、多层函数指针、重复包装以及为未来需求提前搭建通用框架。
- 用中文注释解释设计原因，重点说明指针、缓冲区长度、所有权、错误路径、回调和线程边界。检查返回值，及时释放内存、文件、网络句柄和 GUI 资源。MSVC 开启 /W4，GCC 和 Clang 开启 -Wall -Wextra -Wpedantic，项目自身代码争取零警告。
- 编写中文 README.md 和 docs/LEARNING.md。前者说明依赖、构建、代理、命令示例和排错。后者从 main() 开始，沿一条实际下载命令解释参数如何进入核心库、请求怎样发出、文件怎样保存、资源在哪里释放。GUI 完成后补充 wWinMain、消息循环、窗口过程和线程通信。
- 保留阶段性提交历史供学习。Codex 完成修改和验证后提供变更摘要、测试结果、待确认事项及建议提交说明，保留未暂存修改。维护者负责审阅、暂存、编写提交说明、提交、管理标签及推送。Codex 默认仅做只读 Git 检查，不修改身份、配置、历史或既有标签。排除真实配置、凭据、构建产物和下载文件。

请从第一次环境检查及设计方案开始，先不要生成完整工程。
