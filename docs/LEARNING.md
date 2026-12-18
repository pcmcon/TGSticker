# 跟着一条下载命令学习 C

第一阶段可以跟踪到参数校验完成。用下面这条命令观察控制流。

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

当前 CLI 调用 `tg_parse_selection()` 时传入空的输出指针。此时只扫描数字和分隔符，极大的范围也不会触发巨量分配。可以在 [test_selection.c](../tests/test_selection.c) 中观察已知包长度时的行为。

| 用户编号 | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- |
| 数组下标 | 0 | 1 | 2 | 3 | 4 |
| 选择 1,3-5 | 是 | 否 | 是 | 是 | 是 |

重复的编号会把同一位置再次设为 true。按数组下标从小到大遍历，就能保持原始编号顺序。解析失败时，调用方必须丢弃可能只写了一部分的数组。

## 5. 观察退出码和资源释放

回到 `run_cli()`。有效示例在此处报告联网尚未实现并返回 8。把范围改成 5-3 会提前返回 2。两条路径都会回到平台入口。此阶段没有创建网络句柄或文件，后续接入实际下载时再跟踪它们的生命周期。

## 6. 用测试和 Git 验证理解

```powershell
ctest --test-dir build -R core.selection -V
ctest --test-dir build -R cli.bad_selection -V
git log --oneline
git show HEAD -- src/core/selection.c
git status --short
```

第一个测试直接调用静态库。第二个测试启动完整 CLI，核对退出码和输出流。可以先预测输入 `5,2-4,2,3` 对应的五个布尔值，再到测试源码中核对。
