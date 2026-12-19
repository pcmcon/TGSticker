"""可选离线验收。alpha.webm 为 5 fps、1 秒，红色区域左边每帧右移 4 像素。"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

program = Path(sys.argv[1])
sample = Path(__file__).with_name("alpha.webm").read_bytes()


def convert(code, *args, path=None):
    env = os.environ.copy()
    if path is not None:
        env["PATH"] = path
    result = subprocess.run([program, "convert", source, *args], cwd=root, env=env,
                            capture_output=True, encoding="utf8", timeout=12)
    assert result.returncode == code, (result.returncode, result.stderr)
    assert "已保存" in result.stdout
    return result.stderr


def verify(file, width, height, transparent):
    # 检查每一帧，确保 GIF 的清除方式不会在下一帧留下残影。
    pixels = subprocess.check_output(["ffmpeg", "-v", "error", "-i", file,
                                      "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"])
    stride = width * height * 4
    assert len(pixels) == stride * len(transparent)
    for i, edge in enumerate(transparent):
        frame = pixels[i * stride:(i + 1) * stride]
        assert frame[3:width * 4:4] == bytes(edge) + b"\xff" * (width - edge)
        assert frame[-4] > 200 and frame[-3] < 40 and frame[-2] < 40
    if file.suffix == ".gif":
        assert b"NETSCAPE2.0\x03\x01\x00\x00" in file.read_bytes()
        info = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries",
            "stream=width,height,duration", "-of", "json", file])
        video = json.loads(info)["streams"][0]
        assert (video["width"], video["height"]) == (width, height)
        assert abs(float(video["duration"]) - 1) < .011


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    # 独立目录模拟没有随附 FFmpeg 的便携程序。
    program = Path(shutil.copy(program, root))
    source = root / "中文 & 空格.webm"
    source.write_bytes(sample)
    gif, png = source.with_suffix(".gif"), source.with_suffix(".png")
    assert "PATH" in convert(8, path="")
    assert not gif.exists()
    convert(0)
    verify(gif, 64, 32, [16, 20, 24, 28, 32])
    assert "跳过" in convert(0, path="")
    convert(0, "--format", "gif", "--size", "32", "--fps", "10", "--on-conflict", "rename")
    verify(root / "中文 & 空格_1.gif", 32, 16, [8, 8, 10, 10, 12, 12, 14, 14, 16, 16])
    convert(0, "--format", "png")
    verify(png, 64, 32, [16])
    convert(0, "--format", "png", "--frame", "5", "--on-conflict", "overwrite")
    verify(png, 64, 32, [32])
    previous = png.read_bytes()
    assert "越界" in convert(6, "--format", "png", "--frame", "6", "--on-conflict", "overwrite")
    assert png.read_bytes() == previous and source.read_bytes() == sample
    source.write_bytes(sample[:32])
    previous = gif.read_bytes()
    convert(6, "--on-conflict", "overwrite")
    assert gif.read_bytes() == previous and not list(root.glob("*.part"))
