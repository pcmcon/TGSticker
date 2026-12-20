"""仅使用回环地址。临时证书只交给测试程序，不修改系统信任库。"""
import base64
import json
import os
from pathlib import Path
import secrets
import shutil
import socket
import socketserver
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import urlsplit

program, openssl = sys.argv[1:3]
token = "123:" + secrets.token_hex(12)
password = secrets.token_hex(12)
authorization = "Basic " + base64.b64encode(("local:" + password).encode()).decode()
samples = [Path(__file__).with_name("alpha.webp").read_bytes(), b"\x1f\x8b\x08mock", b"\x1a\x45\xdf\xa3mock"]
trace = []
scenario = ""
tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)


def response(target):
    parsed = urlsplit(target)
    method = parsed.path.rsplit("/", 1)[-1]
    trace.append(method)
    if scenario == "auth":
        return 401, {"ok": False, "description": token + password}
    if scenario == "redirect":
        return 302, {}
    if scenario == "invalid":
        return 200, {"ok": False, "error_code": 400, "description": token}
    if method == "getMe":
        return 200, {"ok": True, "result": {"is_bot": True}}
    if method == "getStickerSet":
        if scenario == "rate" and trace.count(method) == 1:
            return 429, {"parameters": {"retry_after": 1}}
        stickers = [dict(file_id=str(i), width=512, height=400 + i,
                         is_animated=i == 2, is_video=i == 3) for i in (1, 2, 3)]
        if scenario == "gui":
            if parsed.query == "name=slow":
                time.sleep(1)
            stickers[0]["thumbnail"] = {"file_id": "preview_webp"}
            stickers[1]["thumbnail"] = {"file_id": "preview_jpg"}
        return 200, {"ok": True, "result": {"title": "测试贴纸", "stickers": stickers}}
    if method == "getFile":
        if scenario == "rate_block":
            return 200, {"ok": False, "error_code": 429, "parameters": {"retry_after": 600}}
        number = parsed.query.split("=")[-1]
        path = "../escape" if scenario == "unsafe" else "stickers/" + number
        return 200, {"ok": True, "result": {"file_path": path}}
    if method == "preview_webp":
        return 200, samples[0]
    if method == "preview_jpg":
        return 200, Path(__file__).with_name("preview.jpg").read_bytes()
    if method in ("1", "2", "3"):
        if scenario == "broken_webp":
            return 200, samples[0][:24]
        if scenario == "decode_error":
            return 200, samples[0][:20] + b"\0" * (len(samples[0]) - 20)
        if scenario == "bad_file" and method == "2":
            return 200, b"bad"
        if scenario == "oversize":
            return 200, b"oversize"
        return 200, samples[int(method) - 1]
    return 400, {}


def headers(conn):
    data = b""
    while b"\r\n\r\n" not in data:
        part = conn.recv(8192)
        if not part or len(data) > 32768:
            return []
        data += part
    return data.decode("latin1").split("\r\n")


class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        conn = self.request
        conn.settimeout(5)
        if self.server.is_proxy:
            trace.append("CONNECT")
            req = headers(conn)
            if not req or req[0].split()[:2] != ["CONNECT", f"127.0.0.1:{origin.server_address[1]}"]:
                return
            if scenario == "407" or (scenario in ("login", "gui") and
                                     "Proxy-Authorization: " + authorization not in req):
                conn.sendall(b'HTTP/1.1 407 Auth\r\nProxy-Authenticate: Basic realm="test"\r\n'
                             b'Content-Length: 0\r\n\r\n')
                return
            if scenario == "tunnel":
                conn.sendall(b"HTTP/1.1 502 Error\r\nContent-Length: 0\r\n\r\n")
                return
            # 模拟 CONNECT 另一端的 Telegram TLS 服务，避免任何外网转发。
            conn.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
        else:
            trace.append("direct")
        try:
            with tls.wrap_socket(conn, server_side=True) as secured:
                req = headers(secured)
                if not req:
                    return
                if any(h.lower().startswith("proxy-authorization:") for h in req):
                    trace.append("leak")
                target = req[0].split()[1]
                if not (target.startswith("/bot" + token + "/") or
                        target.startswith("/file/bot" + token + "/")):
                    trace.append("bad_target")
                    return
                code, body = response(target)
                if not isinstance(body, bytes):
                    body = json.dumps(body).encode()
                size = 22000000 if body == b"oversize" else len(body)
                head = (f"HTTP/1.1 {code} Response\r\nContent-Length: {size}\r\n"
                        "Connection: close\r\n\r\n")
                secured.sendall(head.encode() + body)
        except (OSError, ssl.SSLError):
            pass


def server(is_proxy):
    srv = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler)
    srv.is_proxy = is_proxy
    srv.daemon_threads = True
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def run(code, *args, mode="", no_token=False, env=None):
    global scenario
    trace.clear()
    scenario = mode
    child = {key: val for key, val in os.environ.items()
             if not key.lower().endswith("_proxy") and not key.upper().startswith("TG_")}
    child.update(TG_TEST_PORT=str(origin.server_address[1]), TG_TEST_CA=str(cert),
                 NO_PROXY="*", HTTPS_PROXY=proxy_url)
    if not no_token:
        child["TG_BOT_TOKEN"] = token
    child.update(env or {})
    result = subprocess.run([program, *args], cwd=work, env=child, capture_output=True,
                            encoding="utf-8", timeout=10)
    output = result.stdout + result.stderr
    assert all(s not in output for s in (token, password, authorization, "/bot", proxy_url))
    assert "leak" not in trace and "bad_target" not in trace
    if result.returncode != code:
        raise AssertionError((args[0], mode, result.returncode, trace, output))
    return output


def exercise():
    manual = ["-x", proxy_url, "--retry", "0"]
    assert "跳过" in run(0, "check", *manual, no_token=True)
    assert trace == ["CONNECT"]
    assert "认证: 成功" in run(0, "check", *manual)
    assert trace == ["CONNECT", "CONNECT", "getMe"]
    listing = run(0, "list", "example", *manual, mode="login",
                  env={"TG_PROXY_USER": "local", "TG_PROXY_PASSWORD": password})
    assert trace == ["CONNECT", "getStickerSet"]
    assert all(s in listing for s in ("测试贴纸", "共 3", "静态", "动画", "视频", "512 x 403"))
    assert "407" in run(3, "check", *manual, mode="407")
    assert trace == ["CONNECT"]
    assert "隧道" in run(3, "list", "example", *manual, mode="tunnel")
    assert trace == ["CONNECT"]
    with socket.socket() as disabled:
        disabled.bind(("127.0.0.1", 0))
        dead = "http://127.0.0.1:" + str(disabled.getsockname()[1])
        run(3, "list", "example", "-x", dead, "--retry", "0")
        assert not trace
    run(0, "list", "example", "--no-proxy", env={"NO_PROXY": ""})
    assert trace == ["direct", "getStickerSet"]
    run(0, "list", "example", env={"NO_PROXY": ""})
    assert trace == ["CONNECT", "getStickerSet"]
    run(0, "list", "example")
    assert trace == ["direct", "getStickerSet"]
    bad_ca = work / "untrusted.pem"
    make_certificate(bad_ca, work / "untrusted.key")
    assert "TLS" in run(3, "check", *manual, env={"TG_TEST_CA": str(bad_ca)})
    assert trace == ["CONNECT"]
    run(4, "list", "example", *manual, mode="auth")
    run(5, "list", "example", *manual, mode="invalid")
    run(5, "list", "example", *manual, mode="redirect")
    assert trace == ["CONNECT", "getStickerSet"]
    start = time.monotonic()
    run(0, "list", "example", "-x", proxy_url, "--retry", "1", mode="rate")
    assert time.monotonic() - start >= 1
    assert trace == ["CONNECT", "getStickerSet"] * 2

    config = work / "配置 文件.json"
    config.write_text('{"network":{"proxy_mode":"manual"}}', encoding="utf-8")
    run(2, "check", "--config", str(config))
    assert not trace
    config.write_text('{"network":{"proxy_mode":"manual","proxy_mode":"auto"}}', encoding="utf-8")
    run(2, "check", "--config", str(config))
    assert not trace
    config.write_text(json.dumps({"network": {"proxy_mode": "manual", "proxy_url": proxy_url},
                                  "download": {"output_dir": "中文 目录"}}), encoding="utf-8")
    run(0, "list", "example", "--config", str(config), "--no-proxy", env={"NO_PROXY": ""})
    assert trace == ["direct", "getStickerSet"]
    download = ["download", "CON", "--config", str(config)]
    folder = work / "中文 目录" / "_CON"
    run(2, *download, "--select", "4")
    assert not folder.exists()
    run(5, *download, mode="rate_block")
    assert trace == ["CONNECT", "getStickerSet", "CONNECT", "getFile"]
    run(0, *download, "--select", "3,1,3")
    assert trace == ["CONNECT", "getStickerSet", "CONNECT", "getFile", "CONNECT", "1",
                     "CONNECT", "getFile", "CONNECT", "3"]
    assert (folder / "001.webp").read_bytes() == samples[0]
    assert (folder / "003.webm").read_bytes() == samples[2]
    run(0, *download)
    assert trace == ["CONNECT", "getStickerSet", "CONNECT", "getFile", "CONNECT", "2"]
    target = folder / "002.tgs"
    assert target.read_bytes() == samples[1]
    run(0, *download, "--on-conflict", "rename", "--select", "2")
    assert (folder / "002_1.tgs").read_bytes() == samples[1]
    target.write_bytes(b"keep")
    run(7, *download, "--on-conflict", "overwrite", mode="bad_file")
    assert target.read_bytes() == b"keep"
    run(5, *download, "--select", "2", "--on-conflict", "overwrite", mode="unsafe")
    assert trace == ["CONNECT", "getStickerSet", "CONNECT", "getFile"]
    run(5, *download, "--select", "2", "--on-conflict", "overwrite", mode="oversize")
    assert not list(folder.glob("*.part")) and target.read_bytes() == b"keep"
    run(0, *download, "--on-conflict", "overwrite")
    assert target.read_bytes() == samples[1]

    png_only = [*download, "--format", "png", "--select", "1", "--no-keep-original",
                "--output", "png"]
    run(0, *png_only)
    png = work / "png" / "_CON" / "001.png"
    original_png = png.read_bytes()
    assert original_png.startswith(b"\x89PNG\r\n\x1a\n") and not png.with_suffix(".webp").exists()
    assert "跳过 1" in run(0, *png_only)
    assert trace == ["CONNECT", "getStickerSet"]
    run(5, *png_only, "--on-conflict", "overwrite", mode="broken_webp")
    assert not png.with_suffix(".webp").exists()
    run(6, *png_only, "--on-conflict", "overwrite", mode="decode_error")
    assert png.with_suffix(".webp").exists()
    assert png.read_bytes() == original_png and not list(work.rglob("*.part"))
    mixed = work / "mixed" / "_CON"
    assert "TGS" in run(7, *download, "--format", "auto", "--output", "mixed")
    assert (mixed / "001.png").read_bytes() == original_png
    assert (mixed / "001.webp").read_bytes() == samples[0]
    assert (mixed / "002.tgs").read_bytes() == samples[1]
    assert (mixed / "003.webm").read_bytes() == samples[2]
    assert not list(mixed.glob("*.gif"))
    run(6 if os.getenv("TG_TEST_TGS") else 8, *download, "--format", "png", "--select", "2", "--no-keep-original", "--output", "raw")
    assert (work / "raw" / "_CON" / "002.tgs").read_bytes() == samples[1]
    config.write_text(json.dumps({"network": {"proxy_mode": "manual", "proxy_url": proxy_url},
                                  "convert": {"animated_format": "original"},
                                  "download": {"keep_original": False}}), encoding="utf-8")
    run(0, *download, "--format", "auto", "--output", "configured")
    configured = work / "configured" / "_CON"
    assert (configured / "001.png").read_bytes() == original_png
    assert not (configured / "001.webp").exists()
    assert (configured / "003.webm").read_bytes() == samples[2]
    if os.getenv("TG_TEST_MEDIA"):
        samples[2] = Path(__file__).with_name("alpha.webm").read_bytes()
        video = [*download, "--select", "3", "--format", "gif", "--no-keep-original"]
        assert "FFmpeg" in run(8, *video, "--output", "missing", env={"PATH": ""})
        assert (work / "missing/_CON/003.webm").read_bytes() == samples[2]
        run(0, *video, "--output", "video")
        result = work / "video/_CON/003.gif"
        assert result.read_bytes().startswith(b"GIF89a") and not result.with_suffix(".webm").exists()
        run(0, *video, "--output", "video")
        assert trace == ["CONNECT", "getStickerSet"]
        if os.getenv("TG_TEST_TGS"):
            samples[1] = Path(__file__).with_name("alpha.tgs").read_bytes()
            vector = [*download, "--select", "2", "--no-keep-original", "--output", "vector"]
            run(8, *vector, "--format", "gif", env={"PATH": ""})
            assert (work / "vector/_CON/002.tgs").read_bytes() == samples[1]
            run(0, *vector, "--format", "png", "--frame", "5", env={"PATH": ""})
            assert (work / "vector/_CON/002.png").read_bytes().startswith(b"\x89PNG")
            run(0, *vector, "--format", "gif")
            assert (work / "vector/_CON/002.gif").read_bytes().startswith(b"GIF89a")


def make_certificate(cert, key):
    subprocess.run([openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1",
                    "-keyout", str(key), "-out", str(cert)], check=True, stderr=subprocess.PIPE)

with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    cert, key = work / "cert.pem", work / "key.pem"
    make_certificate(cert, key)
    tls.load_cert_chain(cert, key)
    origin, proxy = server(False), server(True)
    proxy_url = "http://127.0.0.1:" + str(proxy.server_address[1])
    try:
        if sys.argv[3:] == ["gui"]:
            env = {"TG_PROXY_PASSWORD": password, "PATH": ""}
            render_tgs = os.getenv("TG_TEST_TGS") and os.getenv("TG_TEST_MEDIA")
            if render_tgs:
                samples[1] = Path(__file__).with_name("alpha.tgs").read_bytes()
            if os.getenv("TG_TEST_MEDIA"):
                samples[2] = Path(__file__).with_name("alpha.webm").read_bytes()
                env["TG_TEST_FFMPEG_DIR"] = str(Path(shutil.which("ffmpeg")).parent)
            run(0, "integration", mode="gui", env=env)
            assert "direct" not in trace and "getMe" in trace
            assert "preview_webp" in trace and "preview_jpg" in trace
            assert "1" in trace and ("2" in trace) == bool(render_tgs) and "3" in trace
            folder = work / "中文 图包" / "example"
            assert (folder / "001.png").read_bytes().startswith(b"\x89PNG")
            assert (folder / "003.webm").read_bytes() == samples[2]
            if render_tgs:
                assert (folder / "002.gif").read_bytes().startswith(b"GIF89a\x20\x00\x10\x00")
            else:
                assert not (folder / "002.tgs").exists()
            if os.getenv("TG_TEST_MEDIA"):
                gif = (folder / "003.gif").read_bytes()
                assert gif.startswith(b"GIF89a\x20\x00\x10\x00")
            assert not list(work.rglob("*.part"))
        else:
            exercise()
    finally:
        for service in (proxy, origin):
            service.shutdown()
            service.server_close()
