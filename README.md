# TGSticker 0.6.2-dev

**简体中文** · [English](README_EN.md)

TGSticker 提供跨平台命令行工具和可选的 Windows 原生界面。两者共用同一个 C17 核心库，支持网络诊断、贴纸列表、原件下载、静态 WebP 转透明 PNG 和可选的 WebM 和 TGS 转换。离线批处理请使用命令行。

[Windows 图形界面](#windows-图形界面) · [命令行](#windows-快速使用) · [离线转换](#离线转换) · [配置与代理](#配置与代理) · [构建与测试](#从源码构建) · [许可证](#许可证)

TGSticker 是独立开源项目，与 Telegram 官方无隶属关系。Windows 11 x64 已实测。Linux 和 macOS 的 CLI 构建说明尚待实机验证。

**隐私与内容使用**　下载通过 Telegram Bot API 获取贴纸。请使用自己的 Bot Token，只处理有权下载、转换和分享的内容。不要把凭据放入命令行参数、配置、截图或问题报告。使用代理前请确认其来源可信。离线 `convert` 不需要账号或网络。

## Windows 图形界面

解压含 GUI 的便携包，双击 `tgsticker-gui.exe`。界面使用 Win32 Unicode 和系统控件，建议 Windows 10 1607 及以上版本。

1. 在顶部输入贴纸链接或短名称。展开「网络设置」后可载入 JSON 配置，也可以直接选择自动代理、手动代理或强制直连。手动模式按地址前缀识别协议，将用户名、密码与代理地址分开填写。换地址后需要重新填写代理凭据。
2. 点击「测试连接」检查网络、代理隧道和 TLS。留空 Bot Token 会跳过认证。要解析贴纸包，请在密码框输入自己的 Token。GUI 不从环境变量自动填入凭据，不保存密码或 Token，也不会将配置写回磁盘。
3. 点击「解析」或在链接框按 Enter。列表默认全选，点击缩略图、编号或复选框可切换勾选，也可以用全选、反选和清空。下载以复选框为准。更改链接或 Token 后需重新解析。
4. 选择格式、同名策略和保存目录，再点击「下载选中」。建议使用「浏览」指定绝对路径。下载后的子目录使用贴纸包短名称。静态贴纸可导出透明 PNG。启用对应组件时，WebM 和 TGS 可选「动态 GIF」或「透明 PNG」。最长边、帧率和帧号留空即可使用默认值。混合包建议选「自动」。
5. 加载预览时可以先勾选，点「取消」可停止预览并保留已解析的列表。下载期间取消会保留已提交的文件。任务运行中关闭窗口会先请求取消，等待后台任务释放资源再退出。

为限制内存和代理流量，最多加载前 200 张的缩略图，单个预览文件限制 1 MiB，宽高均不超过 1024 像素。缺少预览的贴纸仍可按编号下载。遇到网络错误会暂停预览加载。缩略图只用于列表显示，不会替代原件。

## 离线转换

在便携目录打开 PowerShell，换成自己的文件或目录路径。convert 保留源文件，不读取 Token，不创建网络会话。原件下载和静态转换无需 FFmpeg。

```powershell
.\tgsticker.exe convert ".\样本.webp" --format png
.\tgsticker.exe convert ".\贴纸目录" --format png --output ".\透明 PNG" --on-conflict rename
```

第一条命令在源文件旁生成 `样本.png`。第二条命令只处理指定目录的第一层，忽略子目录、链接和无关扩展名。已有文件默认跳过，`rename` 追加序号，`overwrite` 在临时文件写入成功后替换。批量任务逐项报告进度，某个文件损坏时仍继续处理其余文件。

静态 WebP 按原尺寸输出 8 位 RGBA，保留透明与半透明像素。单文件输入上限 20 MiB，宽高各不超过 4096 像素，总像素不超过 4,194,304。

### WebM、TGS 转 GIF 和 PNG

v0.6.2-dev Windows 便携包已启用 WebM 和 TGS 转换。请保留与主程序同目录的 `tg-render.exe`，这是内置的 TGS 渲染组件。TGS 提取 PNG 无需 FFmpeg。生成 GIF 和解码 WebM 需要另外安装 FFmpeg，包内不含 FFmpeg。使用带 libvpx-vp9、palettegen、paletteuse、GIF 和 PNG 编码器的 FFmpeg，已验证 8.1 Full Build。Windows 优先使用程序目录的 `ffmpeg.exe`，其次查找 PATH 中的本地绝对路径。Linux 和 macOS 使用 PATH。请仅使用可信的程序目录和 FFmpeg 来源。更改系统 PATH 后重新打开终端或 GUI。运行时无需 FFprobe。

```powershell
.\tgsticker.exe convert ".\样本.webm" --format gif
.\tgsticker.exe convert ".\样本.webm" --format gif --size 256 --fps 15 --output ".\缩小"
.\tgsticker.exe convert ".\样本.webm" --format png --frame 5
.\tgsticker.exe convert ".\样本.tgs" --format gif --size 512 --fps 30
.\tgsticker.exe convert ".\样本.tgs" --format png --frame 1
```

- 默认保留源时序和尺寸。TGS 和 WebM 的 `--size` 指定最长边（1–1024），按比例缩放。`--fps` 仅用于 GIF（1–60），`--frame` 仅用于显式 PNG（1–300，默认第 1 帧）。超出实际帧数会报错。
- TGS 仅处理 gzip 压缩的矢量动画。压缩文件最多 256 KiB，解压后最多 4 MiB，画布每边最多 1024 像素，帧率 1–60，最多 300 帧。外部图片和内嵌位图不受支持。部分非标准 Lottie 效果可能与 Telegram 显示不同。
- 输入面向 VP9 WebM 贴纸，解码像素上限设为 1,048,576。每个 GIF 最多 300 帧，输出须小于 32 MiB，转换超时 60 秒。需要系统临时目录可写。
- GIF 无限循环，每帧最多 256 色，透明度以 128 为阈值分为透明和不透明，帧延时精度为 10 毫秒，时长可能有舍入误差。要保留半透明像素请提取 PNG。
- 缺少 FFmpeg 时 CLI 在标准错误中提示，GUI 在任务结束时显示安装提示。程序不会自动安装组件。动态 WebP 暂仅支持保留原件。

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
    .\tgsticker.exe download example --select "1,3-5" --concurrency 4 --format original --output ".\我的贴纸"
    .\tgsticker.exe download example --format png --no-keep-original --output ".\透明 PNG"
} finally {
    Remove-Item Env:TG_BOT_TOKEN -ErrorAction SilentlyContinue
}
```

- 支持 1～64 个 ASCII 字母、数字、下划线组成的短名称，以及上面的 HTTPS 链接。链接可以有一个末尾斜杠，不接受查询参数和片段。
- 不指定 `--select` 会下载整包。编号从 1 开始，范围包含两端，重复编号自动去重。若编号超出实际总数会停止下载。
- 默认目录为 `./stickers/<包名>/`，保留原编号，如 `001.webp`。目录名碰到 Windows 保留名时加下划线。指定输出目录时请使用自己控制的普通目录，避免符号链接或目录联接。
- `--on-conflict skip` 默认跳过已有文件，`overwrite` 成功写好临时文件后再替换，`rename` 追加序号。按 Ctrl+C 取消。已提交文件保留。
- 结果写入 stdout，逐张进度和诊断写入 stderr。汇总按贴纸计数，同一张贴纸同时生成 WebP 和 PNG 只计一次。

| 格式 | 下载行为 |
| --- | --- |
| `original` | 默认原样保存，不做转换 |
| `png` | 静态贴纸转 PNG，WebM 或 TGS 提取一帧，默认同时保存原件。仅保留 PNG 可用 `--no-keep-original` |
| `gif` | WebM 或 TGS 转循环 GIF，静态 WebP 不支持此转换 |
| `auto` | 按配置选择静态与动画格式，静态默认 png，动画默认 gif |

下载时如果缺少所需组件或解码失败，即使指定了 `--no-keep-original` 也会保留原件，并将该项计为未完成。若想批量下载混合包并只转换静态贴纸，请将配置文件中的 `convert.animated_format` 设为 `original`，使用 `download example --format auto --config ./config.json`。

## 配置与代理

可复制 config.example.json 为 config.json，使用 `--config ./config.json` 显式加载。相对路径按当前工作目录解释。命令行参数优先于配置，再使用内置默认值。配置必须是 UTF-8 JSON，最大 64 KiB，字段区分大小写，拒绝未知字段、重复字段和配置中的密码。

`download.keep_original` 默认为 true，可用 `--keep-original` 或 `--no-keep-original` 覆盖。`download.on_conflict` 也适用于离线转换。离线 convert 默认采用 auto，`convert.static_format` 支持 png 和 original，`convert.animated_format` 支持 gif、png 和 original。离线选择 original 时直接跳过该类源文件。

| 模式 | 选择方式 | 行为 |
| --- | --- | --- |
| auto | 默认 | 沿用 libcurl 的 HTTPS_PROXY、ALL_PROXY、NO_PROXY 等环境规则，不读取 Windows PAC |
| manual | `-x http://127.0.0.1:7890` 或 `--proxy` | 所有请求使用指定代理，覆盖 NO_PROXY，代理失败时禁止直连 |
| direct | `--no-proxy` | 忽略环境代理，强制直连 |

### 手动代理

在 GUI 的「网络设置」选择「手动代理」，或通过 CLI 的 `-x` 指定地址。也可以在配置文件中将 `network.proxy_mode` 设为 `manual`，在 `network.proxy_url` 填写同样的地址。协议前缀使用小写，主机可填写域名、IPv4 或方括号括起的 IPv6。端口必填，取值 1–65535。

| 协议 | 示例地址 | 工作方式 |
|---|---|---|
| HTTP | `http://127.0.0.1:7890` | 使用 HTTP CONNECT 建立隧道 |
| HTTPS | `https://proxy.example.com:8443` | 先验证代理证书，再建立 CONNECT 隧道并验证 Telegram 证书 |
| SOCKS5 | `socks5://127.0.0.1:1080` | 本机解析目标域名，将 IP 发给代理 |
| SOCKS5H | `socks5h://[::1]:1080` | 将目标域名交给代理解析 |

如果本机无法解析 Telegram 域名，而代理可以解析，选 SOCKS5H。使用域名指定代理时，本机仍需解析代理自身的地址。HTTPS 代理要求 libcurl 支持该能力，缺失时返回 8。Windows 便携包已验证支持。各协议在访问 Telegram 时均保留目标 HTTPS 证书及主机名检查。

以下端口只是示例，请按本机代理设置替换。无 Token 时可用 `check` 测试连接、代理隧道和 TLS。手动模式的检查结果会显示代理协议。

```powershell
.\tgsticker.exe check -x socks5h://127.0.0.1:1080
.\tgsticker.exe check -x socks5://127.0.0.1:1080
.\tgsticker.exe download example -x http://127.0.0.1:7890 --format auto
```

认证信息请通过 GUI 独立输入框或 CLI 环境变量 `TG_PROXY_USER`、`TG_PROXY_PASSWORD` 提供，禁止写入代理 URL 或配置文件。HTTP 和 HTTPS 代理使用 Basic 认证，SOCKS5 和 SOCKS5H 支持免认证及用户名密码认证，用户名和密码各不超过 255 字节。使用 HTTP 或 SOCKS 代理时，代理凭据本身没有 TLS 保护，只在可信的本机或受保护的网络上使用。更换 GUI 代理地址会清空两项凭据。

`--connect-timeout` 默认 10 秒，`--timeout` 默认每次传输 60 秒，两者取值 1～86400。`--retry` 默认 3 次，取值 0～10。遇到 429 按 retry_after 等待，超过 300 秒时报告限流并停止该请求的重试。单次 API 响应上限 2 MiB，单个原件 20 MiB。

### 并发下载

CLI 使用 `--concurrency 4`，JSON 使用 `network.concurrency`，GUI 在「网络设置 → 下载并发」中选择。范围 1～8，默认 1。命令行参数覆盖配置文件。此设置仅影响下载贴纸，列表、缩略图、连接测试和离线转换不受影响。

程序按批并发获取文件路径和原件，整批网络请求结束后按原编号逐张转换、保存并报告进度。慢请求会让同批进度暂时停住。并发 8 时原件数据最多占 160 MiB，网络库、解码和子进程还需额外内存。内存有限或频繁触发限流时可调低并发数。

遇到 429 时，程序先等待已发出的请求结束，再按本轮最长等待时间重试失败项。限流重试耗尽、认证失败或网络故障无法恢复时，停止后续批次并丢弃当前批尚未提交的数据。之前已保存的文件保留，可用默认跳过策略重新下载。

## 退出码与排错

| 退出码 | 含义及检查方向 |
| --- | --- |
| 0 | 成功，已存在并跳过也算成功 |
| 1 | 内部错误，检查内存和运行环境 |
| 2 | 检查参数、配置文件或选择编号 |
| 3 | DNS、代理、TLS、超时或连接失败。407 请检查代理认证，证书错误请检查系统时间与证书信任 |
| 4 | 缺少 Token 或认证失败 |
| 5 | Telegram API、响应格式、远端文件路径或文件头错误 |
| 6 | 文件损坏、尺寸超限、目录或写入失败 |
| 7 | 只有部分贴纸处理成功 |
| 8 | 功能或组件不可用 |
| 130 | 主动取消 |

## 从源码构建

从源码仓库根目录执行下列命令。干净克隆不含第三方库、构建缓存或发行包。需要 C17 编译器、CMake 3.20+、libcurl 7.62+（含 HTTPS 和代理支持）、cJSON、libwebp、libpng 1.6 和 zlib。默认不查找 GUI、动画组件或测试服务。以下命令使用 Ninja，CTest 随 CMake 提供。

### Windows x64

在源码根目录使用已加入 PATH 的 MinGW-w64 GCC 和 Ninja。依赖脚本会获取 curl 8.24.0、cJSON 1.7.19、libwebp 1.6.0、libpng 1.6.59 和 zlib 1.4，检查 SHA-256 并在 build-deps 中构建静态库。TLS 使用 Schannel，WebP 只链接解码器。离线时可提前将脚本指定的五个源码压缩包放入该目录。普通项目配置和编译不会下载依赖。

```powershell
cmake -P cmake/windows-deps.cmake
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Debug -DTG_BUILD_GUI=OFF -DTG_ENABLE_ANIMATION=OFF -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build-release
cmake --install build-release --prefix dist/cli --strip
```

Windows 参考构建的安装目录包含项目许可证、第三方声明、五个依赖的许可资料及 MinGW 运行库声明。程序使用 Windows 系统库和 UCRT，无需随包附带其他 DLL。不要混用不同编译器产生的静态库。

### Windows 可选 GUI

准备好前述依赖后，另建构建目录。开启 GUI 后同时生成两个程序，默认构建仍只生成 CLI 和已启用的测试。GUI 额外使用系统自带的 Common Controls、WIC 和文件选择器。MinGW 需要 windres。

```powershell
cmake -S . -B build-gui -G Ninja -DTG_BUILD_GUI=ON -DTG_ENABLE_ANIMATION=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build-gui
ctest --test-dir build-gui --output-on-failure
cmake -S . -B build-gui-release -G Ninja -DTG_BUILD_GUI=ON -DTG_ENABLE_ANIMATION=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-gui-release
cmake --install build-gui-release --prefix dist/gui --strip
```

手工验收时可先在空 Token 下测试代理，再用自己的测试包尝试只勾选第 1、3 张、保存到含空格的中文目录、调整窗口大小和跨屏移动。若要完全离线，请使用下方的模拟服务测试。

### 启用 WebM 和 TGS 转换

Windows 先按上文运行基础依赖脚本。旧版 rlottie 缓存需要重新运行下方第一条命令，以补齐 AUTHORS 和 MPL 对应源码。安装到新的空目录，避免不同配置的程序和许可文件混在一起。

```powershell
cmake -P cmake/rlottie.cmake
cmake -S . -B build-tgs -G Ninja -DCMAKE_BUILD_TYPE=Release -DTG_BUILD_GUI=ON -DTG_ENABLE_ANIMATION=ON -DTG_ENABLE_TGS=ON
cmake --build build-tgs
ctest --test-dir build-tgs --output-on-failure
cmake --install build-tgs --prefix dist/full/TGSticker-0.6.2-dev-win64 --strip
```

只需 WebM 时跳过第一条命令并设置 `-DTG_ENABLE_TGS=OFF`。启用 TGS 时需要开启动画并准备同一工具链的 C++ 编译器。依赖脚本从 [Samsung/rlottie](https://github.com/Samsung/rlottie) 获取固定提交，校验 SHA-256，关闭模块、线程和缓存，移除图片加载代码。静态库安装在 `build-deps/rlottie-prefix/`，只链接到独立渲染器。随包许可见 `licenses/rlottie/`。离线构建可将脚本指定的源码压缩包预先放在 `build-deps/` 下。

GUI 开关独立。无桌面环境使用 `-DTG_BUILD_GUI=OFF`。构建无需 FFmpeg。可选的 `-DTG_TEST_MEDIA=ON` 添加真实媒体验收，需要 Python 3.9+、FFmpeg 和 FFprobe。使用下方回环测试时可同时开启媒体测试。

### Linux 和 macOS

先准备系统开发库，例如 Ubuntu 的 libcurl4-openssl-dev、libcjson-dev、libwebp-dev、libpng-dev、zlib1g-dev。未在这些平台实测。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/tgsticker --help
```

### 测试与学习

默认 CLI 离线测试不需要账号。启用 GUI 后增加隐藏窗口测试 gui.window。可选的 TG_TEST_HTTPS 会运行 local.https，启用 GUI 时还会运行 gui.https。测试服务需要开发机上的 Python 3.9+ 和支持 -addext 的 OpenSSL 命令行。它只使用本机回环地址、临时证书和虚构凭据。生产程序不接受测试端点或测试 CA。若 OpenSSL 不在 PATH，请附加 `-DTG_OPENSSL=完整可执行文件路径`。

```powershell
cmake -S . -B build -DTG_TEST_HTTPS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

验证环境为 Windows 11 x64、MinGW-w64 GCC 16.2.0、CMake 4.4.4、Ninja 1.13.2。GUI 版可在上述 build-gui 和 build-gui-release 目录分别启用 `-DTG_TEST_HTTPS=ON` 运行完整回环测试。Release 测试构建额外启用 GCC 的 `-Werror -fanalyzer`。未使用真实账号联调，未实测其他系统、编译器或物理多显示器。

源码仓库提供 [学习指南](docs/LEARNING.md)、[开发历史与手工验收](docs/HANDOFF.md)、[原始任务书](TGSticker-Codex.md) 和 [测试素材记录](tests/ASSETS.md)。便携包仅附使用说明和发行所需的许可资料。

## 许可证

TGSticker 自有代码、文档及自制测试样本按 [MIT License](LICENSE) 分发。Copyright (c) 2026 TGSticker contributors。

第三方组件按各自条款授权，详见 [第三方声明](THIRD_PARTY_NOTICES.md)。重发便携包时请保留 `LICENSE`、`THIRD_PARTY_NOTICES.md` 及完整的 `licenses/` 目录。含 TGS 渲染器的包在 `licenses/rlottie/src/vector/` 提供 MPL-2.0 插值实现的对应源码。FFmpeg 由用户单独安装。项目授权不涵盖通过 Telegram 下载的贴纸。
