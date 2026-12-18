# TGSticker

轻量的 Telegram 贴纸下载与转换工具。当前版本 0.1.0 完成了第一阶段的 CLI 和解析库。

**目前可查看帮助、检查命令行参数、解析贴纸包链接及编号。** check、list、download、convert 在校验成功后返回 8。程序不会联网、读取 Token、打开配置文件或写入媒体文件。

## 从源码构建

需要支持 C17 的编译器、CMake 3.20 或更高版本。以下示例使用 Ninja，CTest 随 CMake 提供。第一阶段无需其他库、图形桌面或脚本运行时。

### Windows PowerShell

在仓库根目录使用已加入 PATH 的 MinGW-w64 GCC 和 Ninja。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Debug -DTG_BUILD_GUI=OFF -DTG_ENABLE_ANIMATION=OFF -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
.\build\tgsticker.exe --help
```

只构建 Release 命令行程序和它依赖的静态核心库时，使用独立目录。

```powershell
cmake -S . -B build-release -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build-release
.\build-release\tgsticker.exe --version
```

### Linux 和 macOS

以下为预期构建方式，尚未在这些系统上运行验证。没有 Ninja 时可以省略 `-G Ninja`，使用已安装的默认构建工具。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/tgsticker --help
```

| CMake 开关 | 默认 | 当前行为 |
| --- | --- | --- |
| BUILD_TESTING | ON | 构建核心库单元测试并注册 CLI 测试 |
| TG_BUILD_GUI | OFF | 预留给第四阶段，开启时配置会明确失败 |
| TG_ENABLE_ANIMATION | OFF | 预留给第五阶段，开启时配置会明确失败 |

## 试用与验收

以下示例中的 example 是占位名称。PowerShell 下可在每条命令后运行 `$LASTEXITCODE` 查看退出码。在 Linux 或 macOS 下用 `echo $?`。

```powershell
.\build\tgsticker.exe --version
.\build\tgsticker.exe download --help
.\build\tgsticker.exe list https://t.me/addstickers/example
.\build\tgsticker.exe download example --select "1,3-5" --format png
.\build\tgsticker.exe download example --select "5-3"
.\build\tgsticker.exe check -x http://127.0.0.1:7890 --no-proxy
.\build\tgsticker.exe convert ".\中文 目录\sample.webp" --format png
```

这七条命令的预期退出码依次为 **0、0、8、8、2、2、8**。帮助和版本写到 stdout，诊断写到 stderr。

| 退出码 | 当前含义 |
| --- | --- |
| 0 | 已显示帮助或版本 |
| 1 | Windows 命令行参数转换或内存分配失败 |
| 2 | 输入、选项或参数组合错误 |
| 8 | 参数通过检查，执行功能尚未实现 |

## 输入规则与排错

- 包名为 1～64 个 ASCII 字母、数字或下划线。接受裸名称和 `https://t.me/addstickers/<名称>`，链接末尾可以有一个斜杠。请先移除查询参数和片段。解析成功只代表格式符合要求。
- 编号从 1 开始，逗号分组，范围包含两端，不使用空格。省略 `--select` 表示整包。核心库按原顺序去重。CLI 当前只检查语法和 32 位无符号整数上限，取得列表后才能判断是否超过包内总数。
- `-x` 或 `--proxy` 与 `--no-proxy` 互斥。不要在地址中附带账号或密码。第一阶段只检查选项组合，代理地址、网络连通性和身份验证留到第二阶段。convert 不接受网络选项。
- `--frame` 从 1 开始，需要显式指定 `--format png`。以短横线开头的输入文件名放在 `--` 后，例如 `tgsticker convert -- -sample.webp`。
- 如 CMake 报告生成器或编译器不匹配，可为新工具链选择另一个构建目录。若 CTest 显示没有测试，请检查 BUILD_TESTING 是否开启，并确认已执行构建步骤。

## 验证范围

Windows 11 x64、MinGW-w64 GCC 16.2.0、CMake 4.4.4 和 Ninja 1.13.2 下，Debug 与 Release 均通过 35 项离线测试。Release 另启用 GCC 的 `-Werror -fanalyzer` 检查。未测试其他平台、编译器和真实 Telegram 服务。

从 [学习指南](docs/LEARNING.md) 可以沿一次命令调用阅读源码。各阶段范围见 [开发任务书](TGSticker-Codex.md)。
