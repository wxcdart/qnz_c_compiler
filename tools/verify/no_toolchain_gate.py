#!/usr/bin/env python3
"""No-toolchain cross-ISA gate (dev-plan task 7.5).

Proves that `zerocc` compiles, links, and runs C programs (hello-world,
stdio/malloc/math, multi-TU qsort, __int128 + complex) across all 5 ISAs
with PATH completely stripped of gcc, ld, as, and ar:

  1. Copies bin/zerocc, lib/, and sysroot/ into a fresh relocated prefix
     so nothing can resolve through the build tree.
  2. Strips PATH to an empty directory so no system toolchain is visible;
     zerocc auto-selects its built-in linker + bundled sysroot (task 7.4).
  3. Compiles and links each test program for every target ISA
     (x86_64 native; aarch64, aarch32, riscv64, riscv32 under qemu-*-static).
  4. Compares exit code and stdout against the host gcc -O2 reference.

Usage:
  python3 tools/verify/no_toolchain_gate.py
  python3 tools/verify/no_toolchain_gate.py --isa x86_64,aarch64,riscv64
  python3 tools/verify/no_toolchain_gate.py --strict
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
BUILD = os.environ.get("BUILD_DIR", "build")
BUILD = BUILD if os.path.isabs(BUILD) else os.path.join(ROOT, BUILD)
TESTS = os.path.join(ROOT, "test", "sysroot")

# (isa_name, zerocc_target_flag, qemu_binary_or_None)
ALL_ISAS = [
    ("x86_64", None, None),
    ("aarch64", "aarch64", "qemu-aarch64-static"),
    ("aarch32", "aarch32", "qemu-arm-static"),
    ("riscv64", "riscv64", "qemu-riscv64-static"),
    ("riscv32", "riscv32", "qemu-riscv32-static"),
]

# Programs in test/sysroot/ covering hello-world, stdio, malloc, math,
# multi-TU linking, __int128, and complex arithmetic.
# (name, source_files, only_64bit)
PROGS = [
    ("hello_stdio", ["hello_stdio.c"], False),
    ("multi_tu", ["multi_a.c", "multi_b.c"], False),
    ("complex_i128", ["complex_i128.c"], True),
]
ISAS_32BIT = {"aarch32", "riscv32"}


def sh(cmd, env=None, cwd=None, timeout=120):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, env=env, cwd=cwd, timeout=timeout)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired:
        return -124, "", f"timeout after {timeout}s"


def build_gcc_refs(work, host_gcc):
    """Compile and run each test program once with host gcc -O2 as reference."""
    refs = {}
    for name, files, _ in PROGS:
        exe = os.path.join(work, f"ref_{name}")
        srcs = [os.path.join(TESTS, f) for f in files]
        rc, _, err = sh([host_gcc, "-O2"] + srcs + ["-lm", "-o", exe])
        if rc != 0:
            raise RuntimeError(f"reference gcc failed on {name}:\n{err}")
        r_rc, r_out, r_err = sh([exe], timeout=30)
        if r_rc != 0:
            raise RuntimeError(f"reference {name} exited {r_rc}:\n{r_err}")
        refs[name] = (r_rc, r_out)
    return refs


def main():
    ap = argparse.ArgumentParser(description="ZeroCC no-toolchain cross-ISA gate (task 7.5)")
    ap.add_argument("--isa", default=",".join(x[0] for x in ALL_ISAS),
                    help="Comma-separated ISAs to test (default: all 5)")
    ap.add_argument("--opt", default="1", help="Optimization level for zerocc (default: 1)")
    ap.add_argument("--strict", action="store_true",
                    help="Fail instead of skipping if an ISA sysroot or qemu binary is missing")
    args = ap.parse_args()

    wanted = [s.strip() for s in args.isa.split(",") if s.strip()]
    isa_map = {x[0]: x for x in ALL_ISAS}
    for w in wanted:
        if w not in isa_map:
            print(f"no_toolchain_gate: unknown ISA '{w}'", file=sys.stderr)
            return 2

    zc = os.path.join(BUILD, "bin", "zerocc")
    if not os.path.isfile(zc):
        print("no_toolchain_gate: build/bin/zerocc missing (run `make build/bin/zerocc` first)")
        return 1

    host_gcc = os.environ.get("HOST_GCC", "gcc")
    if not shutil.which(host_gcc):
        print(f"no_toolchain_gate: reference compiler '{host_gcc}' not found")
        return 1

    tmp = tempfile.mkdtemp(prefix="zc_notoolchain_", dir=os.environ.get("TMPDIR"))
    passed = 0
    failed = 0
    skipped = 0

    def report(label, status, detail=""):
        nonlocal passed, failed, skipped
        if status == "ok":
            passed += 1
            print(f"ok   {label}")
        elif status == "skip":
            skipped += 1
            print(f"SKIP {label}" + (f" ({detail})" if detail else ""))
        else:
            failed += 1
            print(f"FAIL {label}")
            if detail:
                print("     " + detail.strip().replace("\n", "\n     ")[:600])

    try:
        # 1. Reference outputs from host gcc -O2
        ref_dir = os.path.join(tmp, "refs")
        os.makedirs(ref_dir)
        refs = build_gcc_refs(ref_dir, host_gcc)

        # 2. Relocated install tree: <prefix>/bin, <prefix>/lib, <prefix>/sysroot
        prefix = os.path.join(tmp, "prefix")
        os.makedirs(os.path.join(prefix, "bin"))
        shutil.copy2(zc, os.path.join(prefix, "bin", "zerocc"))
        if os.path.isdir(os.path.join(BUILD, "lib")):
            shutil.copytree(os.path.join(BUILD, "lib"), os.path.join(prefix, "lib"))
        if os.path.isdir(os.path.join(BUILD, "sysroot")):
            shutil.copytree(os.path.join(BUILD, "sysroot"), os.path.join(prefix, "sysroot"))
        z_bin = os.path.join(prefix, "bin", "zerocc")

        # 3. Completely empty PATH for zerocc invocations
        empty_bin = os.path.join(tmp, "empty_bin")
        os.makedirs(empty_bin)
        empty_env = {"PATH": empty_bin, "TMPDIR": os.environ.get("TMPDIR", "/tmp")}

        for isa in wanted:
            _, target_flag, qemu_name = isa_map[isa]
            sysroot_dir = os.path.join(prefix, "sysroot", isa)
            crt1 = os.path.join(sysroot_dir, "lib", "crt1.o")
            libc = os.path.join(sysroot_dir, "lib", "libc.a")
            if not (os.path.isfile(crt1) and os.path.isfile(libc)):
                msg = f"sysroot/{isa} missing crt1.o or libc.a"
                report(f"{isa}: sysroot ready", "FAIL" if args.strict else "skip", msg)
                continue

            qemu_path = None
            if qemu_name:
                qemu_path = shutil.which(qemu_name)
                if not qemu_path:
                    msg = f"{qemu_name} not found"
                    report(f"{isa}: qemu ready", "FAIL" if args.strict else "skip", msg)
                    continue

            isa_work = os.path.join(tmp, f"work_{isa}")
            os.makedirs(isa_work)

            for name, files, only_64bit in PROGS:
                if only_64bit and isa in ISAS_32BIT:
                    continue
                exe = os.path.join(isa_work, name)
                srcs = [os.path.join(TESTS, f) for f in files]
                cmd = [z_bin]
                if target_flag:
                    cmd += ["--target", target_flag]
                cmd += [f"-O{args.opt}"] + srcs + ["-o", exe]

                rc, _, err = sh(cmd, env=empty_env, cwd=isa_work)
                if rc != 0:
                    report(f"{isa}/{name}: compile+link (empty PATH)", "FAIL", err)
                    continue

                run_cmd = [qemu_path, exe] if qemu_path else [exe]
                r_rc, r_out, r_err = sh(run_cmd, env=empty_env, timeout=30)
                ref_rc, ref_out = refs[name]
                if r_rc != ref_rc or r_out != ref_out:
                    report(
                        f"{isa}/{name}: run matches gcc",
                        "FAIL",
                        f"rc={r_rc} (want {ref_rc})\ngot:  {r_out!r}\nwant: {ref_out!r}\nerr:  {r_err!r}",
                    )
                else:
                    report(f"{isa}/{name}: compile+link+run (empty PATH, matches gcc)", "ok")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    total = passed + failed + skipped
    print(f"no_toolchain_gate: {passed}/{total} ok, {skipped} skipped, {failed} failed")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
