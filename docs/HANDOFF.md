# TGSticker 开发交接

**当前基线为 v0.6.0-dev。TGS 和 WebM 转 GIF、PNG 均归属第五阶段动画扩展，第六阶段发布尚未开始。**

新会话先完整阅读 [开发任务书](../TGSticker-Codex.md) 和本文，使用简体中文交流。用户确认继续第五阶段 TGS 转换，rlottie 静态链接到 tg-render。FFmpeg 使用外部程序，缺失时由 CLI 和 GUI 提示。使用说明见 [README](../README.md)，源码路线见 [LEARNING](LEARNING.md)。

## 1. 从哪里继续

仓库根目录为 `D:\project\TGSticker`，本地分支为 `main`。以下哈希标记功能基线，后续可能另有文档提交。恢复时先运行 `git status -sb` 和 `git log -6 --oneline`，保留用户修改，不要把仓库重置到这些提交。

| 阶段 | 提交 | 已完成的能力 |
| ---|---|---|
| 1 | `09b5a9d` | C17 核心库、CLI、贴纸链接校验、编号选择和 CTest |
| 2 | `9e65021` | 配置、网络诊断、代理、列表、串行原件下载、本机 HTTPS 测试 |
| 3 | `e626f67` | 静态 WebP 转透明 PNG、离线批处理、重名及失败保护 |
| 4 | `cdaa379` | Win32 中文界面、缩略图、多选、网络设置、后台任务与取消 |
| 5 | `969136a` | WebM 转 GIF 和 PNG、外部 FFmpeg 调用 |
| 5（续） | `v0.6.0-dev` | TGS 转 GIF 和 PNG、独立渲染进程、逐帧管道 |

当前第五阶段开发包为 `dist/TGSticker-0.6.0-dev-win64.zip`，2,273,086 字节。安装目录与 ZIP 同名。CLI 1,571,854 字节，GUI 1,673,742 字节，tg-render 1,645,070 字节。导入表仅有系统库和 UCRT。已核对包含 rlottie 许可，不含 FFmpeg、FFprobe 或测试程序。

上一版第五阶段便携目录为 `dist/TGSticker-0.5.0-dev-win64/`，压缩包为同名 ZIP。CLI 1,562,638 字节，GUI 1,663,502 字节，ZIP 1,597,536 字节。已核对导入表仅有 Windows 系统库和 UCRT。包中无 FFmpeg、FFprobe 和测试程序。

第四阶段便携目录是 `dist/TGSticker/`。使用 `--strip` 安装后，CLI 为 1,553,422 字节，GUI 为 1,653,774 字节。`dist/TGSticker-0.4.0-dev-win64.zip` 为 1,586,923 字节，含两个程序、示例配置、README 和许可证。导入表仅含 Windows 系统库及 UCRT。构建目录、下载缓存和发布包均被 Git 忽略，换机后需要重新构建。

## 2. 构建环境与复现

已验证 Windows 11 25H2 x64、PowerShell 7、MinGW-w64 14 UCRT、GCC 16.2.0、CMake 4.4.4、Ninja 1.13.2。主工具链位于 `D:\runtime\mingw64-GCC\bin`，有 G++ 和 windres。前次未检测到 MSVC、独立 Microsoft Windows SDK、Clang 或 WSL。现有 MinGW 头文件和导入库足以构建 GUI。

Windows 依赖由 [windows-deps.cmake](../cmake/windows-deps.cmake) 固定源码版本并校验 SHA-256。当前使用 curl 8.24.0、cJSON 1.7.19、libwebp 1.6.0、libpng 1.6.59、zlib 1.4。全部安装在项目内 `build-deps/prefix/`，现有缓存可直接复用。只有缺失或需要重建时才运行 `cmake -P cmake/windows-deps.cmake`。无网络时可先把脚本指定的五个压缩包放到 `build-deps/`。普通 CMake 配置不下载依赖。

在仓库根目录用 PowerShell 执行。第四阶段已有三个构建目录可直接增量构建，平时只运行与改动相关的一组。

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

## 5. 第五阶段动画扩展

### WebM 子阶段（v0.5.0-dev）

Windows 11 x64 延续原有 MinGW、静态依赖和 Ninja。新增独立目录，不需要重建依赖。以下为历史版本的构建记录，仅在 v0.5.0-dev 对应源码使用。

```powershell
cmake -S . -B build-animation -G Ninja -DCMAKE_BUILD_TYPE=Release -DTG_BUILD_GUI=ON -DTG_ENABLE_ANIMATION=ON -DBUILD_TESTING=ON -DTG_TEST_MEDIA=ON -DTG_TEST_HTTPS=ON '-DTG_OPENSSL=D:/runtime/git/ucrt64/bin/openssl.exe' '-DCMAKE_C_FLAGS=-Werror -fanalyzer'
cmake --build build-animation -j 6
ctest --test-dir build-animation -j 6 --output-on-failure
cmake --install build-animation --prefix dist/TGSticker-0.5.0-dev-win64 --strip
python tests/webm.py dist/TGSticker-0.5.0-dev-win64/tgsticker.exe
```

- 动画版 54/54，关闭动画的 CLI 46/46，GUI Debug 和 Release 各 49/49。沙箱拦截回环连接时测试服务没有请求记录，在沙箱外用临时证书和模拟代理重跑通过。已对安装后的 CLI 重跑媒体测试。未使用真实 Telegram 账号，未实测其他操作系统或编译器。
- 默认 TG_ENABLE_ANIMATION=OFF。开启时只新增自有 C17 源码。TG_TEST_MEDIA 是可选的开发测试，依赖 Python、FFmpeg 和 FFprobe。本机验证版本为 8.1 Full Build。Windows 运行时先检查程序目录，再检查 PATH 的本地绝对目录。只在实际请求 WebM 转换时启动 FFmpeg。
- 入口为 `tg_encode()` → [webm.c](../src/core/webm.c) → [process.c](../src/platform/process.c)。FFmpeg 强制 Matroska 输入、libvpx-vp9 解码及 pipe 协议，标准流重定向到自动清理的文件。子进程使用精简环境，取消或 60 秒超时后终止并回收。保留 20 MiB 输入限制，设置解码像素上限、300 帧 GIF 上限和 32 MiB 输出限制。GIF 逐帧生成调色板。PNG 默认取首帧，用户帧号从 1 开始。
- [媒体测试](../tests/webm.py) 验证尺寸、帧数、时长、循环、逐帧透明区域、缩放、帧率、首末帧、越界、损坏、重名和未安装 FFmpeg。测试专用慢进程只生成在构建目录的 tests/isolated，检查取消与凭据隔离。模拟下载覆盖保留原件、成功后不留原件、重复跳过，以及 GUI 的缺失提示和实际 GIF 输出。
- 手工验证可按 LEARNING 末节运行两条命令。GUI 可在「透明 PNG」选择帧号，在「动态 GIF」调整帧率，留空保留默认值。不同 FFmpeg 构建可能缺少必要解码器或滤镜。GIF 二值透明和时间精度限制见 README。

### TGS 子阶段（v0.6.0-dev，仍属第五阶段）

仅首次或依赖缺失时运行 `cmake -P cmake/rlottie.cmake`。本机已在 build-deps 缓存上游压缩包，固定 Samsung/rlottie 提交 ea06d2f29ba01b8d06c00a838d107f5e484ae59b。校验 SHA-256 后在构建副本中调整 CMake 版本、MinGW 静态导入声明和链接参数，移除图像加载器与 stb，关闭线程、模块及缓存。用 Ninja 生成独立静态库。普通 CMake 配置不下载依赖。

```powershell
cmake -S . -B build-tgs -G Ninja -DCMAKE_BUILD_TYPE=Release -DTG_BUILD_GUI=ON -DTG_ENABLE_ANIMATION=ON -DTG_ENABLE_TGS=ON -DBUILD_TESTING=ON -DTG_TEST_MEDIA=ON -DTG_TEST_HTTPS=ON '-DTG_OPENSSL=D:/runtime/git/ucrt64/bin/openssl.exe' '-DCMAKE_C_FLAGS=-Werror -fanalyzer'
cmake --build build-tgs -j 6
ctest --test-dir build-tgs -j 6 --output-on-failure
cmake --install build-tgs --prefix dist/TGSticker-0.6.0-dev-win64 --strip
python tests/tgs.py dist/TGSticker-0.6.0-dev-win64/tgsticker.exe dist/TGSticker-0.6.0-dev-win64/tg-render.exe
python tests/webm.py dist/TGSticker-0.6.0-dev-win64/tgsticker.exe
```

- Windows 11 x64 实测 build-tgs 非 HTTPS 55/55，沙箱外回环 HTTPS 2/2。build-tgs-cli 关闭 GUI、媒体测试和 HTTPS 后 52/52，build-animation 关闭 TGS 后 54/54，build-cli-only 46/46，build-gui 和 build-gui-release 各 49/49。安装后的 CLI 通过两项媒体脚本。无真实 Telegram 账号联调，无其他平台实测。
- [tgs.c](../src/core/tgs.c) 负责有界 gzip 解压和元数据检查。[tg-render](../src/render/main.c) 与 CLI、GUI 同目录。它通过 rlottie C API 逐帧渲染，输出非预乘 RGBA。提帧复用 libpng，GIF 通过匿名管道连接 FFmpeg。父进程可在渲染器阻塞时取消并回收两个子进程。Windows Job Object 限制渲染进程内存为 512 MiB。子进程隔离故障，不提供完整安全沙箱。
- [TGS 验收脚本](../tests/tgs.py) 检查缺失组件、中文路径、透明像素、首末帧、越界、缩放、损坏数据和解压限制。自制 5 帧样本为 64×32、1 秒，标准尺寸派生样本为 512×512、60 fps、180 帧、3 秒，降到 30 fps 后为 90 帧。模拟 HTTPS 还覆盖 CLI 下载回退和 GUI 混合下载。按 LEARNING 末节手工提取第 5 帧并查看 GIF 循环。非标准动画特性和真实贴纸包覆盖率尚未验证。

后续仍属第五阶段的扩展有 APNG、动态 WebP。并发、代理扩展和跨平台发布回归归第六阶段。

## 6. 会话与提交约定

按需读取相关源码和最近失败日志。优先增量构建，先跑相关测试，阶段结束再完整回归。只输出摘要和必要的诊断。中断后先核对 Git 状态、最近构建日志与测试结果，避免重复下载依赖或全盘扫描。

每阶段通过后更新 README、LEARNING 和本文，记录实际命令、测试证据、未测项及关键决策。只暂存本任务文件，检查 `git diff --cached --check` 和暂存清单后本地提交，不推送。此前机器未配置提交身份，使用单次 `git -c user.name=Codex -c user.email=codex@localhost commit`，未更改全局配置。

### 新会话启动语

> 继续开发当前目录中的 TGSticker 项目。先完整阅读 TGSticker-Codex.md 和 docs/HANDOFF.md。第五阶段已完成 TGS 和 WebM 转 GIF 与指定帧 PNG，使用同目录的 tg-render 和外部 FFmpeg。第六阶段发布尚未开始。先核对 Git 状态并确认下一步范围。按需读取源码，复用构建目录，使用简体中文交流。
