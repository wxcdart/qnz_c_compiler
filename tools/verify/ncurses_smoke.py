#!/usr/bin/env python3
"""Pinned ncurses 6.5 x86-64 O0/O2/O3 build + terminfo/pad/window smoke gate."""

from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root  # noqa: E402

ROOT = find_repo_root()
NCURSES_VERSION = "6.5"
NCURSES_URL = "https://ftp.gnu.org/pub/gnu/ncurses/ncurses-6.5.tar.gz"
NCURSES_SHA256 = (
    "136d91bc269a9a5785e5f9e980bc76ab57428f604ce3e5a5a90cebc767971cc6"
)

SMOKE_HARNESS_C = r"""
#include <curses.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    FILE *outf = fopen("/dev/null", "w");
    FILE *inf = fopen("/dev/null", "r");
    if (!outf || !inf) return 1;

    SCREEN *scr = newterm("dumb", outf, inf);
    if (!scr) return 2;
    set_term(scr);

    WINDOW *pad = newpad(10, 40);
    if (!pad) return 3;
    wattron(pad, A_BOLD);
    mvwprintw(pad, 2, 3, "ncurses %d", 65);
    wattroff(pad, A_BOLD);

    chtype ch = mvwinch(pad, 2, 3);
    if ((ch & A_CHARTEXT) != 'n') return 4;
    if ((ch & A_BOLD) == 0) return 5;

    WINDOW *dst = newpad(10, 40);
    if (!dst) return 6;
    if (copywin(pad, dst, 2, 3, 0, 0, 0, 9, FALSE) != OK) return 7;
    if ((mvwinch(dst, 0, 0) & A_CHARTEXT) != 'n') return 8;
    if ((mvwinch(dst, 0, 9) & A_CHARTEXT) != '5') return 9;

    delwin(dst);
    delwin(pad);
    endwin();
    delscreen(scr);
    fclose(outf);
    fclose(inf);
    printf("ncurses_smoke ok\n");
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
    tarball = cache_dir / f"ncurses-{NCURSES_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == NCURSES_SHA256:
        return tarball
    print(f"Downloading ncurses {NCURSES_VERSION} from {NCURSES_URL} ...")
    urllib.request.urlretrieve(NCURSES_URL, tarball)
    actual = sha256_file(tarball)
    if actual != NCURSES_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {NCURSES_SHA256}"
        )
    return tarball


def run_level(
    zerocc: Path,
    tarball: Path,
    workdir: Path,
    level: int,
) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(tarball, "r:gz") as tf:
        tf.extractall(lvl_dir)
    src = lvl_dir / f"ncurses-{NCURSES_VERSION}"

    env = os.environ.copy()
    env["CC"] = str(zerocc)
    env["CFLAGS"] = f"--bundled-sysroot -O{level}"
    env["LDFLAGS"] = "--bundled-sysroot"
    inst = lvl_dir / "inst"
    subprocess.run(
        [
            "./configure",
            f"--prefix={inst}",
            "--without-cxx",
            "--without-cxx-binding",
            "--without-ada",
            "--without-manpages",
            "--without-tests",
            "--without-progs",
            "--without-debug",
            "--with-normal",
            "--without-shared",
            "--with-fallbacks=dumb,vt100",
        ],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    jobs = str(os.cpu_count() or 4)
    subprocess.run(
        ["make", f"-j{jobs}", "libs"],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    subprocess.run(
        ["make", "install.libs", "install.includes"],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )

    harness_c = lvl_dir / "smoke.c"
    harness_c.write_text(SMOKE_HARNESS_C, encoding="utf-8")
    harness_bin = lvl_dir / "smoke"
    libs = sorted((inst / "lib").glob("libncurses*.a"))
    if not libs:
        libs = sorted((src / "lib").glob("libncurses*.a"))
    if not libs:
        raise RuntimeError(f"no libncurses*.a found in {inst / 'lib'} or {src / 'lib'}")
    subprocess.run(
        [
            str(zerocc),
            "--bundled-sysroot",
            f"-I{src / 'include'}",
            f"-I{inst / 'include'}",
            f"-I{inst / 'include' / 'ncurses'}",
            f"-O{level}",
            str(harness_c),
            str(libs[0]),
            "-o",
            str(harness_bin),
        ],
        check=True,
    )
    res = subprocess.run([str(harness_bin)], check=True, capture_output=True, text=True)
    if "ncurses_smoke ok" not in res.stdout:
        raise RuntimeError(f"O{level} unexpected stdout: {res.stdout!r}")
    print(f"[PASS] ncurses {NCURSES_VERSION} x86-64 -O{level} (build + newterm/pad/copywin)")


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
        help="Optional pre-downloaded ncurses tarball",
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
    with tempfile.TemporaryDirectory(prefix="zerocc_ncurses_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarball, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
