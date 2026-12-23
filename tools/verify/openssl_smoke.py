#!/usr/bin/env python3
"""Pinned OpenSSL 3.5.10 LTS x86-64 -O0/-O2/-O3 build + crypto smoke
gate (Sprint 1043).

OpenSSL's perl ./Configure drives the build through a zerocc
--bundled-sysroot wrapper (static musl). Configuration is
linux-x86_64, no-shared (static libcrypto/libssl + apps/openssl),
no-asm (portable C, no perlasm), no-tests, no-docs,
no-engine (deprecated engines need kernel UAPI headers musl lacks),
no-module (ELF -shared output is not implemented; providers build
statically instead of as legacy.so). The smoke runs
the built `openssl` binary: version, SHA-256 and SHA3-256 digests of
known input, HMAC-SHA256 with a fixed key, and AES-256-CBC encrypt
with fixed key/IV, all checked byte-for-byte against known vectors.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()

VERSION = "3.5.10"
URL = (f"https://github.com/openssl/openssl/releases/download/"
       f"openssl-{VERSION}/openssl-{VERSION}.tar.gz")
SHA256 = "809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03"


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
    tarball = cache_dir / f"openssl-{VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == SHA256:
        return tarball
    print(f"Downloading OpenSSL {VERSION} from {URL} ...")
    tmp = tarball.with_suffix(".tmp")
    urllib.request.urlretrieve(URL, tmp)
    actual = sha256_file(tmp)
    if actual != SHA256:
        tmp.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {SHA256}"
        )
    tmp.replace(tarball)
    return tarball


def run(cmd, cwd=None, timeout=3600, stdin=None, env=None):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True,
                       timeout=timeout, input=stdin, env=env)
    if r.returncode != 0:
        tail = (r.stdout + r.stderr)[-4000:].decode(errors="replace")
        raise RuntimeError(f"command failed ({r.returncode}): {cmd}\n{tail}")
    return r


def smoke_level(level: int, tarball: Path, work: Path) -> None:
    with tarfile.open(tarball) as tf:
        tf.extractall(work, filter="data")
    src = work / f"openssl-{VERSION}"
    wrapper = work / "zcc.sh"
    zerocc = ROOT / "build" / "bin" / "zerocc"
    wrapper.write_text(
        f'#!/bin/sh\nexec "{zerocc}" --bundled-sysroot "$@"\n'
    )
    wrapper.chmod(0o755)
    env = dict(os.environ, CC=str(wrapper))
    run(["./Configure", "linux-x86_64", "no-shared", "no-asm",
         "no-tests", "no-docs", "no-engine", "no-module", f"-O{level}"],
        cwd=src, env=env, timeout=600)
    jobs = min(os.cpu_count() or 2, 4)
    run(["make", f"-j{jobs}", "build_sw"], cwd=src)
    openssl = src / "apps" / "openssl"
    if not openssl.exists():
        raise RuntimeError("apps/openssl was not produced")
    objs = len(list(src.rglob("*.o")))
    print(f"[BUILD] OpenSSL {VERSION} x86-64 -O{level}: {objs} objects")

    r = run([str(openssl), "version"], timeout=60)
    if f"OpenSSL {VERSION}" not in r.stdout.decode():
        raise RuntimeError(f"openssl version mismatch: {r.stdout!r}")

    # SHA-256("abc") and SHA3-256("abc"), NIST vectors.
    r = run([str(openssl), "dgst", "-sha256"], stdin=b"abc", timeout=60)
    want = ("ba7816bf8f01cfea414140de5dae2223"
            "b00361a396177a9cb410ff61f20015ad")
    if want not in r.stdout.decode():
        raise RuntimeError(f"sha256 mismatch: {r.stdout!r}")
    r = run([str(openssl), "dgst", "-sha3-256"], stdin=b"abc", timeout=60)
    want = ("3a985da74fe225b2045c172d6bd390bd"
            "855f086e3e9d525b46bfe24511431532")
    if want not in r.stdout.decode():
        raise RuntimeError(f"sha3-256 mismatch: {r.stdout!r}")

    # HMAC-SHA256, RFC 4231 test case 1 (key = 20 x 0x0b, data "Hi There").
    r = run([str(openssl), "mac", "-macopt",
             "hexkey:0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b",
             "-macopt", "digest:SHA256", "HMAC"],
            stdin=b"Hi There", timeout=60)
    want = ("b0344c61d8db38535ca8afceaf0bf12b"
            "881dc200c9833da726e9376c2e32cff7")
    if want not in r.stdout.decode().lower():
        raise RuntimeError(f"hmac-sha256 mismatch: {r.stdout!r}")

    # AES-256-CBC, NIST SP 800-38A F.2.5 first block, no padding.
    key = "603deb1015ca71be2b73aef0857d7781" \
          "1f352c073b6108d72d9810a30914dff4"
    iv = "000102030405060708090a0b0c0d0e0f"
    pt = bytes.fromhex("6bc1bee22e409f96e93d7e117393172a")
    r = run([str(openssl), "enc", "-aes-256-cbc", "-K", key, "-iv", iv,
             "-nopad"], stdin=pt, timeout=60)
    want = bytes.fromhex("f58c4c04d6e5f1ba779eabfb5f7bfbd6")
    if r.stdout != want:
        raise RuntimeError(f"aes-256-cbc mismatch: {r.stdout.hex()}")

    print(f"[PASS] OpenSSL {VERSION} x86-64 -O{level} "
          "(configure + build + version/digest/HMAC/AES smoke)")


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
        with tempfile.TemporaryDirectory(prefix=f"openssl-smoke-O{level}-") as td:
            smoke_level(level, tarball, Path(td))
    return 0


if __name__ == "__main__":
    sys.exit(main())
