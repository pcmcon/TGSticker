# TGSticker 开发交接

**当前基线为 v0.4.0，第四阶段已验收。第五阶段尚未开始。**

新会话先完整阅读 [开发任务书](../TGSticker-Codex.md) 和本文，使用简体中文交流。下一步先评估动画方案、依赖兼容性、许可证、发布体积和实现风险，**等用户确认第五阶段方案后再写代码或引入新依赖**。既有功能的使用说明见 [README](../README.md)，源码阅读路线见 [LEARNING](LEARNING.md)。

## 1. 从哪里继续

仓库根目录为 `D:\project\TGSticker`，本地分支为 `main`。以下哈希标记功能基线，后续可能另有文档提交。恢复时先运行 `git status -sb` 和 `git log -6 --oneline`，保留用户修改，不要把仓库重置到这些提交。

| 阶段 | 提交 | 已完成的能力 |
| ---|---|---|
| 1 | `09b5a9d` | C17 核心库、CLI、贴纸链接校验、编号选择和 CTest |
| 2 | `9e65021` | 配置、网络诊断、代理、列表、串行原件下载、本机 HTTPS 测试 |
| 3 | `e626f67` | 静态 WebP 转透明 PNG、离线批处理、重名及失败保护 |
| 4 | `cdaa379` | Win32 中文界面、缩略图、多选、网络设置、后台任务与取消 |

当前便携目录是 `dist/TGSticker/`。使用 `--strip` 安装后，CLI 为 1,553,422 字节，GUI 为 1,653,774 字节。`dist/TGSticker-0.4.0-win64.zip` 为 1,586,923 字节，含两个程序、示例配置、README 和许可证。导入表仅含 Windows 系统库及 UCRT。构建目录、下载缓存和发布包均被 Git 忽略，换机后需要重新构建。

## 2. 构建环境与复现

已验证 Windows 11 25H2 x64、PowerShell 7、MinGW-w64 14 UCRT、GCC 16.2.0、CMake 4.4.4、Ninja 1.13.2。主工具链位于 `D:\runtime\mingw64-GCC\bin`，有 G++ 和 windres。前次未检测到 MSVC、独立 Microsoft Windows SDK、Clang 或 WSL。现有 MinGW 头文件和导入库足以构建 GUI。

Windows 依赖由 [windows-deps.cmake](../cmake/windows-deps.cmake) 固定源码版本并校验 SHA-256。当前使用 curl 8.24.0、cJSON 1.7.19、libwebp 1.6.0、libpng 1.6.59、zlib 1.4。全部安装在项目内 `build-deps/prefix/`，现有缓存可直接复用。只有缺失或需要重建时才运行 `cmake -P cmake/windows-deps.cmake`。无网络时可先把脚本指定的五个压缩包放到 `build-deps/`。普通 CMake 配置不下载依赖。

在仓库根目录用 PowerShell 执行。已有三个构建目录可直接增量构建，平时只运行与改动相关的一组。

```powershell
cmake --build build-cli-only
ctest --test-dir build-cli-only -j 6 --output-on-failure

cmake --build build-gui
ctest --test-dir build-gui -j 6 --output-on-failure

cmake --build build-gui-release
ctest --test-dir build-gui-release -j 6 --output-on-failure
```

如需从干净目录复现，先执行以下配置，再执行上面的构建和测试。GUI 的完整回归依赖本机 Python 3.9+ 和 OpenSSL 命令行，普通用户及默认 CLI 测试无需安装它们。

```powershell
cmake -S . -B build-cli-only -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DTG_BUILD_GUI=OFF -DTG_ENABLE_ANIMATION=OFF -DTG_TEST_HTTPS=OFF

$gui = @('-DTG_BUILD_GUI=ON', '-DTG_ENABLE_ANIMATION=OFF', '-DBUILD_TESTING=ON',
         '-DTG_TEST_HTTPS=ON', '-DTG_OPENSSL=D:/runtime/git/ucrt64/bin/openssl.exe')
cmake -S . -B build-gui -G Ninja -DCMAKE_BUILD_TYPE=Debug @gui
cmake -S . -B build-gui-release -G Ninja -DCMAKE_BUILD_TYPE=Release '-DCMAKE_C_FLAGS=-Werror -fanalyzer' @gui
```

验收后用 `cmake --install build-gui-release --prefix dist/TGSticker --strip` 安装。打包前核对目录清单、许可证和 DLL，排除真实配置、下载文件与测试程序。旧的 `build`、`build-release` 和 `build-test-release` 可能仍保留早期产物，勿据此判断当前版本。

### 已解决的构建问题

- Windows 使用精简的静态 libcurl 和 Schannel，仅编入 HTTP/HTTPS。工具链自带的 libcurl DLL 有额外依赖，不用于发布。WebP 优先链接解码库 `libwebpdecoder.a`。
- Windows 下 zlib 1.4 的静态库为 `libzs.a`。依赖脚本向 libpng 显式传入该路径，顶层 CMake 也单独查找。更换编译器时分开构建依赖和项目，避免混用缓存。
- 本机 GCC 自动插入 `default-manifest.o`。GUI 的 CMake 通过目标专用的 `-B` 路径提供自定义清单，避免资源冲突。保留 Common Controls v6 和 PerMonitorV2 声明。
- Linux 优先使用发行版开发库。Ubuntu 可准备 libcurl4-openssl-dev、libcjson-dev、libwebp-dev、libpng-dev 和 zlib1g-dev。无桌面环境必须能独立构建和运行 CLI。平台特有的路径、线程及进程处理放在平台层，核心字符串用 UTF-8，Win32 边界转 UTF-16。
- 沙箱可能阻止回环连接和写入 `.git`。若 HTTPS 测试提示代理不可达且模拟服务没有收到连接，先核对运行权限。不要关闭 TLS 验证。Git for Windows 中使用上面列出的 `ucrt64` 版 OpenSSL。

## 3. 代码入口与必须保持的行为

**调用路径。** `src/cli/main.c` 的 `run_cli()` → `execute()`。本地 `convert` 在读取凭据和创建网络会话之前进入 `tg_convert()`。下载通过 `tg_open()`、`tg_get_set()`、`tg_download()`，随后释放列表和会话。公共接口在 `include/tgsticker.h` 和 `include/tg_download.h`。CLI 与 GUI 直接链接静态库 `sticker_core`。核心库只返回结果并调用回调，不打印、不弹窗、不退出进程。

**网络与凭据。** `src/core/http.c` 统一设置代理、证书校验、超时、重试和取消。手动代理必须覆盖 `NO_PROXY` 且失败不直连。所有 Telegram 请求固定 HTTPS 目标并拒绝重定向。429 遵循 `retry_after`，重试耗尽后停止该批请求。CLI 读取 `TG_BOT_TOKEN`，手动代理认证另用 `TG_PROXY_USER` 和 `TG_PROXY_PASSWORD`。GUI 在内存中保存凭据，更换代理地址时清空原代理认证。不要把凭据、认证头和完整请求地址放入日志、截图、配置或提交。

**媒体与落盘。** 重点阅读 `src/core/convert.c`、`convert.h`、`png.c`、`download.c` 和 `src/platform/files.c`。本地转换和下载共用 `tg_format()`、`tg_write_output()`、`tg_save()`。下载默认 original，离线默认 auto。静态默认 PNG，动画默认 GIF。动画组件缺失时保留原件并报告未完成。单项不支持返回 8，混合结果返回 7，取消返回 130。离线转换始终保留源文件，目录只处理一层。保留原始编号、同目录独占临时文件、取消清理以及跳过、覆盖和重命名策略。

静态路径限制单文件 20 MiB、单边 4096、总像素 4,194,304。PNG 使用非预乘 RGBA。WebP 像素用 `WebPFree()` 释放，PNG 字节由调用方 `free()`。预览使用白底合成，不可复用为透明输出。新增动画需独立限制解压量、帧数、像素和累计工作量。

**窗口与线程。** `src/gui/win32/` 下的 `main.c` 提供 `wWinMain` 和消息循环，`window.c` 负责命令与任务生命周期，`controls.c` 负责布局和复选框，`worker.c` 负责工作线程，`preview.c` 用 libwebp 和 WIC 解码 WebP/JPEG。最多预览前 200 张，仍能下载全部。主线程复制任务参数，工作线程独占网络会话并投递 WM_TG_* 消息。列表传给窗口后工作线程只读，位图投递成功后归主线程。取消使用原子标志，关闭时等完成通知后再销毁窗口。后续子进程也必须纳入该流程。

## 4. 已验证范围与未测项

- 第四阶段最终结果为独立 CLI Release 46/46，启用 GUI 和本地 HTTPS 测试的 Debug、Release 各 49/49。已验证代理隔离、错误脱敏、下载与回退、中文路径、透明 PNG、重名及取消保护。512×512 梯度样本转换前后解码的 RGBA 哈希一致。
- `tests/local_https.py` 仅在回环地址模拟 HTTPS 和 CONNECT，证书与凭据临时生成。只有独立测试目标编入 `TG_LOCAL_TEST`。生产程序不得引入可改写 Telegram 地址或替换证书的测试入口。
- `tests/test_gui.c` 使用隐藏窗口验证缩略图、多选、模拟 DPI 变化及慢请求期间取消和关闭。便携 GUI 已独立启动，代理、格式和冲突默认值分别为自动、原件、跳过，退出码 0。
- 未进行真实 Telegram 联调、物理多屏切换、Windows 10、MSVC、Clang、Ubuntu Server、Linux ARM64 或 macOS ARM64 实测。真实联调必须单独启用。不要将设计目标视为测试结果。

### 快速排查与手工验证

只改转换代码时，可先执行以下命令检查现有静态路径，无需账号。若只改 GUI，可先运行 `ctest --test-dir build-gui -R '^gui[.]' --output-on-failure`。需要查阅失败细节时，优先定位对应构建目录里的 `Testing/Temporary/LastTest.log`。

```powershell
ctest --test-dir build-cli-only -R 'core[.]png|cli[.]convert_files|core[.]files' --output-on-failure
.\build-cli-only\tgsticker.exe convert .\tests\alpha.webp --format png --output .\build-cli-only\demo
```

预期生成 `demo/alpha.png`，再次执行默认跳过。样本是 4×2 无损 WebP，`tests/test_png.c` 记录了全部 32 个 RGBA 字节。新增动画测试时建议保留这种可直接核对的预期值，并覆盖首帧、末帧、越界编号以及半透明边缘。测试通过后仍应检查退出码、stdout 与 stderr 是否符合 CLI 约定。

## 5. 第五阶段待确认事项

当前 `TG_ENABLE_ANIMATION=ON` 会在顶层 CMake 明确报错，这是预留开关。尚未引入 rlottie。已安装 FFmpeg/FFprobe 8.1 Full Build，具备 libvpx-vp9、GIF、调色板和 Alpha 处理能力。本机构建为 GPLv3 或更高版本，单个可执行文件约 213 MiB。优先评估可选外部调用，暂未决定捆绑分发。

1. 先比较 rlottie C 接口及可验证替代方案。核对 C++ 运行时、构建方式、许可证、TGS 特性覆盖、透明像素顺序和预乘处理。自有代码保持 C17。可复用 zlib 做有上限的 gzip 解压。
2. 设计逐帧处理，避免缓存整段动画。验证 WebM VP9 解码是否保留透明通道。外部 FFmpeg 仅处理受控本地输入，使用平台进程接口和独立参数，不拼接 shell 命令。取消时只终止本次任务创建的子进程，释放管道和临时文件。
3. 核对 `src/cli/args.c`、`main.c`、配置校验、GUI 格式选项和核心库中的未实现分支。已有 `--frame`、`--size`、`--fps` 解析，尚未接通动画处理。保持 GUI、动画开关独立，关闭动画时不查找、不下载、不链接相关依赖。
4. 优先验收 TGS、WebM 转 GIF 和指定帧 PNG。使用本地可复现样本验证尺寸、帧数、时长、循环、透明背景、损坏输入、缺少组件、取消与失败清理。说明 GIF 调色板、二值透明和时间精度限制。之后再扩展 APNG 与动态 WebP。并发、代理扩展和跨平台发布回归留到第六阶段。

## 6. 会话与提交约定

按需读取相关源码和最近失败日志。优先增量构建，先跑相关测试，阶段结束再完整回归。只输出摘要和必要的诊断。中断后先核对 Git 状态、最近构建日志与测试结果，避免重复下载依赖或全盘扫描。

每阶段通过后更新 README、LEARNING 和本文，记录实际命令、测试证据、未测项及关键决策。只暂存本任务文件，检查 `git diff --cached --check` 和暂存清单后本地提交，不推送。此前机器未配置提交身份，使用单次 `git -c user.name=Codex -c user.email=codex@localhost commit`，未更改全局配置。

### 新会话启动语

> 继续开发当前目录的 TGSticker。请完整阅读 TGSticker-Codex.md 和 docs/HANDOFF.md，沿用已确认的技术方案。第四阶段已完成，请先评估第五阶段动画扩展的方案、依赖兼容性与风险，等我确认再开始开发。按需读取相关文件，复用现有构建目录，避免重复扫描和冗长日志。请使用简体中文。
