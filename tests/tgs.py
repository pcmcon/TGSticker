"""使用自制矢量样本验证透明、位置、时序、外部组件缺失和输入限制。"""
import gzip
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sample = Path(__file__).with_name("alpha.tgs").read_bytes()


def convert(code, *args, offline=False):
    env = os.environ.copy()
    if offline:
        env["PATH"] = ""
    result = subprocess.run([program, "convert", source, "--on-conflict", "overwrite", *args],
                            cwd=root, env=env, capture_output=True, encoding="utf8", timeout=15)
    assert result.returncode == code, (result.returncode, result.stderr)
    return result.stderr


def pixels(path):
    return subprocess.check_output(["ffmpeg", "-v", "error", "-i", path,
                                    "-fps_mode", "passthrough", "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"])


def check_gif(width, height, count, duration):
    assert b"NETSCAPE2.0\x03\x01\x00\x00" in gif.read_bytes()
    meta = subprocess.check_output(["ffprobe", "-v", "error", "-count_frames", "-show_entries",
                                    "stream=width,height,duration,nb_read_frames", "-of", "json", gif])
    stream = json.loads(meta)["streams"][0]
    assert (stream["width"], stream["height"]) == (width, height)
    assert int(stream["nb_read_frames"]) == count
    assert abs(float(stream["duration"]) - duration) <= .011
    if count > 10:
        # GIF 的 10 ms 时间单位产生不均匀的帧间隔。关闭自动补帧，缩小后再计数。
        small = subprocess.check_output(["ffmpeg", "-v", "error", "-i", gif, "-vf", "scale=16:16",
            "-fps_mode", "passthrough", "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"])
        assert len(small) == count * 16 * 16 * 4
        return
    data = pixels(gif)
    stride = 4 * width * height
    assert len(data) == count * stride
    for i in range(count):
        row = i * stride + (height // 2) * width * 4
        assert data[row + 3] == 0
        if count in (5, 10):
            x = width // 8 * (i * 5 // count + 1)
            assert data[row + x * 4:row + x * 4 + 4] == b"\xff\x00\x00\xff"
    if count == 5:
        assert data[4 * stride + stride // 2 + 8 * 4 + 3] == 0


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    program = Path(shutil.copy(sys.argv[1], root))
    source = root / "矢量 & 贴纸.tgs"
    source.write_bytes(sample)
    png, gif = source.with_suffix(".png"), source.with_suffix(".gif")
    assert "tg-render" in convert(8, "--format", "png", offline=True)
    shutil.copy(sys.argv[2], root)
    assert "FFmpeg" in convert(8, offline=True)
    assert not gif.exists()
    for frame, args in [(1, []), (5, ["--frame", "5"])]:
        convert(0, "--format", "png", *args, offline=True)
        data = pixels(png)
        assert len(data) == 64 * 32 * 4
        row = data[16 * 64 * 4:]
        assert row[:4] == bytes(4)
        assert row[32 * frame:32 * frame + 4] == b"\xff\x00\x00\xff"
        assert row[224:227] == b"\xff\x00\x00" and 120 <= row[227] <= 130
    old = png.read_bytes()
    assert "越界" in convert(6, "--format", "png", "--frame", "6")
    assert png.read_bytes() == old
    convert(0)
    check_gif(64, 32, 5, 1)
    convert(0, "--format", "gif", "--fps", "10", "--size", "32")
    check_gif(32, 16, 10, 1)
    assert source.read_bytes() == sample

    # 标准尺寸、帧率和时长下检查累计舍入误差。
    model = json.loads(gzip.decompress(sample))
    model.update(w=512, h=512, fr=60, op=180)
    model["layers"][-1].update(op=180)
    model["layers"][-1]["ks"]["o"]["k"] = 100
    source.write_bytes(gzip.compress(json.dumps(model).encode()))
    convert(0, "--format", "gif")
    check_gif(512, 512, 180, 3)
    convert(0, "--fps", "30", "--size", "128")
    check_gif(128, 128, 90, 3)
    previous = gif.read_bytes()
    for bad in [sample[:-5], sample + sample, gzip.compress(b" " * (4 * 1024 * 1024 + 1)),
                gzip.compress(b"[" * 1000 + b"]" * 1000), gzip.compress(b"not-json"),
                *[gzip.compress(json.dumps(dict(model, **patch)).encode())
                  for patch in [dict(op=301), dict(w=8192), dict(fr=0),
                                dict(assets=[{"p": "external.png"}])]]]:
        source.write_bytes(bad)
        assert "TGS" in convert(6)
        assert gif.read_bytes() == previous and not list(root.glob("*.part"))
