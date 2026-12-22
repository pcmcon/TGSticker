"""仅使用回环地址。临时证书只交给测试程序，不修改系统信任库。"""
import base64
import json
import os
from pathlib import Path
import secrets
import select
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


class BatchProbe:
    def __init__(self, width):
        self.width = width
        self.barrier = threading.Barrier(width, timeout=4)
        self.lock = threading.Lock()
        self.active = self.peak = 0
        self.completed = []
        self.release = {phase: threading.Event() for phase in ("path", "body")}

    def arrive(self, phase, number):
        with self.lock:
            self.active += 1
            self.peak = max(self.peak, self.active)
        self.barrier.wait()
        if self.width > 1 and number == "1":
            assert self.release[phase].wait(3)
        with self.lock:
            self.completed.append((phase, number))
            self.active -= 1
        if number == "2":
            self.release[phase].set()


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
        if scenario == "batch":
            stickers = [dict(stickers[0], file_id=str(i)) for i in range(1, 17)]
        if scenario == "gui":
            if parsed.query == "name=busy":
                for item in stickers:
                    item["file_id"] = "busy" + item["file_id"]
            if parsed.query == "name=slow":
                time.sleep(1)
            stickers[0]["thumbnail"] = {"file_id": "preview_webp"}
            stickers[1]["thumbnail"] = {"file_id": "preview_jpg"}
        return 200, {"ok": True, "result": {"title": "测试贴纸", "stickers": stickers}}
    if method == "getFile":
        if scenario == "rate_block":
            return 200, {"ok": False, "error_code": 429, "parameters": {"retry_after": 600}}
        number = parsed.query.split("=")[-1]
        if scenario == "gui" and number.startswith("busy"):
            time.sleep(2)
        if scenario == "batch":
            probe.arrive("path", number)
        if scenario in ("limited", "retry", "denied"):
            events.append((number, time.monotonic()))
            if number == "2" and scenario == "denied":
                return 401, {}
            if number == "2" and sum(n == "2" for n, _ in events) == 1:
                return 429, {"parameters": {"retry_after": 1}}
        path = "../escape" if scenario == "unsafe" else "stickers/" + number
        return 200, {"ok": True, "result": {"file_path": path}}
    if scenario == "batch":
        probe.arrive("body", method)
        return 200, samples[0] + method.encode()
    if scenario == "body_retry":
        events.append((method, time.monotonic()))
        if trace.count(method) == 1 and method in ("1", "2"):
            if method == "1":
                return 503, {}
            return 200, {"ok": False, "error_code": 429, "parameters": {"retry_after": 1}}
    if scenario == "retry":
        events.append(("body", time.monotonic()))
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


def read_exact(conn, size):
    data = bytearray()
    while len(data) < size:
        part = conn.recv(size - len(data))
        if not part:
            raise ConnectionError()
        data.extend(part)
    return bytes(data)


def socks_handshake(conn):
    # 仅接受测试服务的回环目标。记录地址类型，验证 DNS 由哪一端处理。
    trace.append("SOCKS")
    version, count = read_exact(conn, 2)
    methods = read_exact(conn, count)
    login = scenario in ("login", "gui")
    method = 2 if login else 0
    if version != 5 or method not in methods:
        conn.sendall(b"\x05\xff")
        return False
    conn.sendall(bytes((5, method)))
    if login:
        version, length = read_exact(conn, 2)
        user = read_exact(conn, length)
        secret = read_exact(conn, read_exact(conn, 1)[0])
        if version != 1 or user != b"local" or secret != password.encode():
            conn.sendall(b"\x01\x01")
            return False
        conn.sendall(b"\x01\x00")
    if read_exact(conn, 3) != b"\x05\x01\x00":
        return False
    kind = read_exact(conn, 1)[0]
    if kind == 3:
        if read_exact(conn, read_exact(conn, 1)[0]) != b"localhost":
            return False
        trace.append("domain")
    elif kind in (1, 4):
        address = read_exact(conn, 4 if kind == 1 else 16)
        if address not in (socket.inet_aton("127.0.0.1"), bytes(15) + b"\x01"):
            return False
        trace.append("ip")
    else:
        return False
    if int.from_bytes(read_exact(conn, 2), "big") != origin.server_address[1]:
        return False
    status = 2 if scenario == "deny" else 0
    conn.sendall(bytes((5, status, 0, 1, 127, 0, 0, 1, 0, 0)))
    return not status


def http_connect(conn):
    req = headers(conn)
    if not req:
        return False
    trace.append("CONNECT")
    if req[0].split()[:2] != ["CONNECT", f"127.0.0.1:{origin.server_address[1]}"]:
        return False
    if (scenario == "batch407" and "getStickerSet" in trace) or scenario == "407" or (scenario in ("login", "gui") and
                             "Proxy-Authorization: " + authorization not in req):
        conn.sendall(b'HTTP/1.1 407 Auth\r\nProxy-Authenticate: Basic realm="test"\r\n'
                     b'Content-Length: 0\r\n\r\n')
        return False
    if scenario == "tunnel":
        conn.sendall(b"HTTP/1.1 502 Error\r\nContent-Length: 0\r\n\r\n")
        return False
    conn.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
    return True


def secure_connect(conn):
    # 外层 TLS 到 HTTPS 代理，内层 TLS 数据只转发到固定的本机模拟服务。
    trace.append("HTTPS")
    with proxy_tls.wrap_socket(conn, server_side=True) as secured:
        if not http_connect(secured):
            return
        with socket.create_connection(backend.server_address, timeout=5) as local:
            while True:
                ready = [secured] if secured.pending() else select.select([secured, local], [], [], 5)[0]
                if not ready:
                    return
                for stream in ready:
                    part = stream.recv(16384)
                    if not part:
                        return
                    (local if stream is secured else secured).sendall(part)


class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        conn = self.request
        conn.settimeout(5)
        try:
            role = self.server.role
            if role == "https":
                return secure_connect(conn)
            if role == "socks" and not socks_handshake(conn):
                return
            if role == "http" and not http_connect(conn):
                return
            if role == "direct":
                trace.append("direct")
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


def server(role):
    socketserver.ThreadingTCPServer.request_queue_size = 32
    srv = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler)
    srv.role = role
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
    assert all(s not in output for s in (token, password, authorization, "/bot", proxy_url,
                                         socks_address, "https://127.0.0.1:" + str(secure.server_address[1])))
    assert "leak" not in trace and "bad_target" not in trace
    expected = code if isinstance(code, tuple) else (code,)
    if result.returncode not in expected:
        raise AssertionError((args[0], mode, result.returncode, trace, output))
    return output


def exercise_proxies():
    local = {"TG_TEST_LOCALHOST": "1"}
    credentials = {"TG_PROXY_USER": "local", "TG_PROXY_PASSWORD": password}
    for scheme, address in (("socks5", "ip"), ("socks5h", "domain")):
        url = scheme + "://" + socks_address
        opts = ["-x", url, "--retry", "0"]
        hop = ["SOCKS", address]
        result = run(0, "check", *opts, env=local)
        assert "代理隧道: 成功 " + scheme.upper() in result
        assert trace == hop + hop + ["getMe"]
        run(0, "list", "example", *opts, mode="login", env={**local, **credentials})
        assert trace == hop + ["getStickerSet"]
        run(3, "check", *opts, mode="login", env={**local, **credentials, "TG_PROXY_PASSWORD": "wrong"})
        assert trace == ["SOCKS"]
        run(3, "check", *opts, mode="login", env=local)
        assert trace == ["SOCKS"]
        run(3, "list", "example", *opts, mode="deny", env=local)
        assert trace == hop
        run(0, "list", "example", env={**local, "HTTPS_PROXY": url, "NO_PROXY": ""})
        assert trace == hop + ["getStickerSet"]
        run(0, "list", "example", "--no-proxy", env={"HTTPS_PROXY": url, "NO_PROXY": ""})
        assert trace == ["direct", "getStickerSet"]
        run(0, "list", "example", "-x", url, "--retry", "1", mode="rate", env=local)
        assert trace == (hop + ["getStickerSet"]) * 2
        config = work / (scheme + ".json")
        config.write_text(json.dumps({"network": {"proxy_mode": "manual", "proxy_url": url}}))
        run(0, "download", "example", "--config", str(config), "--select", "1",
            "--output", scheme, env=local)
        assert trace == hop + ["getStickerSet"] + hop + ["getFile"] + hop + ["1"]
        assert (work / scheme / "example/001.webp").read_bytes() == samples[0]
        run(0, "download", "example", "--config", str(config), "--concurrency", "2",
            "--output", scheme, env=local)
        assert trace.count("SOCKS") == 5 and trace.count(hop[-1]) == 5 and "direct" not in trace
    run(2, "check", "-x", url, env={"TG_PROXY_USER": "x" * 256})
    assert not trace
    run(2, "check", "-x", url, env={"TG_PROXY_PASSWORD": password})
    assert not trace
    with socket.socket() as disabled:
        disabled.bind(("127.0.0.1", 0))
        for scheme in ("socks5", "socks5h"):
            dead = f"{scheme}://127.0.0.1:{disabled.getsockname()[1]}"
            run(3, "list", "example", "-x", dead, "--retry", "0")
            assert not trace

    url = "https://127.0.0.1:" + str(secure.server_address[1])
    opts = ["-x", url, "--retry", "0"]
    trust = {"TG_TEST_PROXY_CA": str(proxy_cert)}
    report = run((0, 8), "check", *opts, env=trust)
    if "不支持 HTTPS 代理" in report:
        assert not trace
        print("HTTPS proxy not supported by this libcurl")
        return
    assert "代理隧道: 成功 HTTPS" in report
    assert trace == ["HTTPS", "CONNECT"] * 2 + ["getMe"]
    run(0, "list", "example", *opts, mode="login", env={**trust, **credentials})
    assert trace == ["HTTPS", "CONNECT", "getStickerSet"]
    assert "407" in run(3, "list", "example", *opts, mode="407", env=trust)
    assert trace == ["HTTPS", "CONNECT"]
    run(0, "download", "example", *opts, "--output", "secure", "--concurrency", "3", env=trust)
    assert trace.count("HTTPS") == trace.count("CONNECT") == 7 and "direct" not in trace
    # 以实际收到的 CONNECT 请求为界，区分两层证书验证失败。
    assert "HTTPS 代理 TLS" in run(3, "check", *opts)
    assert trace == ["HTTPS"], trace
    result = run(3, "check", *opts, env={**trust, "TG_TEST_CA": str(proxy_cert)})
    assert "证书" in result and "HTTPS 代理 TLS" not in result
    assert trace == ["HTTPS", "CONNECT"], trace
    print("HTTPS proxy and both TLS checks passed")


def exercise_batches():
    global probe, events
    config = work / "parallel.json"
    config.write_text(json.dumps({"network": {"concurrency": 9}}))
    run(2, "download", "example", "--config", str(config))
    assert not trace
    config.write_text(json.dumps({"network": {"concurrency": 4}}))
    for width in (1, 2, 4, 8):
        probe = BatchProbe(width)
        folder = "batch" + str(width)
        args = [] if width == 4 else ["--concurrency", str(width)]
        output = run(0, "download", "example", "-x", proxy_url, "--config", str(config),
                     "--output", folder, *args, mode="batch")
        assert probe.peak == width and probe.active == 0
        assert len(probe.completed) == 32 and trace.count("CONNECT") == 33 and "direct" not in trace
        if width > 1:
            for phase in ("path", "body"):
                assert probe.completed.index((phase, "2")) < probe.completed.index((phase, "1"))
        for i in range(1, 17):
            assert (work / folder / "example" / f"{i:03}.webp").read_bytes() == samples[0] + str(i).encode()
        assert output.index("[001]") < output.index("[002]") < output.index("[016]")
    args = ["download", "example", "-x", proxy_url, "--concurrency", "2", "--output", "limits"]
    for mode, code in (("limited", 5), ("denied", 4), ("batch407", 3)):
        events = []
        output = run(code, *args, "--retry", "0", mode=mode)
        assert "direct" not in trace and not list((work / "limits").rglob("*.*"))
        if mode != "batch407":
            assert "[002]" in output and all(n != "3" for n, _ in events)
        else:
            assert "407" in output and "getFile" not in trace
    events = []
    run(0, *args, "--retry", "1", mode="retry")
    start, retried = [t for number, t in events if number == "2"]
    assert retried - start >= .99 and min(t for n, t in events if n == "body") >= retried
    assert trace.count("getFile") == 4
    run(0, *args)
    assert trace == ["CONNECT", "getStickerSet"]
    events = []
    run(0, *args, "--retry", "1", "--on-conflict", "overwrite", mode="body_retry")
    assert trace.count("getFile") == 3 and trace.count("3") == 1
    limited = next(t for n, t in events if n == "2")
    for n in ("1", "2"):
        first, second = [t for number, t in events if number == n]
        assert second - limited >= .99
    run(7, *args, "--on-conflict", "overwrite", mode="bad_file")
    assert (work / "limits/example/002.tgs").read_bytes() == samples[1]
    run(0, *args, "--on-conflict", "rename")
    assert len(list((work / "limits/example").iterdir())) == 6
    assert not list(work.rglob("*.part"))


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
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost",
                    "-keyout", str(key), "-out", str(cert)], check=True, stderr=subprocess.PIPE)

with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    cert, key = work / "cert.pem", work / "key.pem"
    make_certificate(cert, key)
    tls.load_cert_chain(cert, key)
    proxy_cert, proxy_key = work / "proxy.pem", work / "proxy.key"
    make_certificate(proxy_cert, proxy_key)
    proxy_tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    proxy_tls.load_cert_chain(proxy_cert, proxy_key)
    origin, proxy = server("direct"), server("http")
    socks, secure, backend = server("socks"), server("https"), server("backend")
    socks_address = "127.0.0.1:" + str(socks.server_address[1])
    proxy_url = "http://127.0.0.1:" + str(proxy.server_address[1])
    try:
        if sys.argv[3:] == ["gui"]:
            env = {"TG_PROXY_PASSWORD": password, "PATH": "",
                   "TG_TEST_SOCKS": "socks5h://" + socks_address}
            render_tgs = os.getenv("TG_TEST_TGS") and os.getenv("TG_TEST_MEDIA")
            if render_tgs:
                samples[1] = Path(__file__).with_name("alpha.tgs").read_bytes()
            if os.getenv("TG_TEST_MEDIA"):
                samples[2] = Path(__file__).with_name("alpha.webm").read_bytes()
                env["TG_TEST_FFMPEG_DIR"] = str(Path(shutil.which("ffmpeg")).parent)
            run(0, "integration", mode="gui", env=env)
            assert "direct" not in trace and "getMe" in trace
            assert trace[0] == "CONNECT" and trace.count("CONNECT") == 1
            assert trace.count("SOCKS") == trace.count("domain") and "ip" not in trace, trace
            # SOCKS5H 连接测试只建隧道，其他隧道一一对应请求，握手顺序可交错。
            assert trace.count("domain") == 1 + sum(e not in ("CONNECT", "SOCKS", "domain") for e in trace), trace
            assert not list((work / "取消").rglob("*.*"))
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
            exercise_batches()
            exercise()
            exercise_proxies()
    finally:
        for service in (proxy, origin, socks, secure, backend):
            service.shutdown()
            service.server_close()
