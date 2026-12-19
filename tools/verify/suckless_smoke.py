#!/usr/bin/env python3
"""Pinned suckless sbase/ubase 0.1 x86-64 -O0/-O2/-O3 build + utility
smoke gate (Sprint 780).

Every sbase tool except getconf is built: the sbase-0.1 release tarball
omits scripts/getconf.sh (the getconf.h generator), so getconf.c cannot
be compiled from the pinned tarball. All ubase tools are built.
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
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()

PROJECTS = {
    "sbase": {
        "version": "0.1",
        "url": "https://dl.suckless.org/sbase/sbase-0.1.tar.gz",
        "sha256": "86f6bb67bcc7df3ba7a3f11da72eaeb2cf58c23e9a35a7dbcd316395d934c634",
        "defines": [
            "-D_DEFAULT_SOURCE", "-D_NETBSD_SOURCE", "-D_BSD_SOURCE",
            "-D_XOPEN_SOURCE=700", "-D_FILE_OFFSET_BITS=64",
        ],
        "lib_dirs": ["libutf", "libutil"],
        "exclude_tools": {"getconf"},
        "link_libs": [],
    },
    "ubase": {
        "version": "0.1",
        "url": "https://dl.suckless.org/ubase/ubase-0.1.tar.gz",
        "sha256": "cefbb47d7c801456490b6dbddcdb1cda63f6f17305f30799989ef830c0d286ff",
        "defines": ["-D_GNU_SOURCE"],
        "lib_dirs": ["util"],
        "exclude_tools": set(),
        "link_libs": ["-lcrypt"],
    },
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path, name: str, spec: dict) -> Path:
    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"{name}-{spec['version']}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == spec["sha256"]:
        return tarball
    print(f"Downloading {name} {spec['version']} from {spec['url']} ...")
    urllib.request.urlretrieve(spec["url"], tarball)
    actual = sha256_file(tarball)
    if actual != spec["sha256"]:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, "
            f"expected {spec['sha256']}"
        )
    return tarball


def run_checked(cmd: list[str], **kwargs) -> subprocess.CompletedProcess:
    res = subprocess.run(cmd, capture_output=True, text=True, **kwargs)
    if res.returncode != 0:
        raise RuntimeError(
            f"command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )
    return res


def compile_one(zerocc: Path, spec: dict, src_dir: Path, src: Path,
                obj: Path, level: int) -> None:
    obj.parent.mkdir(parents=True, exist_ok=True)
    run_checked(
        [
            str(zerocc), "--bundled-sysroot", f"-O{level}",
            *spec["defines"], f"-I{src_dir}",
            "-c", str(src), "-o", str(obj),
        ]
    )


def build_project(zerocc: Path, name: str, spec: dict, tarball: Path,
                  workdir: Path, level: int) -> Path:
    proj_dir = workdir / name
    proj_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(tarball, "r:gz") as tf:
        tf.extractall(proj_dir)
    src_dir = proj_dir / f"{name}-{spec['version']}"
    if name == "ubase":
        (src_dir / "config.h").write_text(
            (src_dir / "config.def.h").read_text(encoding="utf-8"),
            encoding="utf-8",
        )
    lib_sources = []
    for lib_dir in spec["lib_dirs"]:
        lib_sources += sorted((src_dir / lib_dir).glob("*.c"))
    tool_sources = [
        p for p in sorted(src_dir.glob("*.c"))
        if p.stem not in spec["exclude_tools"]
    ]
    obj_dir = proj_dir / "obj"
    bin_dir = proj_dir / "bin"
    bin_dir.mkdir()

    def obj_for(src: Path) -> Path:
        return obj_dir / src.relative_to(src_dir).with_suffix(".o")

    sources = lib_sources + tool_sources
    jobs = min(len(sources), (os.cpu_count() or 4) * 2)
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [
            pool.submit(compile_one, zerocc, spec, src_dir, src,
                        obj_for(src), level)
            for src in sources
        ]
        for fut in futures:
            fut.result()

    lib_objs = [str(obj_for(src)) for src in lib_sources]

    def link_one(src: Path) -> None:
        run_checked(
            [
                str(zerocc), "--bundled-sysroot", f"-O{level}",
                str(obj_for(src)), *lib_objs, *spec["link_libs"],
                "-o", str(bin_dir / src.stem),
            ]
        )

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(link_one, src) for src in tool_sources]
        for fut in futures:
            fut.result()
    print(
        f"[BUILD] {name} {spec['version']} x86-64 -O{level}: "
        f"{len(tool_sources)} tools, {len(lib_sources)} lib objects"
    )
    return bin_dir


def expect(bin_dir: Path, args: list[str], stdout: str,
           stdin: str | None = None, env: dict | None = None) -> None:
    res = run_checked([str(bin_dir / args[0]), *args[1:]],
                      input=stdin, env=env)
    if res.stdout != stdout:
        raise RuntimeError(
            f"{' '.join(args)} stdout mismatch:\ngot {res.stdout!r}\n"
            f"expected {stdout!r}"
        )


def expect_contains(bin_dir: Path, args: list[str], needle: str) -> str:
    res = run_checked([str(bin_dir / args[0]), *args[1:]])
    if needle not in res.stdout:
        raise RuntimeError(
            f"{' '.join(args)} stdout {res.stdout!r} lacks {needle!r}"
        )
    return res.stdout


def smoke_sbase(bin_dir: Path, workdir: Path) -> None:
    expect(bin_dir, ["echo", "hello", "sbase"], "hello sbase\n")
    expect(bin_dir, ["printf", "%s-%d-%.2f\n", "pi", "42", "3.14159"],
           "pi-42-3.14\n")
    expect(bin_dir, ["seq", "1", "5"], "1\n2\n3\n4\n5\n")
    expect(bin_dir, ["sort"], "apple\nbanana\ncherry\n",
           stdin="banana\ncherry\napple\n")
    expect(bin_dir, ["sort", "-n"], "2\n10\n30\n", stdin="30\n2\n10\n")
    expect(bin_dir, ["grep", "b"], "banana\nblueberry\n",
           stdin="apple\nbanana\nblueberry\ncherry\n")
    expect(bin_dir, ["sed", "s/world/sbase/"], "hello sbase\n",
           stdin="hello world\n")
    expect(bin_dir, ["tr", "a-z", "A-Z"], "ABC XYZ\n", stdin="abc xyz\n")
    expect(bin_dir, ["cut", "-d:", "-f2"], "two\n", stdin="one:two:three\n")
    expect(bin_dir, ["head", "-n", "2"], "1\n2\n", stdin="1\n2\n3\n")
    expect(bin_dir, ["tail", "-n", "1"], "3\n", stdin="1\n2\n3\n")
    expect(bin_dir, ["uniq"], "a\nb\na\n", stdin="a\na\nb\na\n")
    expect(bin_dir, ["rev"], "cba\n", stdin="abc\n")
    expect(bin_dir, ["basename", "/usr/local/bin/tool"], "tool\n")
    expect(bin_dir, ["dirname", "/usr/local/bin/tool"], "/usr/local/bin\n")
    expect(bin_dir, ["expr", "6", "*", "7"], "42\n")
    expect(bin_dir, ["wc", "-l"], "3\n", stdin="a\nb\nc\n")
    expect(bin_dir, ["sha256sum"], stdin="abc",
           stdout="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  <stdin>\n")
    expect(bin_dir, ["md5sum"], stdin="abc",
           stdout="900150983cd24fb0d6963f7d28e17f72  <stdin>\n")
    expect(bin_dir, ["cksum"], stdin="abc", stdout="1219131554 3\n")
    env = os.environ.copy()
    env["SBASE_SMOKE"] = "smoke-value"
    expect(bin_dir, ["printenv", "SBASE_SMOKE"], "smoke-value\n", env=env)
    run_checked([str(bin_dir / "true")])
    if subprocess.run([str(bin_dir / "false")]).returncode == 0:
        raise RuntimeError("false exited 0")
    run_checked([str(bin_dir / "test"), "42", "-eq", "42"])

    # File utilities + tar round-trip in a scratch tree.
    tree = workdir / "sbase-tree"
    run_checked([str(bin_dir / "mkdir"), "-p", str(tree / "sub")])
    (tree / "sub" / "data.txt").write_text("payload\n", encoding="utf-8")
    run_checked([str(bin_dir / "cp"), str(tree / "sub" / "data.txt"),
                 str(tree / "copy.txt")])
    expect(bin_dir, ["cat", str(tree / "copy.txt")], "payload\n")
    expect_contains(bin_dir, ["ls", str(tree)], "copy.txt")
    archive = workdir / "sbase.tar"
    run_checked([str(bin_dir / "tar"), "-cf", str(archive),
                 "-C", str(tree), "sub/data.txt"])
    expect(bin_dir, ["tar", "-tf", str(archive)], "sub/data.txt\n")
    extract = workdir / "sbase-extract"
    extract.mkdir()
    run_checked([str(bin_dir / "tar"), "-xf", str(archive),
                 "-C", str(extract)])
    if (extract / "sub" / "data.txt").read_text(encoding="utf-8") != "payload\n":
        raise RuntimeError("tar round-trip payload mismatch")
    run_checked([str(bin_dir / "rm"), "-rf", str(tree)])
    if tree.exists():
        raise RuntimeError("rm -rf left the tree behind")


def smoke_ubase(bin_dir: Path, workdir: Path) -> None:
    out = expect_contains(bin_dir, ["pagesize"], "\n")
    if int(out.strip()) <= 0:
        raise RuntimeError(f"pagesize output {out!r} not positive")
    expect_contains(bin_dir, ["sysctl", "kernel.ostype"], "Linux")
    expect_contains(bin_dir, ["free"], "Mem:")
    expect_contains(bin_dir, ["uptime"], "load average")
    expect_contains(bin_dir, ["df"], "Filesystem")
    probe = workdir / "ubase-probe.bin"
    run_checked([str(bin_dir / "truncate"), "-s", "12345", str(probe)])
    if probe.stat().st_size != 12345:
        raise RuntimeError(f"truncate size {probe.stat().st_size} != 12345")
    expect_contains(bin_dir, ["stat", str(probe)], "12345")
    res = subprocess.run([str(bin_dir / "clear")], capture_output=True)
    if res.returncode != 0 or b"\x1b" not in res.stdout:
        raise RuntimeError(f"clear rc={res.returncode} out={res.stdout!r}")


def run_level(zerocc: Path, tarballs: dict, workdir: Path,
              level: int) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    sbase_bin = build_project(zerocc, "sbase", PROJECTS["sbase"],
                              tarballs["sbase"], lvl_dir, level)
    smoke_sbase(sbase_bin, lvl_dir)
    ubase_bin = build_project(zerocc, "ubase", PROJECTS["ubase"],
                              tarballs["ubase"], lvl_dir, level)
    smoke_ubase(ubase_bin, lvl_dir)
    print(
        f"[PASS] suckless sbase/ubase 0.1 x86-64 -O{level} "
        "(build + utility smoke)"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--levels", nargs="+", type=int, default=[0, 2, 3],
        help="Optimization levels to test (default: 0 2 3)",
    )
    parser.add_argument(
        "--cache-dir", type=Path,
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
        print(
            f"error: missing bundled sysroot {sysroot}; run `make sysroot`",
            file=sys.stderr,
        )
        return 1

    tarballs = {
        name: ensure_tarball(args.cache_dir, name, spec)
        for name, spec in PROJECTS.items()
    }
    with tempfile.TemporaryDirectory(prefix="zerocc_suckless_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarballs, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
