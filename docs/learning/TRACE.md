# 实例追踪：从命令行到文件落盘

[返回十阶段学习路线](../LEARNING.md) · [构建说明](../../README.md#从源码构建)

以下示例使用 README 中的 `build` 目录。如果你沿用学习路线中的 `build-cli-only`，请同步替换程序和输出目录。先按 [README](../../README.md) 构建 CLI，再沿下载命令跟踪到原件落盘和透明 PNG 编码。离线练习可使用[自制测试样本](../../tests/ASSETS.md)。example 是占位名，真实下载需要自己的 Bot Token 和有效包名。只读源码或运行本地测试时无需账号。

```powershell
.\build\tgsticker.exe download https://t.me/addstickers/example --select "1,3-5"
```

## 1. 从程序入口找到参数

从 [main.c](../../src/cli/main.c) 的 `main()` 开始。Linux 和 macOS 直接将 `argc` 与 `argv` 传到 `run_cli()`。其中 argc 是参数数量，argv 指向一个字符串指针数组。

Windows 从 [windows.c](../../src/platform/windows.c) 的 `wmain()` 进入。这里用 UTF-16 接收参数，再转换成 UTF-8 交给同一个 `run_cli()`。函数末尾的 cleanup 会释放转换得到的每个字符串以及指针数组。试着对照循环想一想，如果第三次转换失败，需要释放几个字符串？

| 下标 | 参数 | 用途 |
| --- | --- | --- |
| 0 | 程序路径 | 启动的可执行文件 |
| 1 | download | 决定子命令 |
| 2 | 贴纸链接 | 待校验的输入 |
| 3 | --select | 带值选项 |
| 4 | 1,3-5 | 选择表达式 |

## 2. 区分借用和复制

进入 [args.c](../../src/cli/args.c) 的 `parse_args()`。调用方把局部变量 args 的地址传给它，因此函数可以填充这个结构体。

`args->selection = value` 只保存了指向原字符串的指针。它的有效期依赖 argv，解析函数不会释放这段内存。参数冲突会返回固定诊断文本，避免把输入中的敏感内容复制到错误输出。

## 3. 从链接中取出名称

[link.c](../../src/core/link.c) 的 `tg_parse_link()` 先识别 HTTPS 和指定主机，再检查路径、名称长度及字符集。这里不访问网络。

`tg_set_name` 的数组有 65 个字节。最长名称占 64 个字节，最后还需要一个空字符标记结尾。名称通过全部检查后才复制，所以结果不依赖原始链接的生命周期。

## 4. 把编号映射到数组

[selection.c](../../src/core/selection.c) 的 `read_index()` 使用 `const char **cursor`，以便把调用方手里的指针推进到分隔符。它在乘十之前检查上限，避免过大的十进制数发生回绕。

CLI 第一次调用 `tg_parse_selection()` 时传入空的输出指针。此时只扫描数字和分隔符，极大的范围也不会触发巨量分配。下载时会用实际包长度再调用一次。可以在 [test_selection.c](../../tests/test_selection.c) 中观察已知包长度时的行为。

| 用户编号 | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- |
| 数组下标 | 0 | 1 | 2 | 3 | 4 |
| 选择 1,3-5 | 是 | 否 | 是 | 是 | 是 |

重复的编号会把同一位置再次设为 true。按数组下标从小到大遍历，就能保持原始编号顺序。解析失败时，调用方必须丢弃可能只写了一部分的数组。

## 5. 沿着网络请求阅读代码

回到 `run_cli()`。把范围改成 5-3 会提前返回 2。语法正确时，`load_config()` 先调用 [config.c](../../src/core/config.c) 设置默认值、读取 JSON，再用命令行选项覆盖。注意 `retry_set` 单独记录是否传过重试次数，因为 0 也有意义。

`execute()` 向 `tg_open()` 传入配置和回调。会话借用配置，配置的生命周期必须覆盖所有请求。跟进 [telegram.c](../../src/core/telegram.c) 中的 `tg_get_set()`，它经由 `api()` 请求贴纸列表。cJSON 把响应解析成一棵树。程序复制需要保留的字段，再释放整棵树。此后访问贴纸列表不会引用已释放的 JSON 内存。

[http.c](../../src/core/http.c) 的 `tg_http()` 通过 `prepare()` 组装单个请求并控制重试。`configure()` 每次重置句柄后重新设置代理和 TLS。接收回调可能被调用多次，注意它如何根据剩余容量拒绝过大的响应。失败由 HTTP 层释放缓冲区，成功则交给调用方。调试时避免记录含凭据的请求地址。

## 6. 跟踪每张贴纸如何保存

[download.c](../../src/core/download.c) 的 `tg_download()` 根据实际总数生成布尔数组。选中第 3 张时保留原编号 003。已有文件按策略跳过，其他情况调用 `tg_fetch_batch()` 获取文件路径和原始字节。远端路径只用于请求，本地文件名由列表编号和媒体类型构成。

[files.c](../../src/platform/files.c) 的 `tg_save()` 独占创建同目录临时文件，写入并关闭，检查取消标记，最后才提交。查看 [test_files.c](../../tests/test_files.c) 中的回调，观察如何模拟最晚一次取消并验证旧成品仍在。下载结束后依次释放原件缓冲区、选择数组、贴纸列表和网络句柄。

## 7. 观察静态转换怎样复用下载逻辑

在仓库根目录运行下面的命令。测试样本是一个 4×2 的无损 WebP，输出文件在构建目录内，原件保持不变。

```powershell
.\build\tgsticker.exe convert .\tests\alpha.webp --format png --output .\build\demo
ctest --test-dir build -R "core.png|cli.convert_files" -V
```

在 [main.c](../../src/cli/main.c) 中跟进 `execute()`。它遇到 convert 就直接调用 [convert.c](../../src/core/convert.c) 的 `tg_convert()`，因此无需读取 Token 或创建网络句柄。单文件和目录模式都调用 `visit()`。目录模式下平台层负责枚举，核心库根据扩展名选择处理方式。每次只读取一个文件。

本地文件和网络收到的原始字节最终进入 [png.c](../../src/core/png.c) 的 `tg_webp_to_png()`。先用 `WebPGetFeatures()` 读尺寸和动画标志，再决定是否解码。宽高与像素总量都有限制，避免很小的压缩文件迫使程序分配巨大的像素缓冲区。

每个像素包含红、绿、蓝和透明度四个字节。样本中有一个像素是 `(210, 85, 7, 128)`。如果提前把颜色乘以透明度，红色就会降到约 105。写入 PNG 后显示程序还会按透明度合成背景，边缘就会偏暗。因此这里将原始 RGBA 直接交给 libpng。[test_png.c](../../tests/test_png.c) 重新解码成品，对比尺寸和全部 32 个像素字节。

注意两个缓冲区的释放方式。WebP 解码器返回的像素数组由 `WebPFree()` 释放。PNG 字节数组由程序自己分配，编码成功后交给调用方，写入结束再用 `free()` 释放。两种入口共用 `tg_write_output()` 和 `tg_save()`，所以重名、临时文件和取消逻辑保持一致。

## 8. 从 Win32 窗口进入同一个核心库

从 [GUI 入口](../../src/gui/win32/main.c) 的 `wWinMain()` 开始。它初始化 COM，在栈上创建 `gui_state`，然后创建主窗口。消息循环中 `GetMessageW()` 等待消息，`IsDialogMessageW()` 处理 Tab 等键盘导航，其余消息通过 `DispatchMessageW()` 交给窗口过程。窗口退出前，这份状态始终有效。

[window.c](../../src/gui/win32/window.c) 的 `window_proc()` 在 WM_CREATE 中把状态指针存入 GWLP_USERDATA。点击「解析」后，WM_COMMAND 进入 `start()`。主线程负责读取控件，把地址、凭据和配置复制到堆上的 `gui_job`，再用 `_beginthreadex()` 启动工作线程。下载时会从复选框生成按原编号排列的选择串，交给和 CLI 相同的 `tg_download()`。

[worker.c](../../src/gui/win32/worker.c) 的 `run_job()` 独占网络会话。工作线程用 `PostMessageW()` 通知主线程，自己不操作控件。请沿下面的顺序观察对象的所有权。

| 消息 | 主线程如何处理 |
| --- | --- |
| WM_TG_SET | 接收列表。工作线程在预览期间继续只读访问，完成前不能释放或替换它 |
| WM_TG_IMAGE | 接管单张位图，存入预览缓存。若消息投递失败，工作线程负责删除位图 |
| WM_TG_PROGRESS | 根据完成数和贴纸编号更新进度条及状态文字 |
| WM_TG_DONE | 等待线程返回，关闭线程句柄，释放任务结构和选择串 |

[窗口过程](../../src/gui/win32/window.c) 收到 WM_SIZE 后调用 [controls.c](../../src/gui/win32/controls.c) 的 `layout()` 重新布局。WM_DPICHANGED 还会触发字体和图标列表更新。列表只显示 [preview.c](../../src/gui/win32/preview.c) 生成的预览。WebP 使用 libwebp 解码，JPEG 使用 Windows WIC 解码。缩略图白底合成与透明 PNG 导出使用不同的缓冲区。

取消时，主线程通过 `InterlockedExchange()` 设置标志。核心库通过回调读取标志。关闭窗口也走这条路径，直到收到完成消息才销毁窗口，因此进行中的消息仍有接收者。可对照 [test_gui.c](../../tests/test_gui.c) 末尾的慢响应测试，观察取消与关闭的差别。

## 9. 用测试和 Git 验证理解

```powershell
ctest --test-dir build -R core.selection -V
ctest --test-dir build -R cli.bad_selection -V
git log --oneline
git show 09b5a9d:src/core/selection.c
git diff 09b5a9d HEAD -- src/cli/main.c
git status --short
```

第一个测试直接调用静态库。第二个测试启动完整 CLI，核对退出码和输出流。可以先预测输入 `5,2-4,2,3` 对应的五个布尔值，再到测试源码中核对。

## 从 WebM 到 GIF

以下命令假定已经按 README 启用动画并安装 FFmpeg。示例的构建目录是 `build-animation`，使用完整版时可改为 `build-tgs`。

```powershell
.\build-animation\tgsticker.exe convert .\tests\alpha.webm --format gif --size 32 --fps 10 --output .\build-animation\demo --on-conflict overwrite
.\build-animation\tgsticker.exe convert .\tests\alpha.webm --format png --frame 5 --output .\build-animation\demo --on-conflict overwrite
```

1. [main.c](../../src/cli/main.c) 的 `execute()` 把三个整数放进 `tg_options`。0 表示没有指定。GUI 则在主线程复制控件值，由 [worker.c](../../src/gui/win32/worker.c) 在工作线程构造同样的选项。
2. [convert.c](../../src/core/convert.c) 的 `tg_format()` 先解析 auto。下载和离线入口都把原始字节借给 `tg_encode()`。静态图片仍走 libwebp 和 libpng，只有启用动画时才编译 WebM 分支。
3. [webm.c](../../src/core/webm.c) 将用户帧号减一，得到 FFmpeg 滤镜使用的编号。GIF 分支在缩放后拆成两路，一路为当前帧生成调色板，另一路应用它。每帧独立选色能减少缓存，颜色在帧间也可能有轻微变化。
4. [process.c](../../src/platform/process.c) 将两个临时文件接到子进程标准输入和输出。FFmpeg 只见到 pipe:0 和 pipe:1。父进程定期检查取消标记，等子进程退出再读取输出，关闭文件后系统回收临时数据。Windows 用指定的程序路径和受限句柄列表，POSIX 用 posix_spawnp。子进程只收到最小环境。
5. 编码成功后，调用方拥有输出缓冲区。它用 `tg_write_output()` 按重名策略安全落盘，再用 free 释放内存。转换失败时 [download.c](../../src/core/download.c) 尝试保留原件，取消则直接清理。保留原件仍计入转换失败。

[webm.py](../../tests/webm.py) 检查 64×32 的五帧透明样本。每一帧左边的透明像素分别为 16、20、24、28、32 个。缩小并加倍帧率后应得到 32×16、10 帧、1 秒的循环 GIF。试着把 PNG 帧号改成 6，确认错误不会覆盖旧文件。

## 从 TGS 到 GIF

先在仓库根目录按 README 构建 TGS 版，然后使用自制样本，在同一目录查看两种输出。

```powershell
.\build-tgs\tgsticker.exe convert .\tests\alpha.tgs --format gif --output .\build-tgs\demo --on-conflict overwrite
.\build-tgs\tgsticker.exe convert .\tests\alpha.tgs --format png --frame 5 --output .\build-tgs\demo --on-conflict overwrite
```

1. 从 [convert.c](../../src/core/convert.c) 的 `tg_encode()` 跟到 [tgs.c](../../src/core/tgs.c)。`unpack()` 用 zlib 的 gzip 模式解压，额外预留一个字节放字符串结束标记。先检查压缩流结束、长度和内嵌零字节，避免 JSON 解析器只处理前半段。
2. `inspect()` 读取画布、帧率、起点 ip 和终点 op。op 不算在播放范围内。样本从 0 到 5，一共五帧，命令行第 5 帧以 5 传给渲染器。`render()` 调用 rlottie 时再用 `first - 1 + i` 换算，第一张输出的下标为 4。放大或缩小时，核心库先算好目标尺寸，直接渲染矢量图。
3. [process.c](../../src/platform/process.c) 的 `tg_run_media()` 有三种调用。WebM 只启动 FFmpeg，TGS 提取 PNG 只启动 tg-render，TGS 转 GIF 同时启动二者。最后一种情况用单向管道把原始帧从渲染器交给 FFmpeg。父进程关闭它自己的两端，否则写入者结束后读取者可能一直等不到 EOF。父进程轮询两个子进程，失败、取消或超时会回收仍在运行的进程。
4. [渲染器](../../src/render/main.c) 是一个独立 C17 程序，静态链接第三方 C++ 库 rlottie 并调用 C 接口。它从标准输入读取 JSON，每次渲染都复用一个像素缓冲区。512×512 的 180 帧原始数据共有 180 MiB，缓冲区只需 1 MiB，另外还有动画模型、管道和编码器占用。
5. rlottie 的颜色带有预乘透明度。像素值 0x80800000 表示半透明红色。将红色 128 乘以 255，再除以透明度 128，可还原为 255。Alpha 为零时直接清零，避免除零。PNG 保留半透明，GIF 只能选择透明或不透明。

[tests/tgs.py](../../tests/tgs.py) 会临时把 CLI 单独放进空目录，再加入渲染器，分别验证缺失组件、无 FFmpeg 提帧、透明背景、帧数、时长和损坏输入。[取消测试](../../tests/test_cancel_tgs.c) 使用不读取管道的模拟编码器，让渲染器在写入时阻塞，检查父进程能否正常结束任务。

## 从代理地址到连接检查

以 `tgsticker check -x socks5h://127.0.0.1:1080` 为例，端口应替换为本机的实际代理端口。只读代码时无需运行联网命令。

1. [args.c](../../src/cli/args.c) 解析 `-x` 并拒绝含 @ 的代理地址。[main.c](../../src/cli/main.c) 将模式设为手动。GUI 从「手动代理」和独立的账号、密码输入框取得同样的信息。
2. [http.c](../../src/core/http.c) 的 `tg_open()` 初始化 libcurl 后用 `select_proxy()` 匹配协议表。会话只保存指向静态表的指针。表的生命周期覆盖整个程序，不需要复制或释放。HTTPS 代理需要检查运行时能力，SOCKS5 凭据按字节数限制长度。
3. 每次请求都会重置句柄，`configure()` 要重新设置代理类型、认证、TLS 和 `CURLOPT_NOPROXY`。这里的空字符串表示不允许环境中的 NO_PROXY 绕过手动代理。强制直连时设置的却是 `CURLOPT_PROXY` 为空，两者作用不同。
4. HTTP 和 HTTPS 代理通过 CONNECT 建立隧道。HTTPS 代理还有一层独立的证书校验。SOCKS5 握手不返回 HTTP 状态码，不能只看 CONNECT 200。手动 SOCKS 隧道经过目标 TLS 验证后可确定连接成功。CLI 与 GUI 从同一个 `tg_check_report` 读取结果。
5. 打开 [local_https.py](../../tests/local_https.py) 的 `exercise_proxies()`。它给两种 SOCKS 模式使用同一个 localhost 目标。观察 `socks_handshake()` 中的地址类型，SOCKS5 发送回环 IP，SOCKS5H 发送域名。HTTPS 代理测试使用两张不同的临时证书，分别验证在发出 CONNECT 前和发出 Telegram 请求前拒绝错误证书。测试不会访问 Telegram。

## 并发下载如何保留原始编号

以 `tgsticker download example --select 1,3-5 --concurrency 2` 为例。假定输出目录为空，第一批处理 001、003，第二批处理 004、005。

1. [download.c](../../src/core/download.c) 的 `tg_download()` 依次填充两个数组。`plans[i]` 记录原编号和输出格式，`requests[i]` 保存同一项的请求与响应。数组下标只代表本批中的位置。已存在且应跳过的项不填 `value`，不会发出网络请求。
2. [telegram.c](../../src/core/telegram.c) 的 `tg_fetch_batch()` 先为本批请求 getFile，解析 JSON 并复制校验过的相对路径，再请求文件字节。`parse_api()` 释放 JSON 缓冲区，因此函数返回后必须清空对应的 `body`，避免稍后重复释放。路径数组在函数返回前始终有效。
3. [http.c](../../src/core/http.c) 的 `run_round()` 把每个 easy 句柄加入同一个 Multi 句柄。`curl_multi_perform()` 推进传输，`curl_multi_poll()` 等待网络事件，`curl_multi_info_read()` 读出完成消息。假如 003 先返回，通过句柄找到下标 1，响应仍属于 003。移除句柄后消息会失效，应先读取结果。
4. 单次请求的 `finish()` 判断代理、TLS、HTTP 错误和限流。仅可重试的项进入下一轮，各项的等待时间取最大值。每轮结束后才开始等待，期间每隔最多 100 毫秒检查取消。遇到不可恢复的批次错误，用 `fatal` 指出出错编号并回收其他句柄。
5. 网络阶段结束后，`save_one()` 按原编号检查文件头、转换、提交文件。调用方释放原件缓冲区。CLI 回调和 GUI 消息仍由原任务线程顺序发出，FFmpeg 工作期间不会有尚待驱动的下载请求。

可在 [local_https.py](../../tests/local_https.py) 中阅读 `exercise_batches()`。同步屏障要求指定数量的请求同时到达，并发数大于 1 时让编号 1 等待编号 2 先完成，测试同时核对在途峰值、文件内容和进度顺序。
