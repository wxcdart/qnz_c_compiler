#!/usr/bin/env python3
"""Pinned util-linux 2.40.2 libuuid x86-64 -O0/-O2/-O3 build + smoke gate (Sprint 767)."""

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

UTIL_LINUX_VERSION = "2.40.2"
UTIL_LINUX_URL = f"https://www.kernel.org/pub/linux/utils/util-linux/v2.40/util-linux-{UTIL_LINUX_VERSION}.tar.xz"
UTIL_LINUX_SHA256 = (
    "d78b37a66f5922d70edf3bdfb01a6b33d34ed3c3cafd6628203b2a2b67c8e8b3"
)

SMOKE_HARNESS_C = r"""
#include <stdio.h>
#include <string.h>
#include <uuid/uuid.h>

int main(void) {
    uuid_t u1, u2, u3;
    char str[37];

    uuid_generate_random(u1);
    if (uuid_is_null(u1)) return 1;

    uuid_unparse_lower(u1, str);
    if (strlen(str) != 36) return 2;

    if (uuid_parse(str, u2) != 0) return 3;
    if (uuid_compare(u1, u2) != 0) return 4;

    uuid_copy(u3, u1);
    if (uuid_compare(u1, u3) != 0) return 5;

    uuid_clear(u3);
    if (!uuid_is_null(u3)) return 6;

    printf("libuuid_smoke ok\n");
    return 0;
}
"""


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
    tarball = cache_dir / f"util-linux-{UTIL_LINUX_VERSION}.tar.xz"
    if tarball.exists() and sha256_file(tarball) == UTIL_LINUX_SHA256:
        return tarball
    print(f"Downloading util-linux {UTIL_LINUX_VERSION} from {UTIL_LINUX_URL} ...")
    urllib.request.urlretrieve(UTIL_LINUX_URL, tarball)
    actual = sha256_file(tarball)
    if actual != UTIL_LINUX_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {UTIL_LINUX_SHA256}"
        )
    return tarball


def run_level(zerocc: Path, tarball: Path, workdir: Path, level: int) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(tarball, "r:xz") as tf:
        tf.extractall(lvl_dir)
    src = lvl_dir / f"util-linux-{UTIL_LINUX_VERSION}"
    inst = lvl_dir / "inst"

    env = os.environ.copy()
    env["CC"] = str(zerocc)
    env["CFLAGS"] = f"--bundled-sysroot -D__thread= -DLOCK_EX=2 -DLOCK_UN=8 -O{level}"
    env["LDFLAGS"] = "--bundled-sysroot"
    subprocess.run(
        [
            "./configure",
            f"--prefix={inst}",
            "--disable-all-programs",
            "--enable-libuuid",
            "--disable-shared",
            "--enable-static",
            "--without-python",
            "--without-systemd",
            "--without-udev",
            "--disable-tls",
            "ac_cv_header_linux_version_h=yes",
            "ac_cv_member_struct_sockaddr_sa_len=no",
        ],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    jobs = str(os.cpu_count() or 4)
    subprocess.run(
        ["make", f"-j{jobs}", "libuuid.la"],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    subprocess.run(
        ["make", "install-uuidincHEADERS", "install-usrlib_execLTLIBRARIES"],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )

    harness_c = lvl_dir / "smoke.c"
    harness_c.write_text(SMOKE_HARNESS_C, encoding="utf-8")
    harness_bin = lvl_dir / "smoke"
    subprocess.run(
        [
            str(zerocc),
            "--bundled-sysroot",
            f"-I{inst / 'include'}",
            f"-O{level}",
            str(harness_c),
            str(inst / "lib" / "libuuid.a"),
            "-o",
            str(harness_bin),
        ],
        check=True,
    )
    res = subprocess.run([str(harness_bin)], check=True, capture_output=True, text=True)
    if "libuuid_smoke ok" not in res.stdout:
        raise RuntimeError(f"O{level} unexpected stdout: {res.stdout!r}")
    print(f"[PASS] libuuid {UTIL_LINUX_VERSION} x86-64 -O{level} (build + generate/unparse/parse/compare)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--levels",
        nargs="+",
        type=int,
        default=[0, 2, 3],
        help="Optimization levels to test (default: 0 2 3)",
    )
    parser.add_argument(
        "--tarball",
        type=Path,
        default=None,
        help="Optional pre-downloaded util-linux tarball",
    )
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=Path("/tmp/zerocc_tarball_cache"),
        help="Tarball cache directory",
    )
    args = parser.parse_args()

    zerocc = ROOT / "build" / "bin" / "zerocc"
    if not zerocc.exists():
        print(f"error: {zerocc} not found; build it first", file=sys.stderr)
        return 1
    sysroot = ROOT / "build" / "sysroot" / "x86_64"
    if not sysroot.is_dir():
        print(f"error: missing bundled sysroot {sysroot}; run `make sysroot-x86_64`", file=sys.stderr)
        return 1

    tarball = args.tarball if args.tarball else ensure_tarball(args.cache_dir)
    with tempfile.TemporaryDirectory(prefix="zerocc_libuuid_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarball, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
