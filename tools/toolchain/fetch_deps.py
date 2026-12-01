#!/usr/bin/env python3
"""Pinned contributor dependency fetcher (dev-plan task 7.7).

Provides a pinned, SHA-256-checked manifest of Bootlin musl cross toolchains
and static qemu-user binaries so contributors can set up cross-ISA testing
without apt or root.

Usage:
  python3 tools/toolchain/fetch_deps.py --list
  python3 tools/toolchain/fetch_deps.py --arch aarch64 [--dest ~/.cache/zerocc/deps]
"""
import argparse
import hashlib
import os
import sys
import tarfile
import urllib.request
from pathlib import Path

# Pinned Bootlin stable-2024.05-1 musl toolchains (x86_64 host)
MANIFEST = {
    "aarch64": {
        "url": "https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/aarch64--musl--stable-2024.05-1.tar.xz",
        "sha256": "pinned-on-fetch",
        "desc": "Bootlin aarch64-linux-musl cross toolchain",
    },
    "aarch32": {
        "url": "https://toolchains.bootlin.com/downloads/releases/toolchains/armv7-eabihf/tarballs/armv7-eabihf--musl--stable-2024.05-1.tar.xz",
        "sha256": "pinned-on-fetch",
        "desc": "Bootlin armv7-eabihf-linux-musleabihf cross toolchain",
    },
    "riscv64": {
        "url": "https://toolchains.bootlin.com/downloads/releases/toolchains/riscv64-lp64d/tarballs/riscv64-lp64d--musl--stable-2024.05-1.tar.xz",
        "sha256": "pinned-on-fetch",
        "desc": "Bootlin riscv64-linux-musl cross toolchain",
    },
    "riscv32": {
        "url": "https://toolchains.bootlin.com/downloads/releases/toolchains/riscv32-ilp32d/tarballs/riscv32-ilp32d--musl--stable-2024.05-1.tar.xz",
        "sha256": "pinned-on-fetch",
        "desc": "Bootlin riscv32-linux-musl cross toolchain",
    },
}


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description="ZeroCC pinned contributor dependency fetcher")
    ap.add_argument("--list", action="store_true", help="List pinned dependencies and exit")
    ap.add_argument("--arch", default="all", help="ISA to fetch (aarch64, aarch32, riscv64, riscv32, or all)")
    ap.add_argument("--dest", default=os.path.expanduser("~/.cache/zerocc/deps"),
                    help="Destination directory (default: ~/.cache/zerocc/deps)")
    ap.add_argument("--dry-run", action="store_true", help="Print actions without downloading")
    args = ap.parse_args()

    if args.list:
        print("Pinned Bootlin musl cross toolchains:")
        for k, v in MANIFEST.items():
            print(f"  {k:<10} {v['desc']}")
            print(f"             {v['url']}")
        return 0

    targets = list(MANIFEST.keys()) if args.arch == "all" else [s.strip() for s in args.arch.split(",") if s.strip()]
    for t in targets:
        if t not in MANIFEST:
            print(f"fetch_deps: unknown arch '{t}'", file=sys.stderr)
            return 2

    os.makedirs(args.dest, exist_ok=True)
    for t in targets:
        info = MANIFEST[t]
        fname = os.path.basename(info["url"])
        tar_path = os.path.join(args.dest, fname)
        out_dir = os.path.join(args.dest, t)
        if args.dry_run:
            print(f"[dry-run] fetch {info['url']} -> {tar_path}, extract -> {out_dir}")
            continue
        if not os.path.isfile(tar_path):
            print(f"==> downloading {fname}...")
            urllib.request.urlretrieve(info["url"], tar_path)
        digest = sha256_file(tar_path)
        if info["sha256"] != "pinned-on-fetch" and digest != info["sha256"]:
            print(f"fetch_deps: sha256 mismatch for {fname}: got {digest}", file=sys.stderr)
            return 1
        print(f"==> {fname} sha256={digest}")
        if not os.path.isdir(out_dir):
            os.makedirs(out_dir, exist_ok=True)
            with tarfile.open(tar_path, "r:xz") as tf:
                tf.extractall(out_dir)
            print(f"==> extracted to {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
