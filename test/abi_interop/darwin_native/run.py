#!/usr/bin/env python3
"""Sprint 1608: Darwin Stage 5 native macOS smoke.

  run.py build --zerocc build/bin/zerocc --out DIR   (any host with ZeroCC)
  run.py check --out DIR --cc cc                     (native macOS)
  run.py check --out DIR --foreign-zerocc Z          (Linux proxy)

`build` compiles the fixtures for x86_64-apple-darwin on Linux CI.
`check` executes them: natively on the macOS runner (the evidence
bar in docs/darwin.md Stage 5), or through ZeroCC's foreign loader
locally, which is a proxy and is reported as such.  Stdout and exit
codes are compared exactly; a shape that only works structurally
fails here, not silently.
"""
import argparse
import os
import stat
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TARGET = ["--target=x86_64-apple-darwin", "-mmacosx-version-min=11.0"]
LEVELS = ("-O0", "-O2")

MH_MAGIC_64 = 0xFEEDFACF
CPU_TYPE_X86_64 = 0x01000007
MH_EXECUTE = 2
MH_DYLIB = 6

# name -> (argv, expected stdout)
EXECUTABLES = {}
for _level in LEVELS:
    _suffix = _level.replace("-", "_")
    EXECUTABLES[f"smoke{_suffix}"] = (
        [], "darwin-smoke data=40 ptr=40 libSystem malloc 1.75\n")
    EXECUTABLES[f"startup{_suffix}"] = (
        ["hello"],
        "ctor1\nctor2\n"
        "main argc=2 arg=hello env=native envp=1 order=12\n"
        "dtor2\ndtor1\n")
EXECUTABLES["multi"] = ([], "darwin-multi value=42\n")
DYLIB = "libdarwin_smoke.dylib"
DYLIB_EXPECTED = "darwin-dylib counter=40 value=42\n"


def build(args):
    zerocc = Path(args.zerocc).resolve()
    out = args.out

    def zc(*argv):
        subprocess.run([str(zerocc), *TARGET, *argv], check=True)

    for level in LEVELS:
        suffix = level.replace("-", "_")
        zc(level, str(HERE / "smoke.c"), "-o", str(out / f"smoke{suffix}"))
        zc(level, str(HERE / "startup.c"), "-o", str(out / f"startup{suffix}"))
    # Multi-object: MH_OBJECT per TU, then the own multi-object link.
    zc("-O2", "-c", str(HERE / "multi_a.c"), "-o", str(out / "multi_a.o"))
    zc("-O2", "-c", str(HERE / "multi_b.c"), "-o", str(out / "multi_b.o"))
    zc(str(out / "multi_a.o"), str(out / "multi_b.o"),
       "-o", str(out / "multi"))
    (out / "multi_a.o").unlink()
    (out / "multi_b.o").unlink()
    zc("-O2", "-shared", str(HERE / "lib.c"), "-o", str(out / DYLIB))
    print(f"darwin-native build OK: {len(EXECUTABLES)} executables + {DYLIB}")


def check_header(path, filetype):
    data = path.read_bytes()[:32]
    if len(data) < 32:
        return f"{path.name}: truncated Mach-O header"
    magic, cputype, _subtype, ftype = struct.unpack_from("<IIII", data, 0)
    if magic != MH_MAGIC_64:
        return f"{path.name}: magic {magic:#x}, want MH_MAGIC_64"
    if cputype != CPU_TYPE_X86_64:
        return f"{path.name}: cputype {cputype:#x}, want x86_64"
    if ftype != filetype:
        return f"{path.name}: filetype {ftype}, want {filetype}"
    return None


def check(args):
    out = args.out
    foreign = Path(args.foreign_zerocc).resolve() if args.foreign_zerocc else None
    if not foreign and sys.platform != "darwin":
        sys.exit("check runs natively on macOS; on Linux pass "
                 "--foreign-zerocc for the foreign-loader proxy")
    env = dict(os.environ, ZC_DARWIN_SMOKE="native")
    failed = []

    def run_one(name, argv, expected):
        path = out / name
        problem = check_header(path, MH_EXECUTE) if path.is_file() \
            else f"{name}: missing; run `build` first"
        if problem:
            failed.append(problem)
            print(f"  [FAIL] {problem}")
            return
        path.chmod(path.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
        if foreign:
            command = [str(foreign), "--run", str(path)]
            if argv:
                command += ["--", *argv]
        else:
            command = [str(path), *argv]
        proc = subprocess.run(command, capture_output=True, text=True,
                              env=env, timeout=120)
        ok = proc.returncode == 0 and proc.stdout == expected
        print(f"  [{'PASS' if ok else 'FAIL'}] {name} "
              f"(exit {proc.returncode})")
        if not ok:
            failed.append(name)
            print(f"    want stdout {expected!r}\n"
                  f"    got  stdout {proc.stdout!r}\n"
                  f"    stderr {proc.stderr!r}")

    for name, (argv, expected) in EXECUTABLES.items():
        run_one(name, argv, expected)

    dylib = out / DYLIB
    problem = check_header(dylib, MH_DYLIB) if dylib.is_file() \
        else f"{DYLIB}: missing; run `build` first"
    if problem:
        failed.append(problem)
        print(f"  [FAIL] {problem}")
    elif foreign:
        # The foreign loader cannot dlopen a Mach-O dylib into the
        # Linux host process; structural check only, said out loud.
        print(f"  [SKIP] {DYLIB} execution (foreign-loader proxy; "
              "native check dlopens it)")
    elif not args.cc:
        failed.append(f"{DYLIB}: native check needs --cc for the harness")
        print(f"  [FAIL] {DYLIB}: native check needs --cc for the harness")
    else:
        harness = out / "dlopen_harness"
        subprocess.run([args.cc, "-O2", "-Wall", "-Werror",
                        str(HERE / "dlopen_harness.c"), "-o", str(harness)],
                       check=True, timeout=120)
        proc = subprocess.run([str(harness), str(dylib)],
                              capture_output=True, text=True,
                              env=env, timeout=120)
        ok = proc.returncode == 0 and proc.stdout == DYLIB_EXPECTED
        print(f"  [{'PASS' if ok else 'FAIL'}] {DYLIB} via dlopen "
              f"(exit {proc.returncode})")
        if not ok:
            failed.append(DYLIB)
            print(f"    want stdout {DYLIB_EXPECTED!r}\n"
                  f"    got  stdout {proc.stdout!r}\n"
                  f"    stderr {proc.stderr!r}")

    if failed:
        sys.exit(f"darwin-native FAILED: {', '.join(failed)}")
    mode = "foreign-loader proxy" if foreign else "native macOS"
    print(f"darwin-native OK ({mode}): {len(EXECUTABLES)} executables"
          + ("" if foreign else f" + {DYLIB}"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("build", "check"))
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--zerocc")
    parser.add_argument("--cc", help="native cc for the dlopen harness")
    parser.add_argument("--foreign-zerocc",
                        help="run executables via zerocc --run (Linux proxy)")
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    if args.mode == "build":
        if not args.zerocc:
            parser.error("build needs --zerocc")
        build(args)
    else:
        check(args)


if __name__ == "__main__":
    main()
