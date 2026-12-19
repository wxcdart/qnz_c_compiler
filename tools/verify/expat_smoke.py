#!/usr/bin/env python3
"""Pinned expat 2.6.4 x86-64 -O0/-O2/-O3 build + smoke gate (Sprint 768)."""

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

EXPAT_VERSION = "2.6.4"
EXPAT_TAG = "R_2_6_4"
EXPAT_URL = (
    f"https://github.com/libexpat/libexpat/releases/download/{EXPAT_TAG}/"
    f"expat-{EXPAT_VERSION}.tar.xz"
)
EXPAT_SHA256 = (
    "a695629dae047055b37d50a0ff4776d1d45d0a4c842cf4ccee158441f55ff7ee"
)

SMOKE_HARNESS_C = r"""
#include <stdio.h>
#include <string.h>
#include <expat.h>

typedef struct {
    int depth;
    int seen_root;
    int seen_item;
    char attr_val[32];
    char cdata[64];
    int cdata_len;
} ParseState;

static void XMLCALL start_elem(void *userData, const XML_Char *name, const XML_Char **atts) {
    ParseState *st = (ParseState *)userData;
    st->depth++;
    if (strcmp(name, "root") == 0) st->seen_root++;
    if (strcmp(name, "item") == 0) {
        st->seen_item++;
        for (int i = 0; atts[i]; i += 2) {
            if (strcmp(atts[i], "k") == 0) {
                snprintf(st->attr_val, sizeof(st->attr_val), "%s", atts[i + 1]);
            }
        }
    }
}

static void XMLCALL end_elem(void *userData, const XML_Char *name) {
    (void)name;
    ParseState *st = (ParseState *)userData;
    st->depth--;
}

static void XMLCALL char_data(void *userData, const XML_Char *s, int len) {
    ParseState *st = (ParseState *)userData;
    if (st->cdata_len + len < (int)sizeof(st->cdata)) {
        memcpy(st->cdata + st->cdata_len, s, (size_t)len);
        st->cdata_len += len;
        st->cdata[st->cdata_len] = '\0';
    }
}

int main(void) {
    const char *xml = "<root><item k=\"v1\">hello expat</item></root>";
    ParseState st;
    memset(&st, 0, sizeof(st));

    XML_Parser p = XML_ParserCreate(NULL);
    if (!p) return 1;
    XML_SetUserData(p, &st);
    XML_SetElementHandler(p, start_elem, end_elem);
    XML_SetCharacterDataHandler(p, char_data);

    if (XML_Parse(p, xml, (int)strlen(xml), XML_TRUE) == XML_STATUS_ERROR) {
        XML_ParserFree(p);
        return 2;
    }
    XML_ParserFree(p);

    if (st.depth != 0 || st.seen_root != 1 || st.seen_item != 1) return 3;
    if (strcmp(st.attr_val, "v1") != 0) return 4;
    if (strcmp(st.cdata, "hello expat") != 0) return 5;

    printf("expat_smoke ok\n");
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
    tarball = cache_dir / f"expat-{EXPAT_VERSION}.tar.xz"
    if tarball.exists() and sha256_file(tarball) == EXPAT_SHA256:
        return tarball
    print(f"Downloading expat {EXPAT_VERSION} from {EXPAT_URL} ...")
    urllib.request.urlretrieve(EXPAT_URL, tarball)
    actual = sha256_file(tarball)
    if actual != EXPAT_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {EXPAT_SHA256}"
        )
    return tarball


def run_level(zerocc: Path, tarball: Path, workdir: Path, level: int) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(tarball, "r:xz") as tf:
        tf.extractall(lvl_dir)
    src = lvl_dir / f"expat-{EXPAT_VERSION}"
    inst = lvl_dir / "inst"

    env = os.environ.copy()
    env["CC"] = str(zerocc)
    env["CFLAGS"] = f"--bundled-sysroot -O{level}"
    env["LDFLAGS"] = "--bundled-sysroot"
    subprocess.run(
        [
            "./configure",
            f"--prefix={inst}",
            "--disable-shared",
            "--enable-static",
            "--without-docbook",
            "--without-xmlwf",
            "--without-examples",
            "--without-tests",
        ],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    jobs = str(os.cpu_count() or 4)
    subprocess.run(
        ["make", f"-j{jobs}"],
        cwd=src,
        env=env,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    subprocess.run(
        ["make", "install"],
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
            str(inst / "lib" / "libexpat.a"),
            "-o",
            str(harness_bin),
        ],
        check=True,
    )
    res = subprocess.run([str(harness_bin)], check=True, capture_output=True, text=True)
    if "expat_smoke ok" not in res.stdout:
        raise RuntimeError(f"O{level} unexpected stdout: {res.stdout!r}")
    print(f"[PASS] expat {EXPAT_VERSION} x86-64 -O{level} (build + XML_Parse/element/cdata)")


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
        help="Optional pre-downloaded expat tarball",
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
    with tempfile.TemporaryDirectory(prefix="zerocc_expat_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarball, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
