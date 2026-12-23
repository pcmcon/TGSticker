# 用 TGSticker 学 C17 和工程实践

第一次读代码，只做一件事：判断 `Cat_42` 为什么能通过校验，`Cat-42` 为什么不行。打开 [测试输入](../tests/test_link.c)，再打开 [判断规则](../src/core/link.c)。先读十几行，不必先弄懂网络、窗口或整个 `main()`。

## 怎么使用这条路线

| 进度 | 要解决的问题 | 可观察的结果 |
| --- | --- | --- |
| [1](#1-字符与控制流) · [2](#2-字符串指针与结构体) · [3](#3-声明编译与链接) | 一串字符如何变成可信的包名和一组编号？ | 能手算数组，能单独运行核心测试 |
| [4](#4-命令行与输入校验) · [5](#5-内存文件与错误路径) | 哪一步拒绝错误输入？取消时谁保护旧文件？ | 退出码、透明 PNG、临时文件清理 |
| [6](#6-http代理与-tls) · [7](#7-并发线程与子进程) · [8](#8-win32-消息与窗口) | 网络请求、转换和界面如何配合？ | 能画出一次下载和取消的时间线 |
| [9](#9-用-cmake-和-ctest-跨平台构建) · [10](#10-用-git-读项目演进) | 如何构建、验证并解释一个历史版本？ | 能定位引入一项行为的提交和测试 |

**准备**　使用仓库根目录和 PowerShell。如果已有 `build-cli-only`，直接构建下面的 `test_link`。首次构建请先按 [README](../README.md#从源码构建) 准备依赖，再运行以下配置命令。若暂时没有这些依赖，可以先做纸上实验，或按[第 10 课](#10-用-git-读项目演进)阅读不依赖第三方库的第一阶段。目录名对应某次 CMake 配置，可按本机实际目录替换。以下实验不需要 Telegram 账号或外部代理。

```powershell
# 仅当尚未配置 build-cli-only 时执行这一行
cmake -S . -B build-cli-only -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-cli-only --target test_link
ctest --test-dir build-cli-only -R '^core[.]link$' -V
```

`--target` 只构建指定目标及其依赖。`-R` 按测试名筛选，`-V` 显示详细过程。检查输出确实列出了要跑的测试。只构建过 `test_link` 时，做后续实验前先运行 `cmake --build build-cli-only`。

**先认清三种返回值**　同一个数字在不同接口里的意义不同。`tg_parse_link()` 返回布尔值，`true` 表示通过。`parse_args()` 返回诊断字符串的地址，`NULL` 表示没有错误。`run_cli()` 返回给操作系统的整数中，0 表示成功。判断一行 `if` 之前，先看被调用函数的声明。

**读法**　先写下预测，再运行实验，最后找出决定结果的那行代码。遇到复杂函数，先标出输入、输出、失败出口和最后一次使用资源的位置。需要沿着真实命令追踪时，打开[实例追踪](learning/TRACE.md)。

## 1. 字符与控制流

**前置**　会打开文件、搜索函数名即可。函数是一段有名字的代码，调用时传入参数，`return` 把结果交还给调用者。

**顺序**　[测试的 main()](../tests/test_link.c) → [is_name_char() → tg_parse_link()](../src/core/link.c)。先从 `size_t length = strlen(name)` 往下读，暂时跳过识别网址的部分。

**读懂设计**　`char c` 是一个字符，`'A'` 是字符常量，`"A"` 是带结束标记的字符串。`bool` 表示真或假。`&&` 要求两边都成立，`||` 只需一边成立。检查名称的 `for` 循环从 0 开始，条件 `i < length` 保证只读有效字符。遇到非法字符立即返回 `false`，后面的复制不会发生。

第一次遇到 `size_t` 时，可把它看作用来表示长度和下标的无符号整数类型。`size_t i = 0` 声明变量并赋初值，`++i` 让它加一。`name[i]` 取出下标为 i 的字符。空字符串长度为 0，不能先去读 `name[length - 1]`。在源码里找到保护这一访问的 `length > 0`。

**实验**　给 `Cat-42` 写出下标 0、1、2、3 对应的字符。再看测试里的 64 和 65 字节边界，预测哪一个会在循环前被拒绝。运行上面的 `core.link` 测试。测试没有逐个打印输入时，去看失败分支里的 `return 1`。

**验收**　能解释下划线、减号和空格各走哪条分支，以及为什么 64 个字符需要 65 字节的数组。

## 2. 字符串、指针与结构体

**前置**　能跟踪循环中变量的变化。把地址理解成“到哪里找这个对象”。

**顺序**　[公共声明](../include/tgsticker.h) → [tg_parse_link()](../src/core/link.c) → [read_index() → tg_parse_selection()](../src/core/selection.c) → [测试用例表](../tests/test_selection.c)。

**读懂设计**　结构体把相关字段放在一起。`tg_set_name set;` 创建一个对象，`&set` 取得其地址。函数参数 `tg_set_name *result` 保存该地址，`result->name` 和调用处的 `set.name` 指向同一个数组。局部变量 `name` 则借用输入中的字符。校验完才复制，所以调用结束后输出可以独立使用。

```c
tg_set_name set;
bool ok = tg_parse_link("Cat_42", &set);
```

这是供阅读的调用片段。成功后数组前七个字节是 `C a t _ 4 2 \0`。`'\0'` 是一个数值为零的字符，`NULL` 表示空指针。不要把两者和字符 `'0'` 混在一起。

**实验**　把 `"3-5"` 写在纸上。调用者的 `p` 先指向 `3`，传给 `read_index(&p, count, &first)` 的是变量 `p` 自己的地址。两个函数里都叫 `p` 的局部变量彼此独立。`read_index()` 先用自己的 `p` 扫描，成功时通过 `*cursor = p` 把新位置写回调用者的指针。第一次返回后 `first` 为 3，调用者的指针停在 `-`。继续手算第二次读取，再对照 `ctest --test-dir build-cli-only -R '^core[.]selection$' -V`。

| 输入，假设包内有 5 张 | selected[0..4] | 原因 |
| --- | --- | --- |
| `NULL` | 11111 | 没指定范围，默认整包 |
| `"1,3-5"` | 10111 | 原编号减一得到数组下标 |
| `"5,2-4,2,3"` | 01111 | 同一位置反复设为真不改变结果 |
| `"1,6"` | 整体失败 | 第一位可能已写入，调用者应丢弃结果 |

**验收**　能解释为什么要传 `&p`，能独立画出 `"2-2"` 的选择数组，并区分未传范围与空字符串。

## 3. 声明、编译与链接

**前置**　知道函数的参数和返回值，能区分对象与指针。

**顺序**　[tgsticker.h](../include/tgsticker.h) 的声明 → [link.c](../src/core/link.c) 的定义 → [test_link.c](../tests/test_link.c) 的调用 → [顶层构建文件](../CMakeLists.txt) 和 [测试构建文件](../tests/CMakeLists.txt)。

**读懂设计**　头文件告诉编译器怎样调用函数。`#ifndef` 和 `#define` 防止同一份声明被重复展开。每个 `.c` 经预处理和编译得到目标文件，静态库把一组目标文件打包，链接器再把调用和定义连起来。`static` 修饰文件作用域的 `is_name_char` 时，其他源文件不能按这个名字调用它。它仍能通过公共入口被测试。

**实验**　运行 `cmake --build build-cli-only --target test_selection --verbose`。若 Ninja 显示无须重建，可用 `ninja -C build-cli-only -t commands test_selection` 只列出命令。找出编译 `selection.c`、创建 `sticker_core` 静态库和链接 `test_selection` 的步骤。测试程序有自己的 `main()`，不会经过 CLI。

**验收**　能说清“找不到头文件”和“链接时找不到函数定义”分别发生在哪一步，并指出核心库被谁复用。

## 4. 命令行与输入校验

**前置**　了解字符串数组和指针。`argc` 是参数个数，`argv[i]` 是第 i 个参数字符串的地址，程序名占第 0 项。

**顺序**　Windows 从 [wmain()](../src/platform/windows.c) 开始，其他平台从 [main() → run_cli()](../src/cli/main.c) 开始。两条路径汇入 `run_cli()` → [parse_args() → parse_option()](../src/cli/args.c) → `load_config()` → `execute()`。对照 [cli_args](../src/cli/cli.h) 和 [tg_config](../include/tg_download.h)。

**读懂设计**　Windows 入口先根据 UTF-16 输入计算需要的 UTF-8 字节数，再分配空间转换。`cli_args` 借用参数字符串，配置结构体中的数组则保存副本。命令行覆盖 JSON 默认值，`retry_set` 区分“没指定”和“指定为 0”。范围先在不知道包长度时检查语法，后面拿到列表再检查真实上限。

**实验**　逐条运行，立即读取 PowerShell 的 `$LASTEXITCODE`。第一条预期为 0，第二条为 2，均不会发送请求。

```powershell
.\build-cli-only\tgsticker.exe download --help
$LASTEXITCODE
.\build-cli-only\tgsticker.exe download example --select 3-1
$LASTEXITCODE
ctest --test-dir build-cli-only -R '^cli[.]bad_selection$' -V
```

**验收**　能列出第二条程序命令的五个参数，沿 `run_cli()` 指出为何它没有走到 `tg_open()`。再看 [check_cli.cmake](../tests/check_cli.cmake) 怎样分别检查退出码、标准输出和错误输出。

## 5. 内存、文件与错误路径

**前置**　能读出谁把地址传给谁。局部变量会随函数返回结束生命周期。`malloc(n)` 向运行库申请 n 个字节，失败返回 `NULL`。拿到的内存可以跨越函数返回继续存在，丢失最后一个指针会造成泄漏。这里说的“拥有”是指负责最终释放，“借用”是指只在约定期间使用。

**顺序**　[execute()](../src/cli/main.c) → [tg_convert() → visit() → convert_file() → tg_encode()](../src/core/convert.c) → [tg_webp_to_png()](../src/core/png.c) → `tg_write_output()` → [tg_save()](../src/platform/files.c)。先读单文件路径，再看目录如何通过回调复用 `visit()`。

| 资源 | 谁取得 | 谁释放或接收 |
| --- | --- | --- |
| 源文件流 | `read_source()` 调用 `tg_read_file()` | `read_source()` 调用 `fclose()` |
| WebP 解码像素 | `WebPDecodeRGBA()` | `tg_webp_to_png()` 调用 `WebPFree()` |
| PNG 字节 | `tg_rgba_to_png()` 调用 `malloc()` | 失败时本函数释放，成功后交给调用方最终 `free()` |
| 同目录临时文件 | `tg_save()` 独占创建 | 关闭成功、未取消才提交，未提交则清理 |

**实验**　使用 [4×2 自制样本](../tests/ASSETS.md) 运行两次同一条转换命令。初始输出目录为空时应先保存，再跳过。已有文件会在第一次就跳过。

```powershell
.\build-cli-only\tgsticker.exe convert .\tests\alpha.webp --format png --output .\build-cli-only\lesson
ctest --test-dir build-cli-only -R '^core[.](png|files)$' -V
```

**验收**　对照 [取消测试](../tests/test_files.c) 解释 `options.context = &seen` 如何把结果传回来。说明为何 `fwrite` 成功后仍要检查 `fclose`，以及跳过文件为什么能返回成功但 `written` 为假。

## 6. HTTP、代理与 TLS

**前置**　理解结构体、动态内存和回调。回调就是把函数地址交给库，等事件发生时由库调用。HTTP 是请求和响应的约定，TLS 提供传输加密及服务器身份验证。代理是程序与目标之间的中间节点。

**顺序**　[会话接口](../include/tg_download.h) → [tg_get_set() → api()](../src/core/telegram.c) → [tg_http() → prepare() → configure() → receive() → finish()](../src/core/http.c) → `parse_api()`。先看单请求，再看下一课的批量请求。

**读懂设计**　`tg_open()` 准备会话，真正传输时 libcurl 可多次调用 `receive()`，每次只交出一块数据。`length` 是已收到的字节数，`capacity` 是当前空间，`limit` 是允许的最大正文长度。扩容用临时指针接住 `realloc` 的结果，因为失败时旧内存仍需释放。解析 JSON 时，`cJSON_DetachItemFromObjectCaseSensitive` 使结果子树脱离根节点，因此释放根后仍能读取子树。

**实验**　对照 `configure()` 和 [回环服务](../tests/local_https.py) 的 `exercise_proxies()`，画三条路径。环境设有代理和 `NO_PROXY=*` 时，自动模式允许绕过，手动模式用空的 `CURLOPT_NOPROXY` 清除绕过规则，直连模式用空的 `CURLOPT_PROXY` 禁用代理。若已按 README 开启 `TG_TEST_HTTPS`，运行 `ctest --test-dir build-tgs -R '^local[.]https$' -V`。未启用时只跟读即可，勿为实验修改真实代理或关闭证书验证。

**验收**　能区分代理要求认证的 407、目标拒绝 Token 的 401 和限流的 429。能解释为何 HTTPS 代理还要单独验证代理证书，以及传输完成后仍要检查 HTTP 状态和 JSON。

## 7. 并发、线程与子进程

**前置**　知道回调和资源生命周期。线程是同一进程内的一条执行路径。子进程有独立的地址空间。并发表示多项任务的等待或执行时间可以重叠。

**顺序**　[原编号和输出计划](../src/core/download.c) 的 `tg_download()` → [tg_fetch_batch()](../src/core/telegram.c) → [tg_http_batch() → run_round()](../src/core/http.c) → `save_one()`。遇到动画，再跟 [tg_tgs()](../src/core/tgs.c) 或 [tg_webm()](../src/core/webm.c) 到 [tg_run_media() → launch()](../src/platform/process.c)。

**读懂设计**　一个 easy 句柄代表一次传输所需的状态，Multi 可以在同一个任务线程里推进多个句柄。先并发查询文件路径，再并发下载原件，最后按计划顺序转换和保存。这样等待 FFmpeg 时不需要继续驱动同一批网络连接。缺点是慢请求会拖住同批进度。每个请求可独立失败，调用方还要检查整批是否必须中止。

**实验**　假设选择 `1,3-5`，并发数为 2，所有文件均不存在。第一批的下标 0、1 对应编号 1、3。让 3 先返回，1 收到可重试的 429。画出哪个槽保留成功结果，哪个槽进入重试，编号 4 最早何时能开始。用 [exercise_batches()](../tests/local_https.py) 的屏障测试核对。它通过等待指定数量的请求到达，验证确有重叠。

**验收**　能区分“第 2 个完成”和“编号 2”。能说明 `poll_child()` 的三种返回值，以及为何一个子进程失败时还要回收另一个。启用完整构建后可运行 `ctest --test-dir build-tgs -R '^core[.]cancel_' -V`，再读[管道和像素转换实例](learning/TRACE.md#从-tgs-到-gif)。

## 8. Win32 消息与窗口

**前置**　会判断对象何时失效。窗口句柄 `HWND` 是系统用来标识窗口的值。消息包含事件类型和附加参数，窗口过程根据类型解释它们。

**顺序**　[入口 wWinMain()](../src/gui/win32/main.c) → [window_proc()](../src/gui/win32/window.c) → [create_controls() 和 layout()](../src/gui/win32/controls.c) → `command()`、`start()` → [run_job()](../src/gui/win32/worker.c) → `finish()`。把 [gui_state 和 gui_job](../src/gui/win32/gui.h) 放在旁边对照。

**读懂设计**　`GetMessageW` 等待消息，`DispatchMessageW` 将消息交给窗口过程。主线程负责控件，工作线程处理耗时任务。`PostMessageW` 把参数放进队列就返回，不能假定接收方已经用完它们。`WM_TG_PROGRESS` 传两个数，`WM_TG_IMAGE` 传位图句柄，`WM_TG_SET` 传结构体地址，三者的释放规则不同。

**实验**　用 `ctest --test-dir build-gui -R '^gui[.]window$' -V` 观察隐藏窗口用例。再跟读 [integration()](../tests/test_gui.c) 里的慢下载关闭场景，该场景属于另一个测试 `gui.https`。画出 `WM_CLOSE → stop() → cancelled() → WM_TG_DONE → finish()`。找出等待线程、关闭句柄和销毁窗口的位置。

**验收**　能说明为什么 `gui_state` 可以放在入口函数的栈上，而 `gui_job` 不能放在 `start()` 的栈上。能分别指出位图投递失败、成功和窗口正在关闭时由谁释放它。

## 9. 用 CMake 和 CTest 跨平台构建

**前置**　能区分编译、链接与运行。CMake 根据选项生成构建规则，Ninja 执行规则，CTest 按注册的测试运行并汇总。

**顺序**　[顶层 CMakeLists.txt](../CMakeLists.txt) 的 `project`、`option`、`add_library`、`target_link_libraries`、`add_cli` → [GUI 目标](../src/gui/win32/CMakeLists.txt) → [测试注册](../tests/CMakeLists.txt) → [命令行断言](../tests/check_cli.cmake)。

**读懂设计**　`PUBLIC include` 会把公共头文件的搜索路径传给使用核心库的目标。库内部使用的第三方头文件路径设为 `PRIVATE`。同名的 `tg_save()` 在平台层调用不同的辅助实现，核心层不必了解 Windows 宽字符路径或 POSIX 文件接口。只有启用 TGS 才探测 C++ 工具链，渲染器通过 C 接口使用静态 rlottie。

**实验**　执行下列只读查询。两个目录都已配置时，对比测试清单；只有 CLI 时先观察第一组即可。

```powershell
ctest --test-dir build-cli-only -N
ctest --test-dir build-tgs -N
cmake -N -L build-tgs
```

**验收**　能从 `TG_BUILD_GUI`、`TG_ENABLE_ANIMATION`、`TG_ENABLE_TGS` 预测会生成哪些程序。能解释 `BUILD_TESTING` 与 `TG_TEST_HTTPS` 的区别，并指出测试专用 HTTP 实现为什么不能编进正式 CLI。

## 10. 用 Git 读项目演进

**前置**　知道源码目录和构建目录的区别。一次提交记录项目快照和父提交。分支是会随开发移动的名字，标签常用来标记一个版本，`HEAD` 表示当前检出的提交或所在分支。

**顺序**　先读第一行的两个解析函数，再比较相邻功能阶段。表中列出截至 `b56381c` 的 12 次提交。标签栏的“—”表示核对时没有指向该提交的版本标签。程序版本来自 [CMakeLists.txt](../CMakeLists.txt)，与标签分别维护。

| 提交 | 标签 | 当时增加或整理的内容 | 重点文件与学习问题 |
| --- | --- | --- | --- |
| `09b5a9d` | — | CLI 骨架、核心库和离线测试 | `src/core/link.c`、`src/core/selection.c`。函数如何用布尔返回值和指针交付结果？ |
| `9e65021` | `v0.2.0-dev` | Telegram、HTTP 代理、串行下载 | `src/core/http.c`、`src/core/download.c`。会话、字节缓冲区和错误由谁管理？ |
| `e626f67` | `v0.3.0-dev` | 透明 PNG 和离线转换 | `src/core/png.c`、`tests/test_png.c`。怎样跨库传递像素且用正确的函数释放？ |
| `cdaa379` | `v0.4.0-dev` | Win32、预览和取消 | `src/gui/win32/window.c`、`src/gui/win32/worker.c`。如何用消息传递任务结果？ |
| `7808aab` | — | 首次加入交接记录 | `docs/HANDOFF.md`。怎样区分已验证平台和设计目标？ |
| `969136a` | `v0.5.0-dev` | WebM 转换及 FFmpeg 子进程 | `src/core/webm.c`、`src/platform/process.c`。参数数组如何交给子进程？ |
| `df7dded` | — | 统一开发包命名 | `README.md`。文件名变化与功能变化如何区分？ |
| `b3a4431` | `v0.6.0-dev` | TGS 和独立渲染器 | `src/core/tgs.c`、`src/render/main.c`。如何逐帧传输而不缓存整段动画？ |
| `e236b58` | `v0.6.1-dev` | SOCKS5、SOCKS5H 和 HTTPS 代理 | `src/core/http.c`、`tests/local_https.py`。协议表怎样影响代理选择与 DNS 测试？ |
| `2aad82f` | — | v0.6.2-dev 并发下载 | `src/core/download.c`、`src/core/http.c`。用数组和句柄怎样把响应配回原编号？ |
| `c849bcd` | — | 仓库规范与隐私 | `.gitattributes`、`.gitignore`。怎样保护二进制样本并排除构建缓存？ |
| `b56381c` | — | 开源准备与发行许可 | `CMakeLists.txt`、`THIRD_PARTY_NOTICES.md`。安装阶段如何随程序分发许可资料？ |

**实验一：只读比较。** 在当前仓库根目录运行。`提交:路径` 读取那个快照的完整文件，`-- 路径` 把差异限制在指定文件。以下命令不会切换工作区。

```powershell
git status -sb
git log --reverse --oneline --decorate
git for-each-ref --format="%(refname:short) %(objectname:short)" refs/tags
git show 09b5a9d:src/core/selection.c
git show --stat 2aad82f
git diff v0.6.1-dev 2aad82f -- src/core/download.c
git diff
git diff --cached
```

找出旧版 `save_one()` 内的 `tg_fetch()` 和新版 `tg_fetch_batch()` 的调用位置。思考为何需要先制定输出计划。最后两条命令分别比较工作区与暂存区、暂存区与当前提交。未跟踪的新文件默认不会出现在这两份差异中，还要看 `git status`。

**实验二：可选，由维护者手动创建独立工作树。** 只有想同时打开或编译旧版时才需要。工作树有独立目录和索引，但共享对象库及引用。以下 `add`、`remove` 会写入 Git 管理信息，不属于 Codex 默认的只读检查。先确认同级目标目录不存在，再逐条执行。

```powershell
git worktree list
git worktree add --detach ../TGSticker-lesson-01 09b5a9d
git -C ../TGSticker-lesson-01 status -sb
git -C ../TGSticker-lesson-01 show HEAD:README.md
```

`--detach` 让新工作树直接指向早期提交，不切换当前 `main`。第一阶段只有 CLI 和离线解析测试。`git -C` 只改变那一次 Git 命令的工作目录，终端仍在原仓库。以下命令都从原仓库根目录运行，源码和构建输出都在新工作树下。

```powershell
cmake -S ../TGSticker-lesson-01 -B ../TGSticker-lesson-01/build -G Ninja -DBUILD_TESTING=ON
cmake --build ../TGSticker-lesson-01/build
ctest --test-dir ../TGSticker-lesson-01/build --output-on-failure
```

仍在原仓库根目录操作。结束时先检查新工作树，包括被忽略的输出。确认没有需要保留的文件后才运行最后一行。遇到拒绝先查原因，不要强制删除。

```powershell
git -C ../TGSticker-lesson-01 status --short --ignored
git worktree remove ../TGSticker-lesson-01
```

**验收**　能解释提交、版本标签、工作区和暂存区的区别，能用一次文件差异说明从串行到并发的变化。日常协作按[交接约定](HANDOFF.md#长期协作约定)执行，审阅、暂存、最终提交说明、提交、标签和推送由维护者负责。
