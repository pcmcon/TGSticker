# TGSticker 第三方声明

TGSticker 自有代码、文档及自制测试样本使用 [MIT](LICENSE)。下列组件各自保留原许可。版本针对本仓库固定的依赖及 Windows x64 参考构建。可选组件仅在启用时使用。系统包、自定义工具链和不同 FFmpeg 构建可能有不同依赖，重新发行时请按实际链接结果核对。

## CLI 与 Windows GUI

Windows 参考构建将下列库静态链接到使用它们的程序。依赖脚本 `cmake/windows-deps.cmake` 记录源码 URL 和 SHA-256，安装时复制上游原文至 `licenses/`。源码仓库不包含这些库的完整源码。若另行分发源码，请保留上游文件头、版权、许可、免责声明及适用的修改标记。

| 组件和来源 | 权利人及许可 | Windows 发行文件与注意事项 |
| --- | --- | --- |
| [libcurl 8.24.0](https://curl.se/download/curl-8.24.0.tar.xz) | 1996–2026 Daniel Stenberg 及贡献者，curl License | `curl.txt`。保留版权和许可，遵守名称使用限制。使用系统 Schannel。 |
| [cJSON 1.7.19](https://github.com/DaveGamble/cJSON/tree/v1.7.19) | 2009–2017 Dave Gamble 及 cJSON 贡献者，MIT | `cJSON.txt`。保留版权和许可。 |
| [libwebp 1.6.0](https://github.com/webmproject/libwebp/tree/v1.6.0) | 2010 Google Inc.，BSD 三条款及附加专利授权 | 链接 `libwebpdecoder`。`libwebp.txt`、`libwebp-patents.txt`。保留版权、条件、免责声明，不得擅用作者名义背书。 |
| [libpng 1.6.59](https://github.com/pnggroup/libpng/tree/v1.6.59) | The PNG Reference Library Authors、Cosmin Truta、Glenn Randers-Pehrson 等，PNG Reference Library License v2 | `libpng.txt`。保留来源声明，标明修改，完整历代版权见原文。 |
| [zlib 1.4](https://github.com/madler/zlib/tree/v1.4) | 1995–2026 Jean-loup Gailly 和 Mark Adler，zlib License | `zlib.txt`。用于 PNG 和可选 TGS 解压。不得歪曲来源，保留源码声明，标明修改。 |

## TGS 渲染器

`tg-render` 静态链接 [Samsung/rlottie ea06d2f29ba01b8d06c00a838d107f5e484ae59b](https://github.com/Samsung/rlottie/tree/ea06d2f29ba01b8d06c00a838d107f5e484ae59b)。主体为 MIT，© 2020 Samsung Electronics Co., Ltd. 及上游作者。发行包的 `licenses/rlottie/` 包含 `AUTHORS`、`COPYING` 和各组件许可原文。下列路径相对于该目录。

`cmake/rlottie.cmake` 对构建副本调整 CMake 兼容性、Windows 导入声明和链接选项，移除示例、图像加载器及 stb 编译入口，禁用外部和内嵌图片加载、模块、线程和缓存。脚本保留原始归档和校验值，普通配置不下载源码。

- **MPL-2.0**。插值实现 `src/vector/vinterpolator.cpp` 按 `COPYING.MPL` 授权。随渲染器免费提供本次构建对应的完整文件及配套头文件，位于 `licenses/rlottie/src/vector/`。也可从[固定提交源码](https://github.com/Samsung/rlottie/blob/ea06d2f29ba01b8d06c00a838d107f5e484ae59b/src/vector/vinterpolator.cpp)取得。此实现未修改。再发行时请保留获取说明及 MPL 权利，若修改该文件，须按 MPL 提供相应源码。
- **FreeType**。This software is based in part on the work of the FreeType Team. 采用 FreeType Project License，见 `COPYING.FTL`。保留该致谢、原始版权和许可，源码改动须注明。
- **Skia、Pixman**。`COPYING.SKIA`（Google Inc.，BSD 类）、`COPYING.PIX`（The Open Group 等，MIT 类）。保留上游署名、许可条件和免责声明。具体优化实现取决于体系结构。
- **RapidJSON 1.1.0**。THL A29 Limited、Milo Yip 等，见 `COPYING.RPD`。使用解析头文件，不打包上游 jsonchecker 测试集。`COPYING.STB` 是随上游许可目录保留的 Sean Barrett 声明，当前未编译 stb 图像加载器。
- **ZIP**。rlottie 的[引入提交](https://github.com/Samsung/rlottie/commit/ee18d81c463df64052de3680366971cfdb179f4a)说明其采用 [kuba--/zip](https://github.com/kuba--/zip) 的部分实现。内嵌版本由上述 rlottie 提交固定。`zip.cpp` 可在 [v0.2.6 的 zip.c](https://github.com/kuba--/zip/blob/v0.2.6/src/zip.c) 中逐行顺序匹配，头文件有适配。上游未在引入说明中标注精确版本。随包保留该比对版本的 [Unlicense](https://github.com/kuba--/zip/blob/v0.2.6/UNLICENSE)，见 `zip-unlicense.txt`。
- **miniz 2.2.0**。`miniz.txt` 汇集内嵌 `src/lottie/zip/miniz.h` 中的公有领域声明和 MIT 许可段，含 RAD Game Tools、Valve Software、Rich Geldreich、Tenacious Software LLC、Martin Raiber 的版权声明。请保留所有适用声明。

## Windows 工具链与系统组件

参考构建使用 MinGW-w64 14.0.0 UCRT 和 GCC 16.2.0。MinGW 包的 `licenses/` 随附下列资料，保留各自的适用范围。

- [MinGW-w64 运行库](https://github.com/mingw-w64/mingw-w64/blob/v14.0.0/COPYING.MinGW-w64-runtime/COPYING.MinGW-w64-runtime.txt) 覆盖多种许可，见 `mingw-w64-runtime.txt`。
- [winpthreads](https://github.com/mingw-w64/mingw-w64/blob/v14.0.0/mingw-w64-libraries/winpthreads/COPYING) 含 mingw-w64 项目和 Lockless Inc. 的 MIT、BSD 类声明，见 `winpthreads.txt`。静态渲染器含线程运行库代码。
- GCC 运行库（含渲染器使用的 C++ 运行库）适用各文件所列的 GPL 及 [GCC Runtime Library Exception 3.1](https://github.com/gcc-mirror/gcc/blob/releases/gcc-16.2.0/COPYING.RUNTIME)。见 `gpl-3.0.txt` 和 `gcc-exception.txt`。例外适用于满足条件的独立模块和编译过程。
- Windows 系统组件（包括 Schannel、UCRT、WIC 和 Common Controls）由操作系统提供，便携包不附带系统 DLL。

## 外部工具

TGSticker 通过独立进程调用 [FFmpeg](https://ffmpeg.org/legal.html)，不链接 libav*，不随包提供 FFmpeg 或 FFprobe。用户自行安装。开发验证使用 FFmpeg developers 的 8.1 Gyan Full Build，`ffmpeg -L` 显示 GPL-3.0-or-later。不同构建可能采用其他许可。若另行捆绑，需重新审核该构建及其所含组件，并履行对应源码等义务。

CMake、Ninja、Python、OpenSSL 命令行和 FFprobe 仅用于构建或测试，不在便携包内。Telegram 服务和用户下载的内容不属于本项目的许可范围。
