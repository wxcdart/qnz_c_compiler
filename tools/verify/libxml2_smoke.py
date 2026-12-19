#!/usr/bin/env python3
"""Pinned libxml2 2.13.5 x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 795)."""

from __future__ import annotations

import argparse
import hashlib
import os
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
ZEROCC = ROOT / "build" / "bin" / "zerocc"
SYSROOT = ROOT / "build" / "sysroot" / "x86_64"

LIBXML2_VERSION = "2.13.5"
LIBXML2_URL = f"https://download.gnome.org/sources/libxml2/2.13/libxml2-{LIBXML2_VERSION}.tar.xz"
LIBXML2_SHA256 = "74fc163217a3964257d3be39af943e08861263c4231f9ef5b496b6f6d4c7b2b6"

SMOKE_C = r"""
#include <stdio.h>
#include <string.h>
#include <libxml/parser.h>
#include <libxml/tree.h>

int main(void) {
    const char *xml =
        "<?xml version=\"1.0\"?>"
        "<root id=\"42\">"
        "<item name=\"alpha\">hello</item>"
        "<item name=\"beta\">world</item>"
        "</root>";

    xmlInitParser();
    xmlDocPtr doc = xmlReadMemory(xml, (int)strlen(xml), "smoke.xml", NULL, 0);
    if (!doc) {
        fprintf(stderr, "xmlReadMemory failed\n");
        return 1;
    }

    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (!root || xmlStrcmp(root->name, (const xmlChar *)"root") != 0) {
        fprintf(stderr, "root mismatch\n");
        return 2;
    }

    xmlChar *id = xmlGetProp(root, (const xmlChar *)"id");
    if (!id || xmlStrcmp(id, (const xmlChar *)"42") != 0) {
        fprintf(stderr, "id prop mismatch\n");
        return 3;
    }
    xmlFree(id);

    int count = 0;
    for (xmlNodePtr cur = root->children; cur; cur = cur->next) {
        if (cur->type != XML_ELEMENT_NODE) continue;
        xmlChar *content = xmlNodeGetContent(cur);
        if (count == 0 && (!content || xmlStrcmp(content, (const xmlChar *)"hello") != 0)) {
            fprintf(stderr, "item 0 mismatch\n");
            return 4;
        }
        if (count == 1 && (!content || xmlStrcmp(content, (const xmlChar *)"world") != 0)) {
            fprintf(stderr, "item 1 mismatch\n");
            return 5;
        }
        xmlFree(content);
        count++;
    }
    if (count != 2) {
        fprintf(stderr, "count mismatch: %d\n", count);
        return 6;
    }

    xmlFreeDoc(doc);
    xmlCleanupParser();
    return 0;
}
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path, explicit: Path | None) -> Path:
    if explicit is not None:
        if not explicit.is_file():
            raise FileNotFoundError(f"Tarball not found: {explicit}")
        got = sha256_file(explicit)
        if got != LIBXML2_SHA256:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {LIBXML2_SHA256}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"libxml2-{LIBXML2_VERSION}.tar.xz"
    if tarball.is_file() and sha256_file(tarball) == LIBXML2_SHA256:
        return tarball

    urllib.request.urlretrieve(LIBXML2_URL, tarball)
    got = sha256_file(tarball)
    if got != LIBXML2_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {LIBXML2_SHA256}")
    return tarball


def run(cmd: list[str], cwd: Path, env: dict[str, str] | None = None) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"libxml2_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xJf", str(tarball), "-C", str(tmp_path)], cwd=tmp_path)
        src_dir = tmp_path / f"libxml2-{LIBXML2_VERSION}"

        env = os.environ.copy()
        env["CC"] = str(ZEROCC)
        env["CFLAGS"] = f"--bundled-sysroot -O{opt}"
        env["LDFLAGS"] = "--bundled-sysroot"

        run(
            [
                "./configure",
                "--disable-shared",
                "--without-python",
                "--without-zlib",
                "--without-lzma",
                "--without-iconv",
                "--without-icu",
                "--without-threads",
            ],
            cwd=src_dir,
            env=env,
        )
        run(["make", "-j4", "libxml2.la", "AM_CFLAGS="], cwd=src_dir, env=env)

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        inc_dir = src_dir / "include"
        lib_a = src_dir / ".libs" / "libxml2.a"
        run(
            [
                str(ZEROCC),
                "--bundled-sysroot",
                f"-O{opt}",
                f"-I{inc_dir}",
                str(smoke_c),
                str(lib_a),
                "-lm",
                "-o",
                str(smoke_bin),
            ],
            cwd=tmp_path,
        )
        run([str(smoke_bin)], cwd=tmp_path)
        print(f"[PASS] libxml2 {LIBXML2_VERSION} x86-64 -O{opt} (build + DOM/prop/content)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tarball", type=Path, default=None)
    ap.add_argument("--levels", nargs="+", type=int, default=[0, 2, 3])
    args = ap.parse_args()

    if not ZEROCC.is_file():
        print(f"Missing compiler: {ZEROCC}", file=sys.stderr)
        return 1
    if not SYSROOT.is_dir():
        print(f"Missing sysroot: {SYSROOT} (run 'make sysroot-x86_64')", file=sys.stderr)
        return 1

    cache_dir = Path("/tmp/zerocc_tarball_cache")
    tarball = ensure_tarball(cache_dir, args.tarball)
    for opt in args.levels:
        test_opt_level(tarball, opt)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
