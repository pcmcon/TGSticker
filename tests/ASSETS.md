# 测试素材

项目维护者确认以下四个样本由本项目自主生成，按仓库根目录的 [MIT 许可证](../LICENSE) 分发。它们不含下载的 Telegram 贴纸或外部图片。下表记录样本构成与验收依据，未留存最初的逐字节生成命令。

| 文件 | 初次提交 | 构成与用途 |
| --- | --- | --- |
| [alpha.webp](alpha.webp) | `e626f67` | 将 [test_png.c](test_png.c) 中的 8 个 RGBA 像素按行排列为 4×2 无损 WebP，覆盖 alpha 0、1、64、127、128、192、254、255。转换后逐字节核对。 |
| [preview.jpg](preview.jpg) | `cdaa379` | 48×72 蓝色纯色矩形编码为 JPEG。与 WebP 一同用于 [Win32 预览测试](test_gui.c)，同时检查损坏数据的拒绝路径。 |
| [alpha.webm](alpha.webm) | `969136a` | 64×32 红色区域，左边界每帧向右移动 4 像素，左侧透明。用 libvpx-vp9 编码为 5 fps、1 秒的 WebM。[webm.py](webm.py) 逐帧验证透明边界、缩放和时长。 |
| [alpha.tgs](alpha.tgs) | `b3a4431` | 64×32、5 fps、1 秒。用矩形和填充构造矢量动画，再将 JSON 用 gzip 压缩，无外部资源。[tgs.py](tgs.py) 还会派生不同尺寸和帧率的样本。 |

PNG 和 GIF 等输出由测试临时生成。更新素材时应保留透明度、尺寸、帧时序和预览覆盖，并记录来源和授权。
