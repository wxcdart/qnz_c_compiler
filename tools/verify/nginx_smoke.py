#!/usr/bin/env python3
"""Pinned nginx 1.28.3 x86-64 -O0/-O2/-O3 build + config/HTTP smoke
gate (Sprint 781).

nginx's own ./configure drives feature probes through a zerocc
--bundled-sysroot wrapper (static musl probe binaries run on the
host), then `make` builds objs/nginx. PCRE, OpenSSL, and zlib are
not used: http_rewrite and http_gzip are disabled, SSL is off by
default. The smoke runs `nginx -t`, serves a static file and a
stub_status location on a loopback port, and checks the HTTP
responses byte-for-byte where deterministic.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import socket
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()

VERSION = "1.28.3"
URL = f"https://nginx.org/download/nginx-{VERSION}.tar.gz"
SHA256 = "2c96a946bfb0882a21744ed429770a2123ae1828c7c48665092993ddee91a918"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path) -> Path:
    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"nginx-{VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == SHA256:
        return tarball
    print(f"Downloading nginx {VERSION} from {URL} ...")
    urllib.request.urlretrieve(URL, tarball)
    actual = sha256_file(tarball)
    if actual != SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {SHA256}"
        )
    return tarball


def run(cmd, cwd=None, timeout=900):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                       timeout=timeout)
    if r.returncode != 0:
        tail = (r.stdout + r.stderr)[-4000:]
        raise RuntimeError(f"command failed ({r.returncode}): {cmd}\n{tail}")
    return r


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def http_get(port: int, path: str) -> bytes:
    with socket.create_connection(("127.0.0.1", port), timeout=10) as s:
        s.sendall(f"GET {path} HTTP/1.0\r\nHost: localhost\r\n\r\n".encode())
        chunks = []
        while True:
            data = s.recv(65536)
            if not data:
                break
            chunks.append(data)
    return b"".join(chunks)


def smoke_level(level: int, tarball: Path, work: Path) -> None:
    src = work / f"nginx-{VERSION}"
    with tarfile.open(tarball) as tf:
        tf.extractall(work, filter="data")
    prefix = work / "prefix"
    wrapper = work / "zcc.sh"
    zerocc = ROOT / "build" / "bin" / "zerocc"
    wrapper.write_text(
        f'#!/bin/sh\nexec "{zerocc}" --bundled-sysroot "$@"\n'
    )
    wrapper.chmod(0o755)
    run([
        "./configure",
        f"--prefix={prefix}",
        f"--with-cc={wrapper}",
        f"--with-cc-opt=-O{level}",
        "--without-http_rewrite_module",
        "--without-http_gzip_module",
        "--with-http_stub_status_module",
    ], cwd=src)
    run(["make", f"-j{os.cpu_count() or 2}"], cwd=src)
    nginx = src / "objs" / "nginx"
    if not nginx.exists():
        raise RuntimeError("objs/nginx was not produced")
    objs = len(list((src / "objs").rglob("*.o")))
    print(f"[BUILD] nginx {VERSION} x86-64 -O{level}: {objs} objects")

    r = run([str(nginx), "-v"])
    if VERSION not in (r.stdout + r.stderr):
        raise RuntimeError(f"nginx -v mismatch: {r.stdout} {r.stderr}")

    port = free_port()
    html = work / "html"
    html.mkdir()
    (html / "index.html").write_text("zerocc nginx smoke\n")
    for d in ("logs", "client_body_temp", "proxy_temp", "fastcgi_temp",
              "uwsgi_temp", "scgi_temp"):
        (work / d).mkdir(exist_ok=True)
    conf = work / "nginx.conf"
    conf.write_text(f"""
worker_processes 1;
daemon off;
master_process off;
pid {work}/logs/nginx.pid;
error_log {work}/logs/error.log;
events {{ worker_connections 64; }}
http {{
    access_log {work}/logs/access.log;
    client_body_temp_path {work}/client_body_temp;
    proxy_temp_path {work}/proxy_temp;
    fastcgi_temp_path {work}/fastcgi_temp;
    uwsgi_temp_path {work}/uwsgi_temp;
    scgi_temp_path {work}/scgi_temp;
    server {{
        listen 127.0.0.1:{port};
        root {html};
        location / {{ index index.html; }}
        location = /status {{ stub_status; }}
    }}
}}
""")
    run([str(nginx), "-t", "-c", str(conf), "-p", str(work)])
    proc = subprocess.Popen(
        [str(nginx), "-c", str(conf), "-p", str(work)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
    )
    try:
        deadline = time.time() + 15
        body = None
        while time.time() < deadline:
            if proc.poll() is not None:
                out, err = proc.communicate()
                raise RuntimeError(f"nginx exited early: {out} {err}")
            try:
                body = http_get(port, "/")
                break
            except OSError:
                time.sleep(0.1)
        if body is None:
            raise RuntimeError("nginx did not answer within 15s")
        if b"200 OK" not in body or not body.endswith(b"zerocc nginx smoke\n"):
            raise RuntimeError(f"GET / mismatch: {body!r}")
        body = http_get(port, "/status")
        if b"200 OK" not in body or b"Active connections:" not in body:
            raise RuntimeError(f"GET /status mismatch: {body!r}")
        body = http_get(port, "/missing")
        if b"404" not in body.split(b"\r\n", 1)[0]:
            raise RuntimeError(f"GET /missing mismatch: {body!r}")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
    print(f"[PASS] nginx {VERSION} x86-64 -O{level} "
          "(configure + build + config/HTTP smoke)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--levels", nargs="+", type=int, default=[0, 2, 3])
    ap.add_argument("--cache-dir", default="/tmp/zerocc_tarball_cache")
    args = ap.parse_args()
    if not (ROOT / "build" / "bin" / "zerocc").exists():
        print("build/bin/zerocc missing; run make rebuild first",
              file=sys.stderr)
        return 1
    if not (ROOT / "build" / "sysroot" / "x86_64").exists():
        print("build/sysroot/x86_64 missing; run make sysroot first",
              file=sys.stderr)
        return 1
    tarball = ensure_tarball(Path(args.cache_dir))
    for level in args.levels:
        with tempfile.TemporaryDirectory(prefix=f"nginx-smoke-O{level}-") as td:
            smoke_level(level, tarball, Path(td))
    return 0


if __name__ == "__main__":
    sys.exit(main())
