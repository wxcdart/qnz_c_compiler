#!/usr/bin/env python3
"""Sprint 917: native Win64 unwind test, MinGW only.

  run.py dlls --zerocc build/bin/zerocc --out DIR      (any host with ZeroCC)
  run.py check --cc x86_64-w64-mingw32-gcc --out DIR   (Windows, or --runner wine64)

`dlls` compiles native_dll.c with ZeroCC.  `check` builds the harness and the
GCC reference DLL with the pinned WinLibs GCC, then runs the reference DLL and
every ZeroCC DLL through the same unwinder.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEVELS = ("-O0", "-O2")
CASES = 6


def zerocc_dll(level):
    return f"zc{level.replace('-', '_')}.dll"


def build_dlls(args):
    zerocc = Path(args.zerocc).resolve()
    for level in LEVELS:
        subprocess.run([str(zerocc), level, "-fseh", "-shared", str(HERE / "native_dll.c"),
                        "-o", str(args.out / zerocc_dll(level))], check=True)


def check(args):
    for name in ("native_bridge.S", "native_driver.c", "native_dll.c"):
        shutil.copy(HERE / name, args.out / name)
    runner = [args.runner] if args.runner else []

    def run(command):
        # Relative names with cwd=out work for both Windows and Wine.
        subprocess.run(command, cwd=args.out, check=True, timeout=600)

    cc = runner + [args.cc]
    run(cc + ["-O2", "-Wall", "-Werror", "native_driver.c", "native_bridge.S",
              "-o", "harness.exe"])
    run(cc + ["-O2", "-Wall", "-Werror", "-shared", "native_dll.c", "-o", "gcc_ref.dll"])
    dlls = ["gcc_ref.dll"] + [zerocc_dll(level) for level in LEVELS]
    missing = [name for name in dlls if not (args.out / name).is_file()]
    if missing:
        sys.exit(f"missing DLLs in {args.out}: {', '.join(missing)}; run `dlls` first")
    failed = []
    for name in dlls:
        harness = runner + (["harness.exe"] if args.runner else [str(args.out / "harness.exe")])
        proc = subprocess.run(harness + [name], cwd=args.out, timeout=120,
                              capture_output=True, text=True)
        passed = proc.stdout.count("state OK")
        print(proc.stdout + proc.stderr, end="")
        print(f"{name}: {passed}/{CASES} frames unwound, exit {proc.returncode}")
        if proc.returncode != 0 or passed != CASES:
            failed.append(name)
    if failed:
        sys.exit(f"Win64 unwind FAILED: {', '.join(failed)}")
    print(f"Win64 unwind OK: {len(dlls)} DLLs, {CASES} frames each")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("dlls", "check"))
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--zerocc")
    parser.add_argument("--cc")
    parser.add_argument("--runner", help="program that runs Windows executables, e.g. wine64")
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    if args.mode == "dlls":
        if not args.zerocc:
            parser.error("dlls needs --zerocc")
        build_dlls(args)
    else:
        if not args.cc:
            parser.error("check needs --cc")
        check(args)


if __name__ == "__main__":
    main()
