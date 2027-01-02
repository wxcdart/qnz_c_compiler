#!/usr/bin/env python3
"""RISC-V calls beyond jal's +/-1 MiB reach (Sprint 1607).

Builds a translation unit with more than 1 MiB of text for riscv64 and
riscv32 and calls across it both ways: backward to code already emitted
(patched by the compiler) and forward/external (R_RISCV_CALL_PLT). The
program needs no libc, so no cross toolchain; it runs when qemu is present.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ZEROCC = os.path.join(ROOT, "build/bin/zerocc")


EXT = "int ext_abs(int x) { return x < 0 ? -x : x; }\n"
START = "void _start(void) { __zerocc_syscall(93, main()); }\n"


def source():
    body = "".join("v += %d; v ^= v << 1; " % i for i in range(60))
    lines = ["extern int ext_abs(int);",
             "__attribute__((noinline)) static int early(int x) { return x * 3 + 1; }"]
    lines += ["int pad%d(int a) { volatile int v = a; %sreturn v; }" % (i, body)
              for i in range(1200)]
    lines += ["static int later(int);",
              "int late(int x) { return early(x) + ext_abs(-x); }",
              "int main(void) { return late(5) + later(2) == 30 ? 0 : 1; }",
              "static int later(int x) { return early(x) + ext_abs(-x); }"]
    return "\n".join(lines) + "\n" + START


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=120)


def main():
    failed, total = [], 0
    with tempfile.TemporaryDirectory(prefix="zc_rvreach_") as tmp:
        src, ext = os.path.join(tmp, "big.c"), os.path.join(tmp, "ext.c")
        with open(src, "w", encoding="utf-8") as out:
            out.write(source())
        with open(ext, "w", encoding="utf-8") as out:
            out.write(EXT)
        for isa in ("riscv64", "riscv32"):
            total += 1
            big_o, ext_o = os.path.join(tmp, isa + ".o"), os.path.join(tmp, isa + "_ext.o")
            exe = os.path.join(tmp, isa)
            steps = [[ZEROCC, "--target", isa, "-O0", "-c", src, "-o", big_o],
                     [ZEROCC, "--target", isa, "-O0", "-c", ext, "-o", ext_o],
                     [ZEROCC, "--target", isa, "-nostdlib", "-static", big_o, ext_o, "-o", exe]]
            error = next((p.stderr.strip()[:300] for p in map(run, steps) if p.returncode), None)
            if error is not None:
                failed.append("%s build: %s" % (isa, error))
                continue
            qemu = shutil.which("qemu-%s-static" % isa) or shutil.which("qemu-%s" % isa)
            if not qemu:
                print("%s: linked, not run (no qemu)" % isa)
                continue
            ran = run([qemu, exe])
            if ran.returncode:
                failed.append("%s run: exit %d" % (isa, ran.returncode))
    for line in failed:
        print("FAIL " + line)
    print("riscv_call_reach: %d/%d passed" % (total - len(failed), total))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
