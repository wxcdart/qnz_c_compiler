#!/usr/bin/env python3
"""Pinned GNU readline 8.2 x86-64 -O0/-O2/-O3 build + smoke gate (Sprint 766)."""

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

READLINE_VERSION = "8.2"
READLINE_URL = f"https://ftp.gnu.org/gnu/readline/readline-{READLINE_VERSION}.tar.gz"
READLINE_SHA256 = (
    "3feb7171f16a84ee82ca18a36d7b9be109a52c04f492a053331d7d1095007c35"
)

SMOKE_HARNESS_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <readline/readline.h>
#include <readline/history.h>

char PC = 0;
char *BC = 0;
char *UP = 0;
int tgetent(char *bp, const char *name) { (void)bp; (void)name; return 1; }
int tgetflag(const char *id) { (void)id; return 0; }
int tgetnum(const char *id) { (void)id; return -1; }
char *tgetstr(const char *id, char **area) { (void)id; (void)area; return 0; }
char *tgoto(const char *cap, int col, int row) { (void)cap; (void)col; (void)row; return ""; }
int tputs(const char *str, int affcnt, int (*putc_fn)(int)) { (void)str; (void)affcnt; (void)putc_fn; return 0; }

int main(void) {
    using_history();
    add_history("echo hello");
    add_history("ls -la");
    HIST_ENTRY *e = history_get(1);
    if (!e || strcmp(e->line, "echo hello") != 0) return 1;
    HIST_ENTRY *e2 = history_get(2);
    if (!e2 || strcmp(e2->line, "ls -la") != 0) return 2;

    char *expanded = NULL;
    int rc = history_expand("!!", &expanded);
    if (rc != 1 || !expanded || strcmp(expanded, "ls -la") != 0) return 3;
    free(expanded);

    char cmd[] = "set editing-mode vi";
    if (rl_parse_and_bind(cmd) != 0) return 4;
    const char *mode = rl_variable_value("editing-mode");
    if (!mode || strcmp(mode, "vi") != 0) return 5;

    printf("readline_smoke ok\n");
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
    tarball = cache_dir / f"readline-{READLINE_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == READLINE_SHA256:
        return tarball
    print(f"Downloading readline {READLINE_VERSION} from {READLINE_URL} ...")
    urllib.request.urlretrieve(READLINE_URL, tarball)
    actual = sha256_file(tarball)
    if actual != READLINE_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {READLINE_SHA256}"
        )
    return tarball


def run_level(zerocc: Path, tarball: Path, workdir: Path, level: int) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(tarball, "r:gz") as tf:
        tf.extractall(lvl_dir)
    src = lvl_dir / f"readline-{READLINE_VERSION}"
    inst = lvl_dir / "inst"

    env = os.environ.copy()
    env["CC"] = str(zerocc)
    env["CFLAGS"] = f"--bundled-sysroot -DF_GETFL=3 -DF_SETFL=4 -O{level}"
    env["LDFLAGS"] = "--bundled-sysroot"
    subprocess.run(
        [
            "./configure",
            f"--prefix={inst}",
            "--disable-shared",
            "--enable-static",
        ],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    jobs = str(os.cpu_count() or 4)
    subprocess.run(
        ["make", f"-j{jobs}", "static"],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    subprocess.run(
        ["make", "install-static"],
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
            str(inst / "lib" / "libreadline.a"),
            "-o",
            str(harness_bin),
        ],
        check=True,
    )
    res = subprocess.run([str(harness_bin)], check=True, capture_output=True, text=True)
    if "readline_smoke ok" not in res.stdout:
        raise RuntimeError(f"O{level} unexpected stdout: {res.stdout!r}")
    print(f"[PASS] readline {READLINE_VERSION} x86-64 -O{level} (build + history/expand/bind)")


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
        help="Optional pre-downloaded readline tarball",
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
    with tempfile.TemporaryDirectory(prefix="zerocc_readline_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarball, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
