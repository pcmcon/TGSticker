# 跟着一条下载命令学习 C

第三阶段可以跟踪到原件落盘和透明 PNG 编码。example 是占位名，真实下载需要自己的 Bot Token 和有效包名。只读源码或运行本地测试时无需账号。

```powershell
.\build\tgsticker.exe download https://t.me/addstickers/example --select "1,3-5"
```

## 1. 从程序入口找到参数

从 [main.c](../src/cli/main.c) 的 `main()` 开始。Linux 和 macOS 直接将 `argc` 与 `argv` 传到 `run_cli()`。其中 argc 是参数数量，argv 指向一个字符串指针数组。

Windows 从 [windows.c](../src/platform/windows.c) 的 `wmain()` 进入。这里用 UTF-16 接收参数，再转换成 UTF-8 交给同一个 `run_cli()`。函数末尾的 cleanup 会释放转换得到的每个字符串以及指针数组。试着对照循环想一想，如果第三次转换失败，需要释放几个字符串？

| 下标 | 参数 | 用途 |
| --- | --- | --- |
| 0 | 程序路径 | 启动的可执行文件 |
| 1 | download | 决定子命令 |
| 2 | 贴纸链接 | 待校验的输入 |
| 3 | --select | 带值选项 |
| 4 | 1,3-5 | 选择表达式 |

## 2. 区分借用和复制

进入 [args.c](../src/cli/args.c) 的 `parse_args()`。调用方把局部变量 args 的地址传给它，因此函数可以填充这个结构体。

`args->selection = value` 只保存了指向原字符串的指针。它的有效期依赖 argv，解析函数不会释放这段内存。参数冲突会返回固定诊断文本，避免把输入中的敏感内容复制到错误输出。

## 3. 从链接中取出名称

[link.c](../src/core/link.c) 的 `tg_parse_link()` 先识别 HTTPS 和指定主机，再检查路径、名称长度及字符集。这里不访问网络。

`tg_set_name` 的数组有 65 个字节。最长名称占 64 个字节，最后还需要一个空字符标记结尾。名称通过全部检查后才复制，所以结果不依赖原始链接的生命周期。

## 4. 把编号映射到数组

[selection.c](../src/core/selection.c) 的 `read_index()` 使用 `const char **cursor`，以便把调用方手里的指针推进到分隔符。它在乘十之前检查上限，避免过大的十进制数发生回绕。

CLI 第一次调用 `tg_parse_selection()` 时传入空的输出指针。此时只扫描数字和分隔符，极大的范围也不会触发巨量分配。下载时会用实际包长度再调用一次。可以在 [test_selection.c](../tests/test_selection.c) 中观察已知包长度时的行为。

| 用户编号 | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- |
| 数组下标 | 0 | 1 | 2 | 3 | 4 |
| 选择 1,3-5 | 是 | 否 | 是 | 是 | 是 |

重复的编号会把同一位置再次设为 true。按数组下标从小到大遍历，就能保持原始编号顺序。解析失败时，调用方必须丢弃可能只写了一部分的数组。

## 5. 沿着网络请求阅读代码

回到 `run_cli()`。把范围改成 5-3 会提前返回 2。语法正确时，`load_config()` 先调用 [config.c](../src/core/config.c) 设置默认值、读取 JSON，再用命令行选项覆盖。注意 `retry_set` 单独记录是否传过重试次数，因为 0 也有意义。

`execute()` 向 `tg_open()` 传入配置和回调。会话借用配置，配置的生命周期必须覆盖所有请求。跟进 [telegram.c](../src/core/telegram.c) 中的 `tg_get_set()`，它经由 `api()` 请求贴纸列表。cJSON 把响应解析成一棵树。程序复制需要保留的字段，再释放整棵树。此后访问贴纸列表不会引用已释放的 JSON 内存。

[http.c](../src/core/http.c) 的 `tg_http()` 负责组装请求和控制重试。`configure()` 每次重置句柄后重新设置代理和 TLS。接收回调可能被调用多次，注意它如何根据剩余容量拒绝过大的响应。失败由 HTTP 层释放缓冲区，成功则交给调用方。调试时避免记录含凭据的请求地址。

## 6. 跟踪每张贴纸如何保存

[download.c](../src/core/download.c) 的 `tg_download()` 根据实际总数生成布尔数组。选中第 3 张时保留原编号 003。已有文件按策略跳过，其他情况调用 `tg_fetch()` 获取文件路径和原始字节。远端路径只用于请求，本地文件名由列表编号和媒体类型构成。

[files.c](../src/platform/files.c) 的 `tg_save()` 独占创建同目录临时文件，写入并关闭，检查取消标记，最后才提交。查看 [test_files.c](../tests/test_files.c) 中的回调，观察如何模拟最晚一次取消并验证旧成品仍在。下载结束后依次释放原件缓冲区、选择数组、贴纸列表和网络句柄。

## 7. 观察静态转换怎样复用下载逻辑

在仓库根目录运行下面的命令。测试样本是一个 4×2 的无损 WebP，输出文件在构建目录内，原件保持不变。

```powershell
.\build\tgsticker.exe convert .\tests\alpha.webp --format png --output .\build\demo
ctest --test-dir build -R "core.png|cli.convert_files" -V
```

在 [main.c](../src/cli/main.c) 中跟进 `execute()`。它遇到 convert 就直接调用 [convert.c](../src/core/convert.c) 的 `tg_convert()`，因此无需读取 Token 或创建网络句柄。单文件和目录模式都调用 `visit()`。目录模式下平台层负责枚举，核心库根据扩展名选择处理方式。每次只读取一个文件。

本地文件和网络收到的原始字节最终进入 [png.c](../src/core/png.c) 的 `tg_webp_to_png()`。先用 `WebPGetFeatures()` 读尺寸和动画标志，再决定是否解码。宽高与像素总量都有限制，避免很小的压缩文件迫使程序分配巨大的像素缓冲区。

每个像素包含红、绿、蓝和透明度四个字节。样本中有一个像素是 `(210, 85, 7, 128)`。如果提前把颜色乘以透明度，红色就会降到约 105。写入 PNG 后显示程序还会按透明度合成背景，边缘就会偏暗。因此这里将原始 RGBA 直接交给 libpng。[test_png.c](../tests/test_png.c) 重新解码成品，对比尺寸和全部 32 个像素字节。

注意两个缓冲区的释放方式。WebP 解码器返回的像素数组由 `WebPFree()` 释放。PNG 字节数组由程序自己分配，编码成功后交给调用方，写入结束再用 `free()` 释放。两种入口共用 `tg_write_output()` 和 `tg_save()`，所以重名、临时文件和取消逻辑保持一致。

## 8. 用测试和 Git 验证理解

```powershell
ctest --test-dir build -R core.selection -V
ctest --test-dir build -R cli.bad_selection -V
git log --oneline
git show 09b5a9d -- src/core/selection.c
git diff 09b5a9d HEAD -- src/cli/main.c
git status --short
```

第一个测试直接调用静态库。第二个测试启动完整 CLI，核对退出码和输出流。可以先预测输入 `5,2-4,2,3` 对应的五个布尔值，再到测试源码中核对。
