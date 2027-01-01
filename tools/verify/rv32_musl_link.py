#!/usr/bin/env python3
"""Sprint 1543: RV32 executables link a hard-float musl, and only a hard-float one.

Needs build/bin/zerocc, zero_rt_riscv32.a (which also produces the support
archive), qemu-riscv32 and an ilp32d musl prefix ($ZC_RV32_MUSL or the
vendored one after setup_musl_cross.sh --arch riscv32).
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ZEROCC = os.environ.get("ZEROCC", str(ROOT / "build" / "bin" / "zerocc"))

PROGRAM = r'''
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
volatile double one = 1.0;
static void *set(void *p) { *(int *)p = 42; return 0; }
int main(void) {
    sigset_t s; sigemptyset(&s);
    int v = 0; pthread_t t; pthread_create(&t, 0, set, &v); pthread_join(t, 0);
    long double q = 10.0L;
    errno = 0; (void)strtol("99999999999", 0, 10);
    printf("%.6f %.0f %d %.2f %d %.3Lf %d\n", sin(one), pow(2.0, one * 10),
           sigismember(&s, 2), strtod("2.5", 0), v, q / 4.0L, errno == ERANGE);
    return 0;
}
'''
EXPECTED = "0.841471 1024 0 2.50 42 2.500 1\n"
FREESTANDING_START = "int x;\nvoid _start(void) { for (;;) x++; }\n"


def run(cmd, env=None):
    return subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=60)


def soft_float(data):
    """Restamp an ELF32 object as soft-float (e_flags at offset 36)."""
    flags = struct.unpack_from("<I", data, 36)[0] & ~0x6
    return data[:36] + struct.pack("<I", flags) + data[40:]


def main():
    qemu = shutil.which("qemu-riscv32-static") or shutil.which("qemu-riscv32")
    if not qemu or not os.path.exists(ZEROCC):
        print("rv32_musl_link: needs qemu-riscv32 and build/bin/zerocc", file=sys.stderr)
        return 2
    prefix = Path(os.environ.get("ZC_RV32_MUSL")
                  or ROOT / "third_party" / "vendor" / "musl-cross" / "riscv32")
    failures = []

    def check(name, ok, detail=""):
        print(f"{'PASS' if ok else 'FAIL'} {name}")
        if not ok:
            failures.append(name)
            if detail:
                print(detail)

    zc = [ZEROCC, "--target", "riscv32"]
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "m.c").write_text(PROGRAM)
        (tmp / "start.c").write_text(FREESTANDING_START)
        obj = tmp / "m.o"
        compiled = run(zc + ["-c", str(tmp / "m.c"), "-o", str(obj)])
        check("compile -c", compiled.returncode == 0, compiled.stderr)
        links = {"-O0": ["-O0", str(tmp / "m.c")], "-O2": ["-O2", str(tmp / "m.c")],
                 "-static": ["-static", str(tmp / "m.c")], "object": [str(obj)]}
        for name, args in links.items():
            out = tmp / "a.out"
            out.unlink(missing_ok=True)
            built = run(zc + args + ["-o", str(out), "-lm", "-lpthread"])
            if built.returncode != 0:
                check(f"link {name}", False, built.stderr)
                continue
            ran = run([qemu, str(out)])
            check(f"run {name}", ran.returncode == 0 and ran.stdout == EXPECTED,
                  f"rc={ran.returncode} stdout={ran.stdout!r}")

        own = run(zc + [str(tmp / "start.c"), "-o", str(tmp / "start.out")])
        check("own _start links", own.returncode == 0, own.stderr)

        mixed = tmp / "soft.o"
        (tmp / "f.c").write_text("int f(void) { return 1; }\n")
        run(zc + ["-c", str(tmp / "f.c"), "-o", str(mixed)])
        mixed.write_bytes(soft_float(mixed.read_bytes()))
        bad = run(zc + ["--zerocc-link", str(obj), str(mixed), "-o", str(tmp / "bad")])
        check("mixed float ABI rejected",
              bad.returncode != 0 and "float ABI" in bad.stderr, bad.stderr)

        fake = tmp / "softpfx"
        (fake / "lib").mkdir(parents=True)
        (fake / "include").mkdir()
        (fake / "include" / "stdio.h").write_text("")
        shutil.copy(prefix / "lib" / "libc.a", fake / "lib" / "libc.a")
        (fake / "lib" / "crt1.o").write_bytes(soft_float((prefix / "lib" / "crt1.o").read_bytes()))
        soft = run(zc + [str(tmp / "m.c"), "-o", str(tmp / "soft.out"), "-lm"],
                   env=dict(os.environ, ZC_RV32_MUSL=str(fake)))
        check("soft-float prefix refused",
              soft.returncode != 0 and "hard-float" in soft.stderr, soft.stderr)

    print(f"rv32_musl_link: {len(failures)} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
