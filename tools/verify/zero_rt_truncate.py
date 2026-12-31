#!/usr/bin/env python3
"""zero_rt provides ftruncate and truncate on the non-x86-64 Linux targets.

Links with ZeroCC's own linker against zero_rt and runs under qemu.  Lengths
past 4 GiB check that both halves of the 64-bit off_t reach the kernel.
"""

import os
import shutil
import subprocess
import sys
import tempfile

SOURCE = r"""
#include <fcntl.h>
#include <stdint.h>
#include <unistd.h>

static long long size_of(int fd) { return (long long)lseek(fd, 0, SEEK_END); }

int main(int argc, char **argv) {
    const char *path = argv[argc - 1];
    long long big = ((long long)1 << 32) + 5;
    int fd = open(path, O_RDWR);
    if (fd < 0) return 1;
    if (ftruncate(fd, 7) || size_of(fd) != 7) return 2;
    if (ftruncate(fd, big) || size_of(fd) != big) return 3;
    if (truncate(path, 3) || size_of(fd) != 3) return 4;
    if (truncate(path, big) || size_of(fd) != big) return 5;
    if (ftruncate(-1, 0) >= 0) return 6;
    write(1, "ok\n", 3);
    return 0;
}
"""

TARGETS = (
    ("aarch64", "aarch64", []),
    ("aarch32", "aarch32", []),
    ("thumb", "aarch32", ["-mthumb"]),
    ("riscv64", "riscv64", []),
    ("riscv32", "riscv32", []),
)
QEMU = {"aarch64": "qemu-aarch64-static", "aarch32": "qemu-arm-static",
        "riscv64": "qemu-riscv64-static", "riscv32": "qemu-riscv32-static"}


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    zc = os.path.join(root, "build", "bin", "zerocc")
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "t.c")
        with open(src, "w") as handle:
            handle.write(SOURCE)
        for name, target, flags in TARGETS:
            qemu = shutil.which(QEMU[target])
            if not qemu:
                print(f"FAIL {name}: {QEMU[target]} not found")
                return 1
            exe = os.path.join(tmp, name)
            build = subprocess.run(
                [zc, "--target", target, *flags, "--zerocc-link", "-static", src, "-o", exe],
                capture_output=True, text=True, timeout=120)
            if build.returncode:
                print(f"FAIL {name}: build\n{build.stdout}{build.stderr}")
                return 1
            data = os.path.join(tmp, name + ".dat")
            open(data, "w").close()
            run = subprocess.run([qemu, exe, data], capture_output=True, text=True, timeout=60)
            if run.returncode or run.stdout != "ok\n":
                print(f"FAIL {name}: rc={run.returncode} output={run.stdout!r}")
                return 1
            print(f"ok {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
